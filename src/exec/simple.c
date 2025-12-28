// выполнение простых команд

#include "exec.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>


/*Идея:
    *проверить тип узла
    *Если argc == 0 (команды нет, есть только редиректы):применить редиректы в текущем процессе через save/apply/restore
    *Иначе:
        распознать builtin
        если builtin: выполнить в этом же процессе (wrapper) с редиректами
        если не builtin: fork
*/
// Выполнить простую команду внутри уже существующей job-группы
int exec_simple_in_job(ASTNode *node, const ExecCtx *ctx){
    // внутри  wrappe: нет jobctl_create, все дочерние элементы присоединяются к ctx->job_pgid
    
    if (!node || node->kind != AST_SIMPLE)
        return 1; 

    if (node->u.simple.argc == 0)
    {
        // только редиректы
        int saved[3] = {-1, -1, -1}; // сохранить stdio
        if (save_fds(saved) < 0)
            return 1;
        int rc = (apply_redirections(node) < 0) ? 1 : 0; // применить редиректы в текущем процессе
        fflush(NULL);
        restore_fds(saved); // восстановить fd
        return rc;
    }

    char **argv = node->u.simple.argv;        // берём команду.
    BuiltinKind b = builtin_resolve(argv[0]); // узнаём builtin ли это

    
    if (b != BUILTIN_NONE)
    {
        int saved[3] = {-1, -1, -1}; // делаем safe-редиректы
        if (save_fds(saved) < 0)
            return 1;
        if (apply_redirections(node) < 0)
        {
            restore_fds(saved);
            return 1;
        }
        int rc = builtin_run(b, node);
        fflush(NULL);
        restore_fds(saved);
        return rc;
    }

    fflush(NULL);
    pid_t pid = fork(); // создаём ребёнка для exec.
    if (pid < 0)
    {
        perror("fork");
        return 1;
    }

    if (pid == 0)
    {
        set_child_signals_default();
        (void)setpgid(0, ctx->job_pgid); // присоединиться к process group wrapper-job

        // применяем редиректы
        if (apply_redirections(node) < 0)
            _exit(1);
        execvp(argv[0], argv);
        fprintf(stderr, "%s: %s\n", argv[0], strerror(errno));
        _exit(127);
    }

    (void)setpgid(pid, ctx->job_pgid); // родитель на всякий случай тоже ставит pgid

    int status = 0;
    for (;;)
    {
        pid_t w = waitpid(pid, &status, 0); // ждём именно этого ребёнка.
        if (w < 0 && errno == EINTR)
            continue;
        if (w < 0)
        {
            perror("waitpid");
            return 1;
        }
        break;
    }

    // вернуть exit code или 128+signal
    if (WIFEXITED(status))
        return WEXITSTATUS(status);
    if (WIFSIGNALED(status))
        return 128 + WTERMSIG(status);
    return 1;
}


/*Идея:

    *Если argc == 0: только редиректы (save/apply/restore)
    *Определить builtin
    *Если foreground и builtin: выполнить builtin в shell (save/apply/restore)
    *Иначе:
        создать job в jobctl (jobctl_create) с cmdline из argv
        fork
        child: setpgid(0,0) (создать свою группу), редиректы, builtin_run (если builtin) или execvp
        parent: setpgid(pid,pid), зарегистрировать pid/pgid в jobctl
        если background: печать [jid] pid, return 0 иначе: jobctl_fg(jid)
*/
// Выполнить простую команду на верхнем уровне shell’а
int exec_simple_top(ASTNode *node, int background){
    
    if (!node || node->kind != AST_SIMPLE)
        return 1;

    // редиректы без команды.
    if (node->u.simple.argc == 0)
    {
        int saved[3] = {-1, -1, -1};
        if (save_fds(saved) < 0)
            return 1;
        int rc = (apply_redirections(node) < 0) ? 1 : 0;
        fflush(NULL);
        restore_fds(saved);
        return rc;
    }

    // Определяем builtin
    char **argv = node->u.simple.argv;
    BuiltinKind b = builtin_resolve(argv[0]);

    //  не background 
    if (!background && b != BUILTIN_NONE)
    {
        int saved[3] = {-1, -1, -1};
        if (save_fds(saved) < 0)
            return 1;

        // применяем редиректы
        if (apply_redirections(node) < 0)
        {
            restore_fds(saved);
            return 1;
        }

        int rc = builtin_run(b, node); // выполняем builtin прямо в shell
        fflush(NULL);
        restore_fds(saved);
        return rc;
    }

    // делаем job и форкаем
    char *cmdline = join_argv(argv);
    Job *j = jobctl_create(cmdline, background != 0);
    free(cmdline);
    if (!j)
    {
        fprintf(stderr, "jobctl_create: out of memory\n");
        return 1;
    }
    fflush(NULL);
    pid_t pid = fork();
    if (pid < 0)
    {
        perror("fork");
        jobctl_discard(j);
        return 1;
    }

    // ребенок: создать process group и выполнить
    if (pid == 0)
    {
        set_child_signals_default();
        (void)setpgid(0, 0);

        if (apply_redirections(node) < 0)
            _exit(1); // редиректы применяются в ребенка

        // builtins в background исполняются в ребенке
        if (b != BUILTIN_NONE)
        {
            int st = builtin_run(b, node);
            _exit(st);
        }

        // внешний процесс
        execvp(argv[0], argv);
        fprintf(stderr, "%s: %s\n", argv[0], strerror(errno));
        _exit(127);
    }

    // Родитель: зарегистрировать job и решить fg/bg
    (void)setpgid(pid, pid);
    jobctl_set_pgid(j, pid);
    jobctl_add_pid(j, pid);

    int jid = jobctl_job_id(j); // job id для пользователя

    // background: печать [jid] pid, и shell возвращается к prompt.
    if (background)
    {
        fprintf(stderr, "[%d] %d\n", jid, (int)pid);
        return 0;
    }

    return jobctl_fg(jid); // foreground: jobctl отдаёт терминал этой группе, ждёт завершения, возвращает статус.
}
