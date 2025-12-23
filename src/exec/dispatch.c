// диспетчер и публичные точки входа

#include "exec.h"

#include <stdio.h>

// Выполнить узел AST с учётом того, надо ли запускать его в фоне.
int exec_node_bg(ASTNode *node, int background)
{
    if (!node)
        return 0; // если узел NULL

    if (!background)
        return exec_node_ctx(node, &(ExecCtx){.job_pgid = 0}); // если не фон

    // если фон то смотрим тип узла
    switch (node->kind)
    {
    case AST_SIMPLE:
        return exec_simple_top(node, 1);
    case AST_PIPELINE:
        return exec_pipeline_top(node, 1);
    default:
        return spawn_compound_job_bg(node);
    }
}

// Top-level обработка списка
static int exec_list_top(ASTNode *node)
{
    if (!node || node->kind != AST_LIST)
        return 1; // проверка: узел должен быть LIST.

    jobctl_reap(); 

    // если &
    if (node->u.list.background)
    {
        int st = exec_node_bg(node->u.list.left, 1); // запустить левую часть в фоне
        // если есть правая часть, выполняем её в обычном режиме
        if (node->u.list.right)
            return exec_node_ctx(node->u.list.right, &(ExecCtx){.job_pgid = 0});
        return st;
    }

    // ветка ;
    int st = exec_node_ctx(node->u.list.left, &(ExecCtx){.job_pgid = 0}); // выполнить левую часть синхронно
    // затем правая часть (если есть), иначе статус левой
    if (node->u.list.right)
        return exec_node_ctx(node->u.list.right, &(ExecCtx){.job_pgid = 0});
    return st;
}

// Единая точка, корень AST как top-level
static int exec_node_top(ASTNode *node){
    if (!node)
        return 0;
    if (node->kind == AST_LIST)
        return exec_list_top(node);                        // LIST на верхнем уровне обрабатываем отдельной функцией
    return exec_node_ctx(node, &(ExecCtx){.job_pgid = 0}); // всё остальное исполняем как обычный shell
}

// Главный диспетчер выполнения
int exec_node_ctx(ASTNode *node, const ExecCtx *ctx){
    if (!node)
        return 0;

    // внутри job
    if (ctx && ctx->job_pgid != 0)
    {
        switch (node->kind)
        {
        case AST_SIMPLE:
            return exec_simple_in_job(node, ctx);
        case AST_PIPELINE:
            return exec_pipeline_in_job(node, ctx);
        case AST_SUBSHELL:
            return exec_subshell_ctx(node, ctx);
        case AST_AND_OR:
            return exec_and_or_ctx(node, ctx);
        case AST_LIST:
            return exec_list_ctx(node, ctx);
        default:
            return 1;
        }
    }

    // обычный режи
    switch (node->kind)
    {
    case AST_SIMPLE:
        return exec_simple_top(node, 0);
    case AST_PIPELINE:
        return exec_pipeline_top(node, 0);
    case AST_SUBSHELL:
        return exec_subshell_ctx(node, &(ExecCtx){.job_pgid = 0});
    case AST_AND_OR:
        return exec_and_or_ctx(node, &(ExecCtx){.job_pgid = 0});
    case AST_LIST:
        return exec_list_ctx(node, &(ExecCtx){.job_pgid = 0});
    default:
        return 1;
    }
}

// выполнить AST, временно установив g_exec_cmdline, чтобы job control мог показывать правильную строку job’а
int execute_ast_with_cmdline(ASTNode *root, const char *cmdline)
{
    const char *old = g_exec_cmdline; // сохраняем прошлое значение глобалки
    g_exec_cmdline = cmdline;         // ставим текущую строку команды

    jobctl_reap();
    int rc = exec_node_top(root); // выполняем AST как top-level, получаем status

    g_exec_cmdline = old; // возвращаем глобалку обратно
    return rc;
}
// выполнить AST без cmdline.
int execute_ast(ASTNode *root){
    return execute_ast_with_cmdline(root, NULL);
}
