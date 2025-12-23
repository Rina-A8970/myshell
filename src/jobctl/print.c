// Распечатать список всех job’ов
#include "jobctl.h"
#include "jobctl_internal.h"
#include <sys/wait.h>

//как именно завершилась джоб
static const char *job_display_state(const Job *j)
{
    if (!j)
        return "?";
    if (j->state != JOB_DONE)
        return state_str(j->state);

    for (Proc *p = j->procs; p; p = p->next)
    {
        if (p->status_known && WIFSIGNALED(p->last_status))
        {
            return "Terminated";
        }
    }
    return "Done";
}

//  печать job’ов
void jobctl_print_jobs(void){
    jobctl_reap();
    ensure_current_valid();

    // проход по списку job’ов
    for (Job *j = g_jobs; j; j = j->next)
    {
        char mark = ' ';
        if (j->id == g_current_id)
            mark = '+';
        else if (j->id == g_prev_id)
            mark = '-';

        const char *st = state_str(j->state);
        if (j->state == JOB_DONE)
        {
            st = job_display_state(j);

            fprintf(stdout, "[%d]%c %-10s %s%s\n",
                    j->id, mark, st,
                    j->cmdline ? j->cmdline : "(job)",
                    j->background ? " &" : "");
        }
    }

    //удаление
    Job *j = g_jobs;
    while (j)
    {
        Job *n = j->next;
        if (j->state == JOB_DONE)
        {
            int dying = j->id;
            unlink_job(j);
            free_job(j);
            if (g_current_id == dying)
                g_current_id = 0;
            if (g_prev_id == dying)
                g_prev_id = 0;
        }
        j = n;
    }

    ensure_current_valid();
}
