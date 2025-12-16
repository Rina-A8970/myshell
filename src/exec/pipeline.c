#define _POSIX_C_SOURCE 200809L
#include "exec.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

/* Pipeline execution: build stages from AST_PIPELINE, fork each stage and connect with pipes.
 * On errors (pipe/fork), we close any opened fds and discard partially created job.
 */

typedef struct Stage {
    ASTNode *node;
    int      pipe_err;
} Stage;

void collect_pipeline(ASTNode *n, Stage *arr, size_t *sz, size_t cap, int pipe_err_flag) {
    if (!n) return;
    if (n->kind == AST_PIPELINE) {
        collect_pipeline(n->u.pipeline.left,  arr, sz, cap, n->u.pipeline.pipe_err);
        collect_pipeline(n->u.pipeline.right, arr, sz, cap, 0);
        return;
    }
    if (*sz < cap) {
        arr[*sz].node = n;
        arr[*sz].pipe_err = pipe_err_flag;
        (*sz)++;
    }
}

int exec_pipeline_in_job(ASTNode *node, const ExecCtx *ctx) {
    if (!node || node->kind != AST_PIPELINE) return 1;

    Stage stages[64];
    size_t nst = 0;
    collect_pipeline(node, stages, &nst, 64, 0);
    if (nst == 0) return 0;

    int prev_read = -1;
    int last_status = 0;

    for (size_t i = 0; i < nst; ++i) {
        int pipefd[2] = {-1, -1};
        if (i + 1 < nst) {
            if (pipe(pipefd) < 0) { perror("pipe"); return 1; }
        }

        fflush(NULL);
        pid_t pid = fork();
        if (pid < 0) { perror("fork"); return 1; }

        if (pid == 0) {
            set_child_signals_default();
            (void)setpgid(0, ctx->job_pgid);

            if (prev_read != -1) dup2(prev_read, STDIN_FILENO);
            if (pipefd[1] != -1) {
                dup2(pipefd[1], STDOUT_FILENO);
                if (stages[i].pipe_err) dup2(pipefd[1], STDERR_FILENO);
            }

            if (prev_read != -1) close(prev_read);
            if (pipefd[0] != -1) close(pipefd[0]);
            if (pipefd[1] != -1) close(pipefd[1]);

            if (stages[i].node->kind == AST_SIMPLE && stages[i].node->u.simple.argc > 0) {
                char **argv = stages[i].node->u.simple.argv;
                BuiltinKind bk = builtin_resolve(argv[0]);
                if (apply_redirections(stages[i].node) < 0) _exit(1);

                if (bk != BUILTIN_NONE) {
                    int st = builtin_run(bk, stages[i].node);
                    _exit(st);
                }
                execvp(argv[0], argv);
                fprintf(stderr, "%s: %s\n", argv[0], strerror(errno));
                _exit(127);
            } else {
                int st = exec_node_ctx(stages[i].node, ctx);
                _exit(st);
            }
        }

        (void)setpgid(pid, ctx->job_pgid);

        if (prev_read != -1) close(prev_read);
        if (pipefd[1] != -1) close(pipefd[1]);
        prev_read = pipefd[0];
    }

    if (prev_read != -1) close(prev_read);

    int status = 0;
    for (;;) {
        pid_t w = waitpid(-ctx->job_pgid, &status, 0);
        if (w < 0 && errno == EINTR) continue;
        if (w < 0 && errno == ECHILD) break;
        if (w < 0) { perror("waitpid"); return 1; }
        last_status = status;
    }

    if (WIFEXITED(last_status)) return WEXITSTATUS(last_status);
    if (WIFSIGNALED(last_status)) return 128 + WTERMSIG(last_status);
    return 1;
}

Job *spawn_pipeline_job(ASTNode *pipeline_root, int background, const char *cmdline) {
    Stage stages[64];
    size_t nst = 0;
    collect_pipeline(pipeline_root, stages, &nst, 64, 0);
    if (nst == 0) return NULL;

    Job *j = jobctl_create(cmdline, background != 0);
    if (!j) return NULL;

    int prev_read = -1;
    pid_t pgid = 0;

    for (size_t i = 0; i < nst; ++i) {
        int pipefd[2] = {-1, -1};
        if (i + 1 < nst) {
            if (pipe(pipefd) < 0) {
                perror("pipe");
                if (prev_read != -1) close(prev_read);
                jobctl_discard(j);
                return NULL;
            }
        }

        fflush(NULL);
        pid_t pid = fork();
        if (pid < 0) {
            perror("fork");
            if (pipefd[0] != -1) close(pipefd[0]);
            if (pipefd[1] != -1) close(pipefd[1]);
            if (prev_read != -1) close(prev_read);
            jobctl_discard(j);
            return NULL;
        }

        if (pid == 0) {
            set_child_signals_default();

            if (pgid == 0) pgid = getpid();
            (void)setpgid(0, pgid);

            if (prev_read != -1) dup2(prev_read, STDIN_FILENO);
            if (pipefd[1] != -1) {
                dup2(pipefd[1], STDOUT_FILENO);
                if (stages[i].pipe_err) dup2(pipefd[1], STDERR_FILENO);
            }

            if (prev_read != -1) close(prev_read);
            if (pipefd[0] != -1) close(pipefd[0]);
            if (pipefd[1] != -1) close(pipefd[1]);

            if (stages[i].node->kind == AST_SIMPLE && stages[i].node->u.simple.argc > 0) {
                char **argv = stages[i].node->u.simple.argv;
                BuiltinKind bk = builtin_resolve(argv[0]);
                if (apply_redirections(stages[i].node) < 0) _exit(1);

                if (bk != BUILTIN_NONE) {
                    int st = builtin_run(bk, stages[i].node);
                    _exit(st);
                }
                execvp(argv[0], argv);
                fprintf(stderr, "%s: %s\n", argv[0], strerror(errno));
                _exit(127);
            } else {
                ExecCtx top = {.job_pgid = 0};
                int st = exec_node_ctx(stages[i].node, &top);
                _exit(st);
            }
        }

        if (pgid == 0) pgid = pid;
        (void)setpgid(pid, pgid);

        jobctl_set_pgid(j, pgid);
        jobctl_add_pid(j, pid);

        if (prev_read != -1) close(prev_read);
        if (pipefd[1] != -1) close(pipefd[1]);
        prev_read = pipefd[0];
    }

    if (prev_read != -1) close(prev_read);
    return j;
}

int exec_pipeline_top(ASTNode *node, int background) {
    if (!node || node->kind != AST_PIPELINE) return 1;

    /* if you want: use g_exec_cmdline for pipelines too */
    char *s = NULL;
    if (g_exec_cmdline && g_exec_cmdline[0]) s = strip_trailing_amp(g_exec_cmdline);
    else s = strdup("(pipeline)");

    Job *j = spawn_pipeline_job(node, background, s);
    free(s);

    if (!j) return 1;

    int jid = jobctl_job_id(j);

    if (background) {
        pid_t pg = jobctl_job_pgid(j);
        fprintf(stderr, "[%d] %d\n", jid, (int)pg);
        return 0;
    }

    return jobctl_fg(jid);
}
