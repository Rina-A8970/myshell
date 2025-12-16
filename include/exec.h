#pragma once

#include "parser.h"

// Выполнить AST. Вернуть код завершения (0 — успех, как в shell).
int execute_ast(ASTNode *node);

int execute_ast_with_cmdline(ASTNode *node, const char *cmdline);


#pragma once
#define _POSIX_C_SOURCE 200809L

#include "builtins.h"
#include "jobctl.h"
#include "parser.h"

#include <sys/types.h>

/* Internal execution context:
 * job_pgid == 0  => top-level (shell owns jobs)
 * job_pgid != 0  => running inside wrapper job process; children must join job_pgid,
 *                  and must NOT create jobctl jobs.
 */
typedef struct ExecCtx {
    pid_t job_pgid;
} ExecCtx;

/* Current input line (for wrapper background jobs -> jobs output). */
extern const char *g_exec_cmdline;

/* Signals */
void set_child_signals_default(void);

/* Redirections + fd save/restore */
int  save_fds(int saved[3]);
void restore_fds(int saved[3]);
int  apply_redirections(const ASTNode *node);

/* Small helpers */
char *join_argv(char **argv);
char *strip_trailing_amp(const char *s);

/* Execution primitives (implemented across exec/ (multiple .c files)) */
int exec_simple_in_job(ASTNode *node, const ExecCtx *ctx);
int exec_simple_top(ASTNode *node, int background);

int exec_pipeline_in_job(ASTNode *node, const ExecCtx *ctx);
int exec_pipeline_top(ASTNode *node, int background);

int exec_subshell_ctx(ASTNode *node, const ExecCtx *ctx);
int exec_and_or_ctx(ASTNode *node, const ExecCtx *ctx);
int exec_list_ctx(ASTNode *node, const ExecCtx *ctx);

int spawn_compound_job_bg(ASTNode *node);

/* Dispatcher */
int exec_node_ctx(ASTNode *node, const ExecCtx *ctx);
int exec_node_bg(ASTNode *node, int background);

