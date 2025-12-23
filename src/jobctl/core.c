// ядро job control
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

Job *g_jobs = NULL; // двусвязный список job’ов
int g_next_id = 1;  // счётчик id

int g_current_id = 0; /* '+' */
int g_prev_id = 0;    /* '-' */

int g_shell_terminal = -1;     // fd терминала
pid_t g_shell_pgid = -1;       // process group id shell’а.
struct termios g_shell_tmodes; // сохранённые termios настройки shell’а.

/* -----------------------------  хелпперы ----------------------------- */

// Преобразовать enum JobState в строку для печати
const char *state_str(JobState st){
    switch (st)
    {
    case JOB_RUNNING:
        return "Running";
    case JOB_STOPPED:
        return "Stopped";
    case JOB_DONE:
        return "Done";
    }
    return "?";
}

// Превратить waitpid status в “shell-like exit code”
int shell_status_from_wait(int st){
    if (WIFEXITED(st))
        return WEXITSTATUS(st);
    if (WIFSIGNALED(st))
        return 128 + WTERMSIG(st);
    if (WIFSTOPPED(st))
        return 128 + WSTOPSIG(st);
    if (WIFCONTINUED(st))
        return 0;

    return 1;
}

/* ----------------------------- Job list ----------------------------- */

// Найти job по её user-visible id
Job *find_job_by_id(int id){
    for (Job *j = g_jobs; j; j = j->next)
        if (j->id == id)
            return j;
    return NULL;
}

// Найти процесс внутри job по pid.
Proc *find_proc(Job *j, pid_t pid){
    for (Proc *p = j->procs; p; p = p->next)
        if (p->pid == pid)
            return p;
    return NULL;
}

// Найти job, которой принадлежит pid
Job *find_job_by_pid(pid_t pid){
    for (Job *j = g_jobs; j; j = j->next)
    {
        for (Proc *p = j->procs; p; p = p->next)
        {
            if (p->pid == pid)
                return j;
        }
    }
    return NULL;
}

// Вырезать job из двусвязного списка, не освобождая память
void unlink_job(Job *j){
    if (j->prev)
        j->prev->next = j->next;
    else
        g_jobs = j->next;
    if (j->next)
        j->next->prev = j->prev;
    j->prev = j->next = NULL;
}

// Освободить всю память job
void free_job(Job *j){
    if (!j)
        return;
    free(j->cmdline);
    Proc *p = j->procs;
    while (p)
    {
        Proc *n = p->next;
        free(p);
        p = n;
    }
    free(j);
}

void ensure_current_valid(void);

// Удалить job, которая не стартовала нормально
void jobctl_discard(Job *j){
    if (!j)
        return;
    int dying = j->id;
    unlink_job(j);
    free_job(j);

    if (g_current_id == dying)
        g_current_id = 0; // поправить current/prev, чтобы они не ссылались на мёртвый id.
    if (g_prev_id == dying)
        g_prev_id = 0;
    ensure_current_valid();
}

// Вернуть последний элемент списка (самый новый job)
Job *last_job(void){
    Job *t = g_jobs;
    if (!t)
        return NULL;
    while (t->next)
        t = t->next;
    return t;
}

/* ----------------------------- current / prev ----------------------------- */

// Сделать job текущей (+), а старую текущую сдвинуть в previous (-)
void set_current(Job *j){
    if (!j)
        return;
    if (g_current_id != j->id)
    {
        g_prev_id = g_current_id;
        g_current_id = j->id;
        if (g_prev_id == g_current_id)
            g_prev_id = 0;
    }
}

// Если current job исчезла, выбрать новую
void ensure_current_valid(void){

    Job *cur = (g_current_id ? find_job_by_id(g_current_id) : NULL);
    Job *prev = (g_prev_id ? find_job_by_id(g_prev_id) : NULL);

    if (cur && prev && cur->id == prev->id)
        g_prev_id = 0;
    if (cur)
        return; // если текущая есть, то все ок

    int new_cur = 0, new_prev = 0;

    // идем от последней добавленной задачи к первой
    for (Job *j = last_job(); j; j = j->prev)
    {
        // Ищем остановленные задачи
        if (j->state == JOB_STOPPED)
        {
            if (!new_cur)
                new_cur = j->id; // делаем эту остановленную задачей current
            else
            {
                new_prev = j->id;
                break;
            } // она становится previous
        }
    }
    // ни одной остановленной задачи не найдено
    if (!new_cur)
    {
        // идем от новых к старым.
        for (Job *j = last_job(); j; j = j->prev)
        {
            // ищем запущенные задачи
            if (j->state == JOB_RUNNING)
            {
                if (!new_cur)
                    new_cur = j->id; // Первая найденная running-задача становится текущей
                else
                {
                    new_prev = j->id;
                    break;
                } // вторая предыдущей
            }
        }
    }

    g_current_id = new_cur;
    g_prev_id = new_prev;
    if (g_prev_id == g_current_id)
        g_prev_id = 0;

    (void)prev;
}

// Превратить специальные id в конкретный номер
int resolve_special_id(int id){
    // 0 => current (+), -1 => previous (-)
    ensure_current_valid();
    if (id == 0)
        return g_current_id;
    if (id == -1)
        return g_prev_id;
    return id;
}

/* ----------------------------- Recompute job state ----------------------------- */

// Пересчёт состояния job
void recompute_job_state(Job *j){
    bool any_running = false;
    bool any_stopped = false;
    bool all_done = true;

    // если процессов нет → DON
    if (!j->procs)
    {
        j->state = JOB_DONE;
        return;
    }
    // пробежать все Proc
    for (Proc *p = j->procs; p; p = p->next)
    {
        // если статус неизвестен → считать running
        if (!p->status_known)
        {
            all_done = false;
            any_running = true;
            continue;
        }
        // если stopped → отмечаем any_stopped
        if (p->stopped)
        {
            all_done = false;
            any_stopped = true;
        }
        // если не exited → any_running
        else if (!p->exited)
        {
            all_done = false;
            any_running = true;
        }
    }

    // выбрать state
    if (all_done)
        j->state = JOB_DONE;
    else if (any_stopped && !any_running)
        j->state = JOB_STOPPED;
    else
        j->state = JOB_RUNNING;
}

/* ----------------------------- TTY control ----------------------------- */

// Сделать так, чтобы терминал “принадлежал” process group job’а.
void give_terminal_to(pid_t pgid){
    if (g_shell_terminal < 0)
        return;
    if (!isatty(g_shell_terminal))
        return;
    if (pgid <= 0)
        return;
    (void)tcsetpgrp(g_shell_terminal, pgid);
}

// Вернуть терминал shell’у 
void take_terminal_back(void){
    if (g_shell_terminal < 0)
        return;
    if (!isatty(g_shell_terminal))
        return;
    if (g_shell_pgid > 0)
        (void)tcsetpgrp(g_shell_terminal, g_shell_pgid);           // tcsetpgrp возвращает “foreground process group” терминала
    (void)tcsetattr(g_shell_terminal, TCSADRAIN, &g_shell_tmodes); // tcsetattr возвращает настройки терминала
}

/* ----------------------------- Public API ----------------------------- */

// Подготовить shell для job control:
void jobctl_init(void){
    g_shell_terminal = STDIN_FILENO;

    g_shell_pgid = getpid();
    (void)setpgid(0, 0); // shell становится лидером своей process group

    // забирает терминал себе
    if (isatty(g_shell_terminal))
    {
        (void)tcsetpgrp(g_shell_terminal, g_shell_pgid);
        (void)tcgetattr(g_shell_terminal, &g_shell_tmodes);
    }

    // игнорирует интерактивные сигналы
    signal(SIGINT, SIG_IGN);
    signal(SIGQUIT, SIG_IGN);
    signal(SIGTSTP, SIG_IGN);
    signal(SIGTTIN, SIG_IGN);
    signal(SIGTTOU, SIG_IGN);

    // SIGCHLD оставлям дефолтным
    signal(SIGCHLD, SIG_DFL);
}

void jobctl_shutdown(void)
{
    // На всякий случай вернем терминал шеллу
    take_terminal_back();

    // Освободим все jobs, даже если они RUNNING/STOPPED/DONE
    Job *j = g_jobs;
    while (j)
    {
        Job *n = j->next;
        free_job(j);
        j = n;
    }

    g_jobs = NULL;
    g_current_id = 0;
    g_prev_id = 0;
}

// Создать запись job’а и вставить её в конец списк
Job *jobctl_create(const char *cmdline, bool background){
    Job *j = calloc(1, sizeof(*j));
    if (!j)
        return NULL;

    j->id = g_next_id++;
    j->pgid = 0;
    j->background = background;
    j->state = JOB_RUNNING;
    j->cmdline = cmdline ? strdup(cmdline) : NULL;
    j->last_status = 0;

    // вставка в конец
    if (!g_jobs)
    {
        g_jobs = j;
    }
    else
    {
        Job *t = last_job();
        t->next = j;
        j->prev = t;
    }

    /* new job bстановится текущей */
    set_current(j);
    ensure_current_valid();
    return j;
}

// Добавить процесс (pid) в job.
void jobctl_add_pid(Job *j, pid_t pid){
    if (!j || pid <= 0)
        return;
    Proc *p = calloc(1, sizeof(*p));
    if (!p)
        return;
    p->pid = pid;
    p->status_known = false;
    p->exited = false;
    p->stopped = false;
    p->last_status = 0;
    p->next = j->procs;
    j->procs = p;
}

// фиксирует process group id job’а.
void jobctl_set_pgid(Job *j, pid_t pgid){
    if (!j)
        return;
    j->pgid = pgid;
}

// Геттеры
int jobctl_job_id(const Job *j) { return j ? j->id : -1; }
pid_t jobctl_job_pgid(const Job *j) { return j ? j->pgid : (pid_t)-1; }

// Ожидание fg job
void wait_foreground(Job *j){
    while (j && j->state == JOB_RUNNING)
    {
        int status = 0;
        pid_t pid = waitpid(-j->pgid, &status, WUNTRACED); // waitpid по группе
        if (pid < 0)
        {
            if (errno == EINTR)
                continue;

            if (errno == ECHILD)
            {
                for (Proc *p = j->procs; p; p = p->next)
                {
                    if (!p->status_known)
                    {
                        p->status_known = true;
                        p->exited = true;
                        p->stopped = false;
                        p->last_status = j->last_status; /
                    }
                }
                recompute_job_state(j);
                break;
            }

            break;
        }

        Proc *p = find_proc(j, pid); // найти Proc по pid
        if (p)
        {
            p->status_known = true;
            p->last_status = status;
            j->last_status = status;

            if (WIFSTOPPED(status))
            {
                p->stopped = true;
                p->exited = false;
            }
            else
            {
                p->stopped = false;
                p->exited = true; // процесс больше не running
            }
        }

        recompute_job_state(j);
        if (j->state == JOB_STOPPED)
            set_current(j); // если STOPPED, set_current
    }
    ensure_current_valid();
}
