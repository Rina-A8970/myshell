#define _POSIX_C_SOURCE 200809L
#include "exec.h"


#include <stdio.h>

/* Dispatcher + public API entry points. */

int exec_node_bg(ASTNode *node, int background) {
    if (!node) return 0;

    if (!background) return exec_node_ctx(node, &(ExecCtx){.job_pgid = 0});

    switch (node->kind) {
    case AST_SIMPLE:
        return exec_simple_top(node, 1);
    case AST_PIPELINE:
        return exec_pipeline_top(node, 1);
    default:
        return spawn_compound_job_bg(node);
    }
}

static int exec_list_top(ASTNode *node) {
    if (!node || node->kind != AST_LIST) return 1;

    jobctl_reap();

    if (node->u.list.background) {
        int st = exec_node_bg(node->u.list.left, 1);
        if (node->u.list.right) return exec_node_ctx(node->u.list.right, &(ExecCtx){.job_pgid = 0});
        return st;
    }

    int st = exec_node_ctx(node->u.list.left, &(ExecCtx){.job_pgid = 0});
    if (node->u.list.right) return exec_node_ctx(node->u.list.right, &(ExecCtx){.job_pgid = 0});
    return st;
}

static int exec_node_top(ASTNode *node) {
    if (!node) return 0;
    if (node->kind == AST_LIST) return exec_list_top(node);
    return exec_node_ctx(node, &(ExecCtx){.job_pgid = 0});
}

int exec_node_ctx(ASTNode *node, const ExecCtx *ctx) {
    if (!node) return 0;

    if (ctx && ctx->job_pgid != 0) {
        switch (node->kind) {
        case AST_SIMPLE:   return exec_simple_in_job(node, ctx);
        case AST_PIPELINE: return exec_pipeline_in_job(node, ctx);
        case AST_SUBSHELL: return exec_subshell_ctx(node, ctx);
        case AST_AND_OR:   return exec_and_or_ctx(node, ctx);
        case AST_LIST:     return exec_list_ctx(node, ctx);
        default:           return 1;
        }
    }

    switch (node->kind) {
    case AST_SIMPLE:   return exec_simple_top(node, 0);
    case AST_PIPELINE: return exec_pipeline_top(node, 0);
    case AST_SUBSHELL: return exec_subshell_ctx(node, &(ExecCtx){.job_pgid = 0});
    case AST_AND_OR:   return exec_and_or_ctx(node, &(ExecCtx){.job_pgid = 0});
    case AST_LIST:     return exec_list_ctx(node, &(ExecCtx){.job_pgid = 0});
    default:
        return 1;
    }
}

int execute_ast_with_cmdline(ASTNode *root, const char *cmdline) {
    const char *old = g_exec_cmdline;
    g_exec_cmdline = cmdline;

    jobctl_reap();
    int rc = exec_node_top(root);

    g_exec_cmdline = old;
    return rc;
}

int execute_ast(ASTNode *root) {
    return execute_ast_with_cmdline(root, NULL);
}
