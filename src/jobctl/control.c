    #define _POSIX_C_SOURCE 200809L
    #include "jobctl.h"
    #include "jobctl_internal.h"

    /* fg/bg/kill implementation. */

    int jobctl_fg(int job_id) {
    jobctl_reap();

    int rid = resolve_special_id(job_id);
    if (rid == 0) {
        fprintf(stderr, "fg: no current job\n");
        return 1;
    }

    Job *j = find_job_by_id(rid);
    if (!j) {
        fprintf(stderr, "fg: no such job\n");
        return 1;
    }

    set_current(j);
    j->background = false;

    give_terminal_to(j->pgid);

    if (j->state == JOB_STOPPED) {
        if (kill(-j->pgid, SIGCONT) < 0) perror("kill(SIGCONT)");
        for (Proc *p = j->procs; p; p = p->next) p->stopped = false;
        j->state = JOB_RUNNING;
    }

    wait_foreground(j);

    take_terminal_back();

    if (j->state == JOB_DONE) {
        int st = shell_status_from_wait(j->last_status);
        jobctl_reap(); /* will prune */
        return st;
    }

    /* stopped */
    return shell_status_from_wait(j->last_status);
}

int jobctl_bg(int job_id) {
    jobctl_reap();

    int rid = resolve_special_id(job_id);
    if (rid == 0) {
        fprintf(stderr, "bg: no current job\n");
        return 1;
    }

    Job *j = find_job_by_id(rid);
    if (!j) {
        fprintf(stderr, "bg: no such job\n");
        return 1;
    }

    set_current(j);
    j->background = true;

    if (j->state == JOB_STOPPED) {
        if (kill(-j->pgid, SIGCONT) < 0) perror("kill(SIGCONT)");
        for (Proc *p = j->procs; p; p = p->next) p->stopped = false;
        j->state = JOB_RUNNING;
    }

    fprintf(stdout, "[%d] Running  %s &\n",
            j->id, j->cmdline ? j->cmdline : "");
    return 0;
}

int jobctl_kill_job(int job_id, int sig) {
    jobctl_reap();

    int rid = resolve_special_id(job_id);
    if (rid == 0) {
        fprintf(stderr, "kill: no current job\n");
        return 1;
    }

    Job *j = find_job_by_id(rid);
    if (!j) {
        fprintf(stderr, "kill: no such job\n");
        return 1;
    }

    if (j->pgid <= 0) return 1;

    /* Если job остановлена, а мы посылаем “убивающий” сигнал,
       то надо сначала (или сразу после) разбудить SIGCONT,
       иначе она может так и остаться Stopped. */
    if (j->state == JOB_STOPPED && sig != SIGSTOP && sig != SIGTSTP && sig != SIGCONT) {
        /* Сначала отправляем целевой сигнал */
        if (kill(-j->pgid, sig) < 0) {
            perror("kill");
            return 1;
        }
        /* Потом будим */
        if (kill(-j->pgid, SIGCONT) < 0) {
            perror("kill(SIGCONT)");
            /* не фейлим: основной сигнал уже ушёл */
        }
        for (Proc *p = j->procs; p; p = p->next) p->stopped = false;
        j->state = JOB_RUNNING;
    } else {
        if (kill(-j->pgid, sig) < 0) {
            perror("kill");
            return 1;
        }
    }

    jobctl_reap();
    return 0;
}
