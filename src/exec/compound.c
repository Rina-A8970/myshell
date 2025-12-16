#define _POSIX_C_SOURCE 200809L
#include "exec.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

/* Compound execution: subshell, &&/||, command lists, and wrapper background jobs.
 * Wrapper job (spawn_compound_job_bg) runs complex AST in its own process group, so jobctl
 * tracks it like a single job. Children created inside wrapper must join that pgid.
 */

int exec_subshell_ctx(ASTNode *node, const ExecCtx *ctx) {
    if (!node || node->kind != AST_SUBSHELL) return 1;

    fflush(NULL);
    pid_t pid = fork();
    if (pid < 0) { perror("fork"); return 1; }

    if (pid == 0) {
        set_child_signals_default();
        if (ctx->job_pgid) (void)setpgid(0, ctx->job_pgid);
        int st = exec_node_ctx(node->u.subshell.body, ctx);
        _exit(st);
    }

    if (ctx->job_pgid) (void)setpgid(pid, ctx->job_pgid);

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

int exec_and_or_ctx(ASTNode *node, const ExecCtx *ctx) {
    if (!node || node->kind != AST_AND_OR) return 1;

    int left_status = exec_node_ctx(node->u.and_or.left, ctx);

    if (node->u.and_or.is_and) {
        if (left_status == 0) return exec_node_ctx(node->u.and_or.right, ctx);
        return left_status;
    } else {
        if (left_status != 0) return exec_node_ctx(node->u.and_or.right, ctx);
        return left_status;
    }
}

int exec_list_ctx(ASTNode *node, const ExecCtx *ctx) {
    if (!node || node->kind != AST_LIST) return 1;

    if (node->u.list.background) {
        /* inside wrapper: allow background too (spawns another wrapper-ish)
           For a strict учебный вариант, you can forbid nested &, but it's ok. */
        int st = exec_node_bg(node->u.list.left, 1);
        if (node->u.list.right) return exec_node_ctx(node->u.list.right, ctx);
        return st;
    }

    int st = exec_node_ctx(node->u.list.left, ctx);
    if (node->u.list.right) return exec_node_ctx(node->u.list.right, ctx);
    return st;
}

int spawn_compound_job_bg(ASTNode *node) {
    char *s = NULL;
    if (g_exec_cmdline && g_exec_cmdline[0]) s = strip_trailing_amp(g_exec_cmdline);
    else s = strdup("(job)");

    Job *j = jobctl_create(s, 1);
    free(s);

    if (!j) {
        fprintf(stderr, "jobctl_create: out of memory\n");
        return 1;
    }

    fflush(NULL);
    pid_t pid = fork();
    if (pid < 0) { perror("fork"); jobctl_discard(j); return 1; }

    if (pid == 0) {
        set_child_signals_default();
        (void)setpgid(0, 0);              /* pgid = pid */
        pid_t pgid = getpid();

        ExecCtx ctx = {.job_pgid = pgid};
        int st = exec_node_ctx(node, &ctx);
        _exit(st);
    }

    (void)setpgid(pid, pid);
    jobctl_set_pgid(j, pid);
    jobctl_add_pid(j, pid);

    fprintf(stderr, "[%d] %d\n", jobctl_job_id(j), (int)pid);
    return 0;
}
