// пайпы
#include "exec.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

// одна стадия пайплайна
typedef struct Stage{
    ASTNode *node;
    int pipe_err;
} Stage;

// превратить дерево в линейныый массив
void collect_pipeline(ASTNode *n, Stage *arr, size_t *sz, size_t cap, int pipe_err_flag){
    if (!n)
        return; // нет узла

    // если это пайплайн узел
    if (n->kind == AST_PIPELINE)
    {
        // левый получает флаг pipe_err из этого оператора (|& или |)
        collect_pipeline(n->u.pipeline.left, arr, sz, cap, n->u.pipeline.pipe_err);
        // правый получает 0, потому что у него “pipe_err” будет определяться его собственным родителем в дереве
        collect_pipeline(n->u.pipeline.right, arr, sz, cap, 0);
        return;
    }
    // если в массиве есть место записали узел и увеличели колво стадий
    if (*sz < cap)
    {
        arr[*sz].node = n;
        arr[*sz].pipe_err = pipe_err_flag;
        (*sz)++;
    }
}


/*Идея:
    *Собрать стадии
    *Цикл по стадиям:
        создать pipe для связи с next
        fork
        child: setpgid(0, ctx->job_pgid), dup2 fd, закрыть лишнее, выполнить стадию
        parent: setpgid(pid, ctx->job_pgid), закрыть лишнее, продвинуть prev_rea
    *В конце ждать waitpid(-ctx->job_pgid, ...) пока ECHILD
    *Вернуть статус последнего завершившегося процесса
*/
// Запустить пайплайн внутри уже существующей job process group
int exec_pipeline_in_job(ASTNode *node, const ExecCtx *ctx){
    if (!node || node->kind != AST_PIPELINE)
        return 1; // проверка типа

    Stage stages[64]; // максимум 64 стадии
    size_t nst = 0;   // сколько реально набрали
    collect_pipeline(node, stages, &nst, 64, 0);
    if (nst == 0)
        return 0;

    int prev_read = -1;  // хранит read-end предыдущего pipe (который станет stdin текущей стадии).
    int last_status = 0; // последний статус от waitpid

    for (size_t i = 0; i < nst; ++i)
    {
        int pipefd[2] = {-1, -1};

        // если не последняя стадия, создаём pipe
        if (i + 1 < nst)
        {
            if (pipe(pipefd) < 0)
            {
                perror("pipe");
                return 1;
            }
        }

        fflush(NULL);
        pid_t pid = fork();
        if (pid < 0)
        {
            perror("fork");
            return 1;
        }

        // ребенок
        if (pid == 0)
        {
            set_child_signals_default();
            (void)setpgid(0, ctx->job_pgid); // присоединяемся к группе job’а.

            if (prev_read != -1)
                dup2(prev_read, STDIN_FILENO); // если есть вход от предыдущей стадии, делаем его stdin.
            // если есть next стадия
            if (pipefd[1] != -1)
            {
                dup2(pipefd[1], STDOUT_FILENO); // stdout текущей стадии → write end pipe
                if (stages[i].pipe_err)
                    dup2(pipefd[1], STDERR_FILENO); // если |&, то stderr тоже туда
            }

            if (prev_read != -1)
                close(prev_read);
            if (pipefd[0] != -1)
                close(pipefd[0]);
            if (pipefd[1] != -1)
                close(pipefd[1]);

            // если стадия простая команда:
            if (stages[i].node->kind == AST_SIMPLE && stages[i].node->u.simple.argc > 0)
            {
                char **argv = stages[i].node->u.simple.argv; // достали argv
                BuiltinKind bk = builtin_resolve(argv[0]);   // распознали builtin
                if (apply_redirections(stages[i].node) < 0)
                    _exit(1); // елси редиректы не распознались

                if (bk != BUILTIN_NONE)
                {
                    int st = builtin_run(bk, stages[i].node);
                    _exit(st);
                }
                // иначе внешний процесс:
                execvp(argv[0], argv); // ищет команду по PATH
                fprintf(stderr, "%s: %s\n", argv[0], strerror(errno));
                _exit(127);
            }
            // если стадия не SIMPLE, выполняем рекурсивно и выходим.
            else
            {
                int st = exec_node_ctx(stages[i].node, ctx);
                _exit(st);
            }
        }

        (void)setpgid(pid, ctx->job_pgid); // родитель: тоже ставим pgid (гонки)

        if (prev_read != -1)
            close(prev_read);
        if (pipefd[1] != -1)
            close(pipefd[1]);
        prev_read = pipefd[0]; // оставляем prev_read = read-end текущего pipe для следующей стадии
    }

    if (prev_read != -1)
        close(prev_read);

    int status = 0;
    for (;;)
    {
        pid_t w = waitpid(-ctx->job_pgid, &status, 0); // ждёт любого ребёнка из process group
        if (w < 0 && errno == EINTR)
            continue; // повторяем
        if (w < 0 && errno == ECHILD)
            break; // детей больше нет, выходим.
        if (w < 0)
        {
            perror("waitpid");
            return 1;
        }
        last_status = status; // запоминаем последний завершившийся.
    }

    // возвращаем статус в shell-формате
    if (WIFEXITED(last_status))
        return WEXITSTATUS(last_status);
    if (WIFSIGNALED(last_status))
        return 128 + WTERMSIG(last_status);
    return 1;
}


/*Идея:
 *jobctl создаёт запись job’а (id, cmdline, background)
 *мы форкаем стадии
 *объединяем их в одну process group (pgid)
 *регистрируем pid’ы в jobctl
 *возвращаем Job* (jobctl будет управлять fg/bg и печатью)
 */
// Создать пайплайн как job для jobctl
Job *spawn_pipeline_job(ASTNode *pipeline_root, int background, const char *cmdline){
    // собираем стадии
    Stage stages[64];
    size_t nst = 0;
    collect_pipeline(pipeline_root, stages, &nst, 64, 0);
    if (nst == 0)
        return NULL;

    Job *j = jobctl_create(cmdline, background != 0); // создаем джоб
    if (!j)
        return NULL;

    int prev_read = -1;
    pid_t pgid = 0;

    // Цикл по стадиям: создание pipe, fork
    for (size_t i = 0; i < nst; ++i)
    {
        int pipefd[2] = {-1, -1};
        // pipe для связи со следующей стадией
        if (i + 1 < nst)
        {
            if (pipe(pipefd) < 0)
            {
                perror("pipe");
                if (prev_read != -1)
                    close(prev_read);
                jobctl_discard(j); // Выкидываем job
                return NULL;
            }
        }

        fflush(NULL);
        pid_t pid = fork();
        if (pid < 0)
        {
            perror("fork");
            if (pipefd[0] != -1)
                close(pipefd[0]);
            if (pipefd[1] != -1)
                close(pipefd[1]);
            if (prev_read != -1)
                close(prev_read);
            jobctl_discard(j);
            return NULL;
        }

        // ребенок
        if (pid == 0)
        {
            set_child_signals_default();

            if (pgid == 0)
                pgid = getpid();    // первый становится лидером группы
            (void)setpgid(0, pgid); // Помещаем текущий процесс в процесс-группу pgid

            if (prev_read != -1)
                dup2(prev_read, STDIN_FILENO); // Если есть вход от предыдущей команды, подключаем его к stdin

            // Если pipe создан (то есть это не последняя стадия), надо перенаправить stdout (и возможно stderr) в pipe.
            if (pipefd[1] != -1)
            {
                dup2(pipefd[1], STDOUT_FILENO);
                if (stages[i].pipe_err)
                    dup2(pipefd[1], STDERR_FILENO);
            }

            if (prev_read != -1)
                close(prev_read);
            if (pipefd[0] != -1)
                close(pipefd[0]);
            if (pipefd[1] != -1)
                close(pipefd[1]);

            // Если стадия это простая команда типа ls -l
            if (stages[i].node->kind == AST_SIMPLE && stages[i].node->u.simple.argc > 0)
            {
                char **argv = stages[i].node->u.simple.argv;
                BuiltinKind bk = builtin_resolve(argv[0]);
                if (apply_redirections(stages[i].node) < 0)
                    _exit(1);

                // если это BUILTIN
                if (bk != BUILTIN_NONE)
                {
                    int st = builtin_run(bk, stages[i].node);
                    _exit(st);
                }

                execvp(argv[0], argv); // пытаемся запустить внешнюю программу, ищем в PATH
                fprintf(stderr, "%s: %s\n", argv[0], strerror(errno));
                _exit(127);
            }
            // стадия не простая команда
            else
            {
                ExecCtx top = {.job_pgid = 0}; // Создаём контекст исполнения.
                int st = exec_node_ctx(stages[i].node, &top);
                _exit(st);
            }
        }

        // В родителе: если это первый процесс пайплайна, задаём pgid равным его pid.
        if (pgid == 0)
            pgid = pid;
        (void)setpgid(pid, pgid); // помещаем дочерний процесс pid в процесс-группу pgid.

        jobctl_set_pgid(j, pgid); // Запоминаем pgid в структуре job, чтобы потом управлять группой
        jobctl_add_pid(j, pid);   // Добавляем pid этой стадии в job, чтобы потом wait/kill/отслеживание работали.

        if (prev_read != -1)
            close(prev_read);
        if (pipefd[1] != -1)
            close(pipefd[1]);
        prev_read = pipefd[0]; // Сохраняем текущий read-end, он станет stdin для следующей стадии.
    }

    if (prev_read != -1)
        close(prev_read);
    return j; // Возвращаем созданный job
}

// Top-level интерфейс: выполнить пайплайн либо в фоне, либо в fg.
int exec_pipeline_top(ASTNode *node, int background)
{
    if (!node || node->kind != AST_PIPELINE)
        return 1;

    char *s = NULL;
    if (g_exec_cmdline && g_exec_cmdline[0])
        s = strip_trailing_amp(g_exec_cmdline); // если есть исходная строка, убрать хвост &
    else
        s = strdup("(pipeline)");

    Job *j = spawn_pipeline_job(node, background, s); // создать job
    free(s);

    if (!j)
        return 1;

    int jid = jobctl_job_id(j);

    if (background)
    {
        pid_t pg = jobctl_job_pgid(j);
        fprintf(stderr, "[%d] %d\n", jid, (int)pg); // печать [id] pgid
        return 0;
    }

    return jobctl_fg(jid); // foreground: jobctl отдаёт терминал группе, ждёт завершения, возвращает статус.
}
