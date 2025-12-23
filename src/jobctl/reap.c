#include "jobctl.h"
#include "jobctl_internal.h"

// Неблокирующе собрать все изменения статуса дочерних процессов и обновить таблицу job’ов
void jobctl_reap(void){
    int status = 0;

    // собираем все события
    for (;;)
    {
        pid_t pid = waitpid(-1, &status, WNOHANG | WUNTRACED | WCONTINUED);
        if (pid <= 0)
            break;

        Job *j = find_job_by_pid(pid); // ищем job, которой принадлежит этот pid
        if (!j)
            continue;

        Proc *p = find_proc(j, pid); // находим конкретный Proc внутри job.
        if (!p)
            continue;

        // Фиксируем статус
        p->status_known = true;
        p->last_status = status;
        j->last_status = status;

        // процесс остановился
        if (WIFSTOPPED(status))
        {
            p->stopped = true;
            p->exited = false;
            recompute_job_state(j);
            if (j->state == JOB_STOPPED)
                set_current(j); // становится текущей
        }

        // процесс продолжился
        else if (WIFCONTINUED(status))
        {
            p->stopped = false;
            p->exited = false;
            recompute_job_state(j);
        }
        // процесс завершился
        else
        {
            p->stopped = false;
            p->exited = true;
            recompute_job_state(j);
        }

        // Уведомление о завершении фоновой job
        /*if (j->background && j->state == JOB_DONE) {
            fprintf(stderr, "[%d] %s  %s\n", j->id, state_str(j->state), j->cmdline ? j->cmdline : "");
        }*/
    }

    // удаляем DONE jobs из списка
    // Job *j = g_jobs;
    /* while (j) {
         Job *n = j->next;
         //если done
         if (j->state == JOB_DONE) {
             int dying = j->id;
             unlink_job(j);
             free_job(j);
             if (g_current_id == dying) g_current_id = 0;
             if (g_prev_id == dying)    g_prev_id = 0;
             j = n;
         }*/
    ensure_current_valid();
}
