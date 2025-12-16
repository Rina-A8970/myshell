#define _POSIX_C_SOURCE 200809L
#include "jobctl.h"
#include <errno.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <sys/wait.h>
#include <unistd.h>
#include "jobctl_internal.h"



Job  *g_jobs = NULL;      /* doubly-linked list */
int   g_next_id = 1;

int   g_current_id = 0;   /* '+' */
int   g_prev_id    = 0;   /* '-' */

int            g_shell_terminal = -1;
pid_t          g_shell_pgid     = -1;
struct termios g_shell_tmodes;

/* ----------------------------- Small helpers ----------------------------- */

 const char *state_str(JobState st) {
    switch (st) {
        case JOB_RUNNING: return "Running";
        case JOB_STOPPED: return "Stopped";
        case JOB_DONE:    return "Done";
    }
    return "?";
}

 int shell_status_from_wait(int st) {
    if (WIFEXITED(st))   return WEXITSTATUS(st);
    if (WIFSIGNALED(st)) return 128 + WTERMSIG(st);
    if (WIFSTOPPED(st))  return 128 + WSTOPSIG(st);
#ifdef WIFCONTINUED
    if (WIFCONTINUED(st)) return 0;
#endif
    return 1;
}

/* ----------------------------- Job list ----------------------------- */

 Job *find_job_by_id(int id) {
    for (Job *j = g_jobs; j; j = j->next)
        if (j->id == id) return j;
    return NULL;
}

 Proc *find_proc(Job *j, pid_t pid) {
    for (Proc *p = j->procs; p; p = p->next)
        if (p->pid == pid) return p;
    return NULL;
}

 Job *find_job_by_pid(pid_t pid) {
    for (Job *j = g_jobs; j; j = j->next) {
        for (Proc *p = j->procs; p; p = p->next) {
            if (p->pid == pid) return j;
        }
    }
    return NULL;
}

 void unlink_job(Job *j) {
    if (j->prev) j->prev->next = j->next;
    else g_jobs = j->next;
    if (j->next) j->next->prev = j->prev;
    j->prev = j->next = NULL;
}

 void free_job(Job *j) {
    if (!j) return;
    free(j->cmdline);
    Proc *p = j->procs;
    while (p) {
        Proc *n = p->next;
        free(p);
        p = n;
    }
    free(j);
}

/* Discard a job that failed to start (e.g., fork/pipe error).
 * Removes it from the job list and frees all owned resources.
 */
 void ensure_current_valid(void);
void jobctl_discard(Job *j) {
    if (!j) return;
    int dying = j->id;
    unlink_job(j);
    free_job(j);

    if (g_current_id == dying) g_current_id = 0;
    if (g_prev_id == dying)    g_prev_id = 0;
    ensure_current_valid();
}


 Job *last_job(void) {
    Job *t = g_jobs;
    if (!t) return NULL;
    while (t->next) t = t->next;
    return t;
}

/* ----------------------------- current / prev ----------------------------- */

/* Set j as current (+). Old current becomes prev (-). */
 void set_current(Job *j) {
    if (!j) return;
    if (g_current_id != j->id) {
        g_prev_id = g_current_id;
        g_current_id = j->id;
        if (g_prev_id == g_current_id) g_prev_id = 0;
    }
}

 void ensure_current_valid(void) {
    /* If current disappeared, choose:
       1) newest STOPPED
       2) else newest RUNNING
    */
    Job *cur = (g_current_id ? find_job_by_id(g_current_id) : NULL);
    Job *prev = (g_prev_id ? find_job_by_id(g_prev_id) : NULL);

    if (cur && prev && cur->id == prev->id) g_prev_id = 0;

    if (cur) return; /* current is valid */

    int new_cur = 0, new_prev = 0;

    /* scan from tail to head (newest first) */
    for (Job *j = last_job(); j; j = j->prev) {
        if (j->state == JOB_STOPPED) {
            if (!new_cur) new_cur = j->id;
            else { new_prev = j->id; break; }
        }
    }
    if (!new_cur) {
        for (Job *j = last_job(); j; j = j->prev) {
            if (j->state == JOB_RUNNING) {
                if (!new_cur) new_cur = j->id;
                else { new_prev = j->id; break; }
            }
        }
    }

    g_current_id = new_cur;
    g_prev_id = new_prev;
    if (g_prev_id == g_current_id) g_prev_id = 0;

    (void)prev; /* prev auto-fixed by recompute above */
}

 int resolve_special_id(int id) {
    /* 0 => current (+), -1 => previous (-) */
    ensure_current_valid();
    if (id == 0)  return g_current_id;
    if (id == -1) return g_prev_id;
    return id;
}

/* ----------------------------- Recompute job state ----------------------------- */

 void recompute_job_state(Job *j) {
    bool any_running = false;
    bool any_stopped = false;
    bool all_done = true;

    if (!j->procs) {
        j->state = JOB_DONE;
        return;
    }

    for (Proc *p = j->procs; p; p = p->next) {
        if (!p->status_known) {
            all_done = false;
            any_running = true;
            continue;
        }
        if (p->stopped) {
            all_done = false;
            any_stopped = true;
        } else if (!p->exited) {
            all_done = false;
            any_running = true;
        }
    }

    if (all_done) j->state = JOB_DONE;
    else if (any_stopped && !any_running) j->state = JOB_STOPPED;
    else j->state = JOB_RUNNING;
}

/* ----------------------------- TTY control ----------------------------- */

 void give_terminal_to(pid_t pgid) {
    if (g_shell_terminal < 0) return;
    if (!isatty(g_shell_terminal)) return;
    if (pgid <= 0) return;
    (void)tcsetpgrp(g_shell_terminal, pgid);
}

 void take_terminal_back(void) {
    if (g_shell_terminal < 0) return;
    if (!isatty(g_shell_terminal)) return;
    if (g_shell_pgid > 0) (void)tcsetpgrp(g_shell_terminal, g_shell_pgid);
    (void)tcsetattr(g_shell_terminal, TCSADRAIN, &g_shell_tmodes);
}

/* ----------------------------- Public API ----------------------------- */

void jobctl_init(void) {
    g_shell_terminal = STDIN_FILENO;

    g_shell_pgid = getpid();
    (void)setpgid(0, 0); /* best-effort: become process group leader */

    if (isatty(g_shell_terminal)) {
        /* grab tty for shell pgrp */
        (void)tcsetpgrp(g_shell_terminal, g_shell_pgid);
        (void)tcgetattr(g_shell_terminal, &g_shell_tmodes);
    }

    /* Shell ignores interactive job-control signals */
    signal(SIGINT,  SIG_IGN);
    signal(SIGQUIT, SIG_IGN);
    signal(SIGTSTP, SIG_IGN);
    signal(SIGTTIN, SIG_IGN);
    signal(SIGTTOU, SIG_IGN);

    /* We'll reap manually via waitpid in jobctl_reap() / wait_foreground() */
    signal(SIGCHLD, SIG_DFL);
}
 

void jobctl_shutdown(void)
{
    // На всякий случай вернем терминал шеллу
    take_terminal_back();

    // Освободим все jobs, даже если они RUNNING/STOPPED/DONE
    Job *j = g_jobs;
    while (j) {
        Job *n = j->next;

        // если хочешь “культурно” прибить живые jobs перед выходом, можно так:
        // if (j->pgid > 0) kill(-j->pgid, SIGHUP);

        free_job(j);
        j = n;
    }

    g_jobs = NULL;
    g_current_id = 0;
    g_prev_id = 0;
}



Job *jobctl_create(const char *cmdline, bool background) {
    Job *j = calloc(1, sizeof(*j));
    if (!j) return NULL;

    j->id = g_next_id++;
    j->pgid = 0;
    j->background = background;
    j->state = JOB_RUNNING;
    j->cmdline = cmdline ? strdup(cmdline) : NULL;
    j->last_status = 0;

    /* insert at end (newest at tail) */
    if (!g_jobs) {
        g_jobs = j;
    } else {
        Job *t = last_job();
        t->next = j;
        j->prev = t;
    }

    /* new job becomes current */
    set_current(j);
    ensure_current_valid();
    return j;
}

void jobctl_add_pid(Job *j, pid_t pid) {
    if (!j || pid <= 0) return;
    Proc *p = calloc(1, sizeof(*p));
    if (!p) return;
    p->pid = pid;
    p->status_known = false;
    p->exited = false;
    p->stopped = false;
    p->last_status = 0;
    p->next = j->procs;
    j->procs = p;
}

void jobctl_set_pgid(Job *j, pid_t pgid) {
    if (!j) return;
    j->pgid = pgid;
}

int jobctl_job_id(const Job *j) { return j ? j->id : -1; }
pid_t jobctl_job_pgid(const Job *j) { return j ? j->pgid : (pid_t)-1; }

/* Reap all children status changes without blocking. */






/* Wait for a foreground job until it stops or finishes. */
 void wait_foreground(Job *j) {
    while (j && j->state == JOB_RUNNING) {
        int status = 0;
        pid_t pid = waitpid(-j->pgid, &status, WUNTRACED);
        if (pid < 0) {
            if (errno == EINTR) continue;
            break;
        }

        Proc *p = find_proc(j, pid);
        if (p) {
            p->status_known = true;
            p->last_status = status;
            j->last_status = status;

            if (WIFSTOPPED(status)) {
                p->stopped = true;
                p->exited  = false;
            } else {
                p->stopped = false;
                p->exited  = true;
            }
        }

        recompute_job_state(j);
        if (j->state == JOB_STOPPED) set_current(j);
    }
    ensure_current_valid();
}







