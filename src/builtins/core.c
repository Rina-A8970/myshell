#define _POSIX_C_SOURCE 200809L
/*
 * builtins_core.c
 *
 * Core builtins required by the assignment:
 *   - cd, pwd, echo, exit, help
 *
 * Notes:
 *  - Foreground builtins run in the shell process (see exec_simple_top),
 *    so be careful to not leak FDs, and to report errors nicely.
 */

#include "builtins_internal.h"
#include "builtins_util.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int builtin_cd(ASTNode *node)
{
    const char *arg = NULL;

    if (node && node->kind == AST_SIMPLE && node->u.simple.argv) {
        if (node->u.simple.argc >= 2) arg = node->u.simple.argv[1];
    }

    /* cd with no args -> HOME */
    if (!arg || arg[0] == '\0') {
        const char *home = builtin_home_dir();
        if (!home) {
            fprintf(stderr, "cd: HOME not set\n");
            return 1;
        }
        if (chdir(home) < 0) {
            perror("cd");
            return 1;
        }
        return 0;
    }

    char *path = builtin_expand_tilde(arg);
    if (!path) {
        fprintf(stderr, "cd: out of memory\n");
        return 1;
    }

    if (chdir(path) < 0) {
        fprintf(stderr, "cd: %s: %s\n", path, strerror(errno));
        free(path);
        return 1;
    }

    free(path);
    return 0;
}

int builtin_pwd(ASTNode *node)
{
    (void)node;
    char buf[4096];

    if (!getcwd(buf, sizeof buf)) {
        perror("pwd");
        return 1;
    }

    printf("%s%s%s\n", out_light_pink(), buf, out_reset());
    return 0;
}

int builtin_echo(ASTNode *node)
{
    char **argv = node->u.simple.argv;
    size_t argc = node->u.simple.argc;

    for (size_t i = 1; i < argc; ++i) {
        fputs(argv[i], stdout);
        if (i + 1 < argc) fputc(' ', stdout);
    }
    fputc('\n', stdout);
    return 0;
}


#define SHELL_EXIT_MAGIC 0x7f000000

int builtin_exit(ASTNode *node)
{
    int code = 0;
    if (node->u.simple.argc >= 2) code = atoi(node->u.simple.argv[1]);

    // Никаких exit() тут. Только просьба “выйти” наверх.
    return SHELL_EXIT_MAGIC | (code & 0xff);
}



int builtin_help(ASTNode *node)
{
    (void)node;
    puts("Builtins:");
    puts("  cd [dir]      - change directory");
    puts("  pwd           - print working directory");
    puts("  echo ...      - print arguments");
    puts("  exit [n]      - exit shell");
    puts("  help          - show this help");
    puts("  history       - print command history");
    puts("Extra:");
    puts("  ls [-a] [dir] - list directory");
    puts("Job control:");
    puts("  jobs          - list jobs");
    puts("  fg [%N|N]     - bring job to foreground");
    puts("  bg [%N|N]     - continue job in background");
    puts("  kill [-SIG] [%N|PID|-PGID] - send signal (jobs only via %N)");
    return 0;
}
