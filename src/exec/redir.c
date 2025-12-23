// редиректы с процесами

#include "exec.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

// Сохранить текущие stdin/stdout/stderr как “резервные копии” (дубликаты fd), чтобы потом восстановить.
int save_fds(int saved[3])
{
    saved[0] = saved[1] = saved[2] = -1;

    saved[0] = dup(STDIN_FILENO); // dup делает копию fd (новый номер fd указывает на тот же open-file description).
    if (saved[0] < 0)
        goto fail;

    saved[1] = dup(STDOUT_FILENO);
    if (saved[1] < 0)
        goto fail;

    saved[2] = dup(STDERR_FILENO);
    if (saved[2] < 0)
        goto fail;

    return 0;

fail:
    perror("dup");
    if (saved[0] >= 0)
        close(saved[0]);
    if (saved[1] >= 0)
        close(saved[1]);
    if (saved[2] >= 0)
        close(saved[2]);
    saved[0] = saved[1] = saved[2] = -1;
    return -1;
}

// Восстановить stdin/stdout/stderr обратно, используя сохранённые копии.
void restore_fds(int saved[3]){
    if (saved[0] >= 0)
    {
        (void)dup2(saved[0], STDIN_FILENO);
        close(saved[0]);
    }
    if (saved[1] >= 0)
    {
        (void)dup2(saved[1], STDOUT_FILENO);
        close(saved[1]);
    }
    if (saved[2] >= 0)
    {
        (void)dup2(saved[2], STDERR_FILENO);
        close(saved[2]);
    }
}
// Применить редиректы узла AST к текущему процессу:
int apply_redirections(const ASTNode *node)
{
    for (size_t i = 0; i < node->redir_count; ++i)
    {
        const Redir *r = &node->redirs[i]; // текущий редирект
        int fd = -1;                       // то, что вернул open
        int target_fd = -1;                // куда dup2’ить
        mode_t mode = 0666;

        switch (r->kind)
        {
        // < file
        case REDIR_INPUT:
            fd = open(r->filename, O_RDONLY);
            target_fd = STDIN_FILENO;
            break;

        // > file
        case REDIR_OUTPUT_TRUNC:
            fd = open(r->filename, O_WRONLY | O_CREAT | O_TRUNC, mode);
            target_fd = STDOUT_FILENO;
            break;

        // >> file
        case REDIR_OUTPUT_APPEND:
            fd = open(r->filename, O_WRONLY | O_CREAT | O_APPEND, mode);
            target_fd = STDOUT_FILENO;
            break;

        // &> file
        case REDIR_ERR_TRUNC:
            fd = open(r->filename, O_WRONLY | O_CREAT | O_TRUNC, mode);
            target_fd = STDERR_FILENO;
            break;

        // &>> file
        case REDIR_ERR_APPEND:
            fd = open(r->filename, O_WRONLY | O_CREAT | O_APPEND, mode);
            target_fd = STDERR_FILENO;
            break;

        default:
            continue;
        }

        if (fd < 0)
        {
            perror(r->filename);
            return -1;
        }

        if (dup2(fd, target_fd) < 0)
        {
            perror("dup2");
            close(fd);
            return -1;
        }
        close(fd);
    }
    return 0;
}
