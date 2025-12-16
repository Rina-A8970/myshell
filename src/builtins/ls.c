#define _POSIX_C_SOURCE 200809L
/*
 * builtins_ls.c
 *
 * Minimal "ls" builtin (not a full coreutils clone):
 *  - supports: ls, ls -a, ls DIR, ls -a DIR
 *  - tty-only color output based on file type / executable bit
 */

#include "builtins_internal.h"
#include "builtins_util.h"

#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

int builtin_ls(ASTNode *node)
{
    char **argv = node->u.simple.argv;
    int argc = (int)node->u.simple.argc;

    int show_all = 0;
    const char *path = ".";

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "-a") == 0) { show_all = 1; continue; }
        path = argv[i];
    }

    DIR *d = opendir(path);
    if (!d) {
        fprintf(stderr, "ls: %s: %s\n", path, strerror(errno));
        return 1;
    }

    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        const char *name = ent->d_name;
        if (!show_all && name[0] == '.') continue;

        char full[PATH_MAX];
        if (snprintf(full, sizeof(full), "%s/%s", path, name) >= (int)sizeof(full)) {
            puts(name);
            continue;
        }

        struct stat st;
        if (lstat(full, &st) < 0) {
            puts(name);
            continue;
        }

        const char *c = ls_color_mode(st.st_mode);
        const char *r = isatty(STDOUT_FILENO) ? "\x1b[0m" : "";
        printf("%s%s%s\n", c, name, r);
    }

    closedir(d);
    return 0;
}
