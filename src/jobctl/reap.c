    #define _POSIX_C_SOURCE 200809L
    #include "jobctl.h"
    #include "jobctl_internal.h"

    /* Reap children and update job states (non-blocking). */

    void jobctl_reap(void) {
    int status = 0;

    for (;;) {
        pid_t pid = waitpid(-1, &status, WNOHANG | WUNTRACED
#ifdef WCONTINUED
                            | WCONTINUED
#endif
        );
        if (pid <= 0) break;

        Job *j = find_job_by_pid(pid);
        if (!j) continue;

        Proc *p = find_proc(j, pid);
        if (!p) continue;

        p->status_known = true;
        p->last_status = status;
        j->last_status = status;

        if (WIFSTOPPED(status)) {
            p->stopped = true;
            p->exited  = false;
            recompute_job_state(j);
            if (j->state == JOB_STOPPED) set_current(j);
        }
#ifdef WIFCONTINUED
        else if (WIFCONTINUED(status)) {
            p->stopped = false;
            p->exited  = false;
            recompute_job_state(j);
        }
#endif
        else {
            p->stopped = false;
            p->exited  = true;
            recompute_job_state(j);
        }

        /* notify completion of background jobs */
        if (j->background && j->state == JOB_DONE) {
            fprintf(stderr, "[%d] %s  %s\n",
                    j->id, state_str(j->state),
                    j->cmdline ? j->cmdline : "");
        }
    }

    /* purge DONE jobs */
    Job *j = g_jobs;
    while (j) {
        Job *n = j->next;
        if (j->state == JOB_DONE) {
            int dying = j->id;
            unlink_job(j);
            free_job(j);
            if (g_current_id == dying) g_current_id = 0;
            if (g_prev_id == dying)    g_prev_id = 0;
        }
        j = n;
    }

    ensure_current_valid();
}
