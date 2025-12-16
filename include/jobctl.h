#pragma once

#include <stdbool.h>
#include <sys/types.h>

typedef enum JobState {
    JOB_RUNNING = 0,
    JOB_STOPPED = 1,
    JOB_DONE    = 2,
} JobState;

/* opaque */
typedef struct Job Job;

/* init/reap */
void jobctl_init(void);
void jobctl_reap(void);
void jobctl_shutdown(void);


/* job create / populate */
Job  *jobctl_create(const char *cmdline, bool background);
void  jobctl_add_pid(Job *j, pid_t pid);
void  jobctl_set_pgid(Job *j, pid_t pgid);

/* helpers (do NOT expose struct fields) */
int   jobctl_job_id(const Job *j);
pid_t jobctl_job_pgid(const Job *j);

/* user-facing builtins */
void  jobctl_print_jobs(void);

/* job-id parser:
   accepts: "%N", "N", "%", "%%", "%+", "%-" */
int   jobctl_parse_job_id(const char *s);

/* control */
int   jobctl_fg(int job_id);              /* returns shell-like status */
int   jobctl_bg(int job_id);              /* returns 0/1 */
int   jobctl_kill_job(int job_id, int sig); /* returns 0/1 */

/* discard job that failed to start (frees memory, unlinks from list) */
void  jobctl_discard(Job *j);
