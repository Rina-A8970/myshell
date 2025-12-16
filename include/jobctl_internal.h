#pragma once
/*
 * jobctl_internal.h
 *
 * Internal declarations for job control implementation.
 * Public consumers should include only jobctl.h.
 */

#include "jobctl.h"

#include <errno.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>
#include "jobctl_internal.h"

/* ----------------------------- Data types ----------------------------- */

typedef struct Proc {
    pid_t pid;
    bool  status_known;
    bool  exited;      /* exited or signaled */
    bool  stopped;
    int   last_status; /* raw wait status */
    struct Proc *next;
} Proc;

struct Job {
    int      id;
    pid_t    pgid;
    bool     background;
    JobState state;
    char    *cmdline;

    int      last_status; /* raw wait status (best-effort) */

    Proc    *procs;
    struct Job *prev, *next;
};

/* Opaque тип, наружу поля не торчат */
typedef struct Job Job;

/* ----------------------------- Globals ----------------------------- */

extern Job  *g_jobs;
extern int   g_next_id;

extern int   g_current_id;
extern int   g_prev_id;

extern int            g_shell_terminal;
extern pid_t          g_shell_pgid;
extern struct termios g_shell_tmodes;

/* ----------------------------- Helpers ----------------------------- */

const char *state_str(JobState st);
int  shell_status_from_wait(int st);

Job  *find_job_by_id(int id);
Proc *find_proc(Job *j, pid_t pid);
Job  *find_job_by_pid(pid_t pid);

void  unlink_job(Job *j);
void  free_job(Job *j);
Job  *last_job(void);

void  set_current(Job *j);
void  ensure_current_valid(void);
int   resolve_special_id(int id);

void  recompute_job_state(Job *j);

void  give_terminal_to(pid_t pgid);
void  take_terminal_back(void);
void  wait_foreground(Job *j);
