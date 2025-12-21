#pragma once

#include "parser.h"

#define _POSIX_C_SOURCE 200809L

#include "builtins.h"
#include "jobctl.h"
#include "parser.h"
#include <sys/types.h>



// Выполнить AST, код завершения 0 — успех
int execute_ast(ASTNode *node);
int execute_ast_with_cmdline(ASTNode *node, const char *cmdline);


/* отвечает на вопрос о том где мы находимся
 * job_pgid == 0  => в главном шелл процессе, шелл владеет job list
 * job_pgid != 0  => внутри wrapper-процесса фоновой job.
 */
typedef struct ExecCtx {
    pid_t job_pgid;
} ExecCtx;

//текущая команда в виде строки
extern const char *g_exec_cmdline;

// сброс обработчиков сигналов, которые shell настроил под себя
void set_child_signals_default(void);

//редиректы
int  save_fds(int saved[3]); //Сохраняет текущие stdin/stdout/stderr (fd 0,1,2)
void restore_fds(int saved[3]); //Возвращает назад 0/1/2 и закрывает сохранённые
int  apply_redirections(const ASTNode *node); //Читает из AST список редиректов и делает open/dup2/close.

//помщники
char *join_argv(char **argv); //Склеивает argv в одну строку:
char *strip_trailing_amp(const char *s); //Убирает финальный & из cmdline

// Примитивы исполнения

//простые командв
int exec_simple_in_job(ASTNode *node, const ExecCtx *ctx);
int exec_simple_top(ASTNode *node, int background);

//пайпы
int exec_pipeline_in_job(ASTNode *node, const ExecCtx *ctx);
int exec_pipeline_top(ASTNode *node, int background);

int exec_subshell_ctx(ASTNode *node, const ExecCtx *ctx); //группа команд в скобках как единый блок
int exec_and_or_ctx(ASTNode *node, const ExecCtx *ctx); // связка из двух частей, начинате с левой
int exec_list_ctx(ASTNode *node, const ExecCtx *ctx); // список команд по очереди:

int spawn_compound_job_bg(ASTNode *node);//сложная конструкция в фоне как одна задача

// диспетчер
int exec_node_ctx(ASTNode *node, const ExecCtx *ctx);
int exec_node_bg(ASTNode *node, int background);

