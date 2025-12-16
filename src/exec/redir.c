#define _POSIX_C_SOURCE 200809L
#include "exec.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

/* Save/restore stdio for running builtins in the shell process.
 * IMPORTANT: on partial dup() failure we must close already duplicated fds.
 */

int save_fds(int saved[3]) {
    saved[0] = saved[1] = saved[2] = -1;

    saved[0] = dup(STDIN_FILENO);
    if (saved[0] < 0) goto fail;

    saved[1] = dup(STDOUT_FILENO);
    if (saved[1] < 0) goto fail;

    saved[2] = dup(STDERR_FILENO);
    if (saved[2] < 0) goto fail;

    return 0;

fail:
    perror("dup");
    if (saved[0] >= 0) close(saved[0]);
    if (saved[1] >= 0) close(saved[1]);
    if (saved[2] >= 0) close(saved[2]);
    saved[0] = saved[1] = saved[2] = -1;
    return -1;
}

void restore_fds(int saved[3]) {
    if (saved[0] >= 0) { (void)dup2(saved[0], STDIN_FILENO);  close(saved[0]); }
    if (saved[1] >= 0) { (void)dup2(saved[1], STDOUT_FILENO); close(saved[1]); }
    if (saved[2] >= 0) { (void)dup2(saved[2], STDERR_FILENO); close(saved[2]); }
}

/* Apply node redirections to current process. */
int apply_redirections(const ASTNode *node) {
    for (size_t i = 0; i < node->redir_count; ++i) {
        const Redir *r = &node->redirs[i];
        int fd = -1;
        int target_fd = -1;
        mode_t mode = 0666;

        switch (r->kind) {
        case REDIR_INPUT:
            fd = open(r->filename, O_RDONLY);
            target_fd = STDIN_FILENO;
            break;

        case REDIR_OUTPUT_TRUNC:
            fd = open(r->filename, O_WRONLY | O_CREAT | O_TRUNC, mode);
            target_fd = STDOUT_FILENO;
            break;

        case REDIR_OUTPUT_APPEND:
            fd = open(r->filename, O_WRONLY | O_CREAT | O_APPEND, mode);
            target_fd = STDOUT_FILENO;
            break;

        case REDIR_ERR_TRUNC:
            fd = open(r->filename, O_WRONLY | O_CREAT | O_TRUNC, mode);
            target_fd = STDERR_FILENO;
            break;

        case REDIR_ERR_APPEND:
            fd = open(r->filename, O_WRONLY | O_CREAT | O_APPEND, mode);
            target_fd = STDERR_FILENO;
            break;

        default:
            continue;
        }

        if (fd < 0) {
            perror(r->filename);
            return -1;
        }

        if (dup2(fd, target_fd) < 0) {
            perror("dup2");
            close(fd);
            return -1;
        }
        close(fd);
    }
    return 0;
}
