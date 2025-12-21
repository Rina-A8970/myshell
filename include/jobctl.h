#pragma once

#include <stdbool.h>
#include <sys/types.h>

typedef enum JobState {
    JOB_RUNNING = 0,
    JOB_STOPPED = 1,
    JOB_DONE    = 2,
} JobState;

typedef struct Job Job;

// init/reap 
void jobctl_init(void);
void jobctl_reap(void);
void jobctl_shutdown(void);


// создание джоба
Job  *jobctl_create(const char *cmdline, bool background);
void  jobctl_add_pid(Job *j, pid_t pid);
void  jobctl_set_pgid(Job *j, pid_t pgid);

//геттеры
int   jobctl_job_id(const Job *j);
pid_t jobctl_job_pgid(const Job *j);

// команда jobs
void  jobctl_print_jobs(void);

//парсер джоба
int   jobctl_parse_job_id(const char *s);

//control
int   jobctl_fg(int job_id);             // Переводит job в foreground.
int   jobctl_bg(int job_id);              // Запускает/продолжает job в background
int   jobctl_kill_job(int job_id, int sig); //Посылает сигнал всей job 

// удалить job, которая не смогла нормально стартовать(освобождает память, удаляет ссылки из списка) 
void  jobctl_discard(Job *j);
