#define _POSIX_C_SOURCE 200809L
#include "exec.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

/* Simple command execution (no pipes). */
int exec_simple_in_job(ASTNode *node, const ExecCtx *ctx) {
    /* inside wrapper: NO jobctl_create, all children join ctx->job_pgid */
    if (!node || node->kind != AST_SIMPLE) return 1;

    if (node->u.simple.argc == 0) {
        /* only redirections */
        int saved[3] = {-1,-1,-1};
        if (save_fds(saved) < 0) return 1;
        int rc = (apply_redirections(node) < 0) ? 1 : 0;
        fflush(NULL);
        restore_fds(saved);
        return rc;
    }

    char **argv = node->u.simple.argv;
    BuiltinKind b = builtin_resolve(argv[0]);

    /* builtins inside wrapper can run in this same process */
    if (b != BUILTIN_NONE) {
        int saved[3] = {-1,-1,-1};
        if (save_fds(saved) < 0) return 1;
        if (apply_redirections(node) < 0) {
            restore_fds(saved);
            return 1;
        }
        int rc = builtin_run(b, node);
        fflush(NULL);
        restore_fds(saved);
        return rc;
    }

    fflush(NULL);
    pid_t pid = fork();
    if (pid < 0) { perror("fork"); return 1; }

    if (pid == 0) {
        set_child_signals_default();
        (void)setpgid(0, ctx->job_pgid);

        if (apply_redirections(node) < 0) _exit(1);
        execvp(argv[0], argv);
        fprintf(stderr, "%s: %s\n", argv[0], strerror(errno));
        _exit(127);
    }

    (void)setpgid(pid, ctx->job_pgid);

    int status = 0;
    for (;;) {
        pid_t w = waitpid(pid, &status, 0);
        if (w < 0 && errno == EINTR) continue;
        if (w < 0) { perror("waitpid"); return 1; }
        break;
    }

    if (WIFEXITED(status)) return WEXITSTATUS(status);
    if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
    return 1;
}

int exec_simple_top(ASTNode *node, int background) {
    if (!node || node->kind != AST_SIMPLE) return 1;

    if (node->u.simple.argc == 0) {
        int saved[3] = {-1,-1,-1};
        if (save_fds(saved) < 0) return 1;
        int rc = (apply_redirections(node) < 0) ? 1 : 0;
        fflush(NULL);
        restore_fds(saved);
        return rc;
    }

    char **argv = node->u.simple.argv;
    BuiltinKind b = builtin_resolve(argv[0]);

    /* foreground builtin -> run in shell */
    if (!background && b != BUILTIN_NONE) {
        int saved[3] = {-1,-1,-1};
        if (save_fds(saved) < 0) return 1;

        if (apply_redirections(node) < 0) {
            restore_fds(saved);
            return 1;
        }

        int rc = builtin_run(b, node);
        fflush(NULL);
        restore_fds(saved);
        return rc;
    }

    char *cmdline = join_argv(argv);
    Job *j = jobctl_create(cmdline, background != 0);
    free(cmdline);
    if (!j) {
        fprintf(stderr, "jobctl_create: out of memory\n");
        return 1;
    }

    fflush(NULL);
    pid_t pid = fork();
    if (pid < 0) { perror("fork"); jobctl_discard(j); return 1; }

    if (pid == 0) {
        set_child_signals_default();
        (void)setpgid(0, 0);

        if (apply_redirections(node) < 0) _exit(1);

        /* builtins in background run in child */
        if (b != BUILTIN_NONE) {
            int st = builtin_run(b, node);
            _exit(st);
        }

        execvp(argv[0], argv);
        fprintf(stderr, "%s: %s\n", argv[0], strerror(errno));
        _exit(127);
    }

    (void)setpgid(pid, pid);
    jobctl_set_pgid(j, pid);
    jobctl_add_pid(j, pid);

    int jid = jobctl_job_id(j);

    if (background) {
        fprintf(stderr, "[%d] %d\n", jid, (int)pid);
        return 0;
    }

    return jobctl_fg(jid);
}
