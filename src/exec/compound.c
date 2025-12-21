//выполнение конструкций, которые не являются одной простой командой:
 
#include "exec.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

//Выполнить ( ... ) как subshell:
/*Идея:
    *Проверить, что node типа AST_SUBSHELL.
    *fflush(NULL) чтобы не задвоить буферы после fork.
    *fork().
    *В child:
        вернуть сигналы по умолчанию
        если есть ctx->job_pgid, присоединиться к группе
        выполнить exec_node_ctx(body, ctx)
        _exit(st)
    *В parent:
        если есть job_pgid, тоже попытаться setpgid(pid, job_pgid)
        ждать waitpid (с обработкой EINTR)
        вернуть статус как shell: WEXITSTATUS или 128+signal
*/
int exec_subshell_ctx(ASTNode *node, const ExecCtx *ctx) {
    if (!node || node->kind != AST_SUBSHELL) return 1;

    fflush(NULL);
    pid_t pid = fork();
    if (pid < 0) { perror("fork"); return 1; }

    // если ребенок
    if (pid == 0) {
        set_child_signals_default();
        if (ctx->job_pgid) (void)setpgid(0, ctx->job_pgid);
        int st = exec_node_ctx(node->u.subshell.body, ctx); //AST внутри скобок
        _exit(st); //выйти немедленно, без stdio cleanup родителя
    }

    if (ctx->job_pgid) (void)setpgid(pid, ctx->job_pgid); //родитель тоже пытается установить pgid ребёнку

    int status = 0;
    for (;;) {
        pid_t w = waitpid(pid, &status, 0); //ждём конкретного ребёнка
        if (w < 0 && errno == EINTR) continue;
        if (w < 0) { perror("waitpid"); return 1; }
        break;
    }

    if (WIFEXITED(status)) return WEXITSTATUS(status); // ребенок нормально завершился
    if (WIFSIGNALED(status)) return 128 + WTERMSIG(status); // был убит сигналом
    return 1;
}

//пайпы
/*Идея:
    *Проверить AST_AND_OR
    *Выполнить левую часть → left_status
    *если && если left_status==0 выполнить right и вернуть его статус
    *если || left_status!=0 → выполнить right
*/
int exec_and_or_ctx(ASTNode *node, const ExecCtx *ctx) {
    if (!node || node->kind != AST_AND_OR) return 1; //защита и проверка типа узла.

    int left_status = exec_node_ctx(node->u.and_or.left, ctx);//    int left_status = exec_node_ctx(node->u.and_or.left, ctx);

    //&&
    if (node->u.and_or.is_and) {
        if (left_status == 0) return exec_node_ctx(node->u.and_or.right, ctx);
        return left_status; //иначе возвращаем левый статус
    } 
    // ||
    else {
        if (left_status != 0) return exec_node_ctx(node->u.and_or.right, ctx);
        return left_status; // иначе возвращаем левый статус
    }
}

//Реализовать список команд
/*Идея:
    *Проверить AST_LIST.
    *Если background==true: запустить левую часть как background через exec_node_bg(left, 1) затем выполнить правую (если есть)
    *Если background==false: выполнить левую в этом контексте затем правую
*/
int exec_list_ctx(ASTNode *node, const ExecCtx *ctx) {
    if (!node || node->kind != AST_LIST) return 1;

    //&&
    if (node->u.list.background) {
        //допускают вложенные & даже внутри wrappe
        int st = exec_node_bg(node->u.list.left, 1); //выполняем левую часть как фоновую
        //если есть правая часть, выполняем её в текущем контексте и возвращаем её статус.
        if (node->u.list.right) return exec_node_ctx(node->u.list.right, ctx);
        return st;
    }

    // ;
    int st = exec_node_ctx(node->u.list.left, ctx); //обычный ; выполняем левую часть синхронно.
    if (node->u.list.right) return exec_node_ctx(node->u.list.right, ctx);
    return st;
}

//Запустить сложный AST в фоне так, чтобы jobctl видел это как одну job
/*Идея:
    *Сделать строку cmdline для job
    *Создать job
    *fork wrapper
*/
int spawn_compound_job_bg(ASTNode *node) {
    char *s = NULL; //строка для отображения job 
    if (g_exec_cmdline && g_exec_cmdline[0]) s = strip_trailing_amp(g_exec_cmdline); //убирает & и пробелы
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

    //ребенок
    if (pid == 0) {
        set_child_signals_default(); //сбрасываем сигналы
        (void)setpgid(0, 0);    //создать новую process group, где pgid = pid текущего процесса
        pid_t pgid = getpid(); //теперь pgid равен pid wrapper’а

        //создаём контекст исполнения
        ExecCtx ctx = {.job_pgid = pgid}; // процессы должны присоединиться к этой группе
        int st = exec_node_ctx(node, &ctx);
        _exit(st);
    }

    (void)setpgid(pid, pid); //родитель на всякий случай тоже ставит pgid ребёнку
    jobctl_set_pgid(j, pid);
    jobctl_add_pid(j, pid);

    fprintf(stderr, "[%d] %d\n", jobctl_job_id(j), (int)pid);
    return 0;
}
