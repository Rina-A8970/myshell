// job control
#include "jobctl.h"
#include "jobctl_internal.h"

// сделать job foregroun
int jobctl_fg(int job_id){
    jobctl_reap(); // обновляем таблицу jobs

    int rid = resolve_special_id(job_id); // превращает ввод пользователя в конкретный id

    // если нечего поднимать на fg
    if (rid == 0)
    {
        fprintf(stderr, "fg: no current job\n");
        return 1;
    }

    // если id неправильный
    Job *j = find_job_by_id(rid);
    if (!j)
    {
        fprintf(stderr, "fg: no such job\n");
        return 1;
    }

    set_current(j); // делаем job текущей
    j->background = false;

    give_terminal_to(j->pgid); // терминал теперь принадлежит группе процессов job’а.

    // job была остановлена
    if (j->state == JOB_STOPPED)
    {
        if (kill(-j->pgid, SIGCONT) < 0)
            perror("kill(SIGCONT)");
        for (Proc *p = j->procs; p; p = p->next)
            p->stopped = false;
        j->state = JOB_RUNNING;
    }

    wait_foreground(j); // ждём пока job закончится или снова остановится

    take_terminal_back(); // возвращаем терминал обратно shell’у

    // если job завершилась
    if (j->state == JOB_DONE)
    {
        int st = shell_status_from_wait(j->last_status); // вычисляем статус в формате shell (exitcode или 128+signal)
        jobctl_reap();
        return st;
    }

    // job остановлен
    return shell_status_from_wait(j->last_status);
}

// Продолжить job в фоне:
int jobctl_bg(int job_id){
    jobctl_reap(); // обновляем таблицу jobs

    int rid = resolve_special_id(job_id); //// превращает ввод пользователя в конкретный id

    // если нечего поднимать на bg
    if (rid == 0)
    {
        fprintf(stderr, "bg: no current job\n");
        return 1;
    }

    // если id неправильный
    Job *j = find_job_by_id(rid);
    if (!j)
    {
        fprintf(stderr, "bg: no such job\n");
        return 1;
    }

    set_current(j);
    j->background = true;

    // job была остановлена
    if (j->state == JOB_STOPPED)
    {
        if (kill(-j->pgid, SIGCONT) < 0)
            perror("kill(SIGCONT)");
        for (Proc *p = j->procs; p; p = p->next)
            p->stopped = false;
        j->state = JOB_RUNNING;
    }

    fprintf(stdout, "[%d] Running  %s &\n", j->id, j->cmdline ? j->cmdline : ""); // cmdline может быть NULL
    return 0;
}

// Послать сигнал job’у (всей process group).
int jobctl_kill_job(int job_id, int sig){
    jobctl_reap();

    int rid = resolve_special_id(job_id);
    if (rid == 0)
    {
        fprintf(stderr, "kill: no current job\n");
        return 1;
    }

    Job *j = find_job_by_id(rid);
    if (!j)
    {
        fprintf(stderr, "kill: no such job\n");
        return 1;
    }

    if (j->pgid <= 0)
        return 1; // без pgid мы не можем адресовать группу

    /* Если job остановлена, а мы посылаем “убивающий” сигнал,
       то надо сначала (или сразу после) разбудить SIGCONT,
       иначе она может так и остаться Stopped. */
    if (j->state == JOB_STOPPED && sig != SIGSTOP && sig != SIGTSTP && sig != SIGCONT)
    {
        /* Сначала отправляем целевой сигнал */
        if (kill(-j->pgid, sig) < 0)
        {
            perror("kill");
            return 1;
        }
        // Потом будим
        if (kill(-j->pgid, SIGCONT) < 0)
        {
            perror("kill(SIGCONT)");
        }
        for (Proc *p = j->procs; p; p = p->next)
            p->stopped = false;
        j->state = JOB_RUNNING; // обновляем состояние таблицы
    }
    // в остальных случаях
    else
    {
        if (kill(-j->pgid, sig) < 0)
        {
            perror("kill");
            return 1;
        }
    }

    jobctl_reap();
    return 0;
}
