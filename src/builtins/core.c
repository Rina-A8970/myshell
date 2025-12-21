// cd, pwd, echo, exit, help

#include "builtins_internal.h"
#include "builtins_util.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

// реализация cd
/* Идея: 
   * берёт аргумент пути из argv[1]
   * если аргумента нет,пытается перейти в HOME
   * поддерживает ~ через builtin_expand_tilde 
*/
int builtin_cd(ASTNode *node)
{
    const char *arg = NULL;

    if (node && node->kind == AST_SIMPLE && node->u.simple.argv) {
        if (node->u.simple.argc >= 2) arg = node->u.simple.argv[1];
    }

    // cd без args -> HOME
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

//реализация pwd
/* Идея:
    *Игнорировать node
    *Вызвать getcwd в буфер
    *Если ошибка perror и 1, иначе вывести путь (с цветом) и 0.
*/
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

//реализация echo
/*Идея:
    *Взять argv и argc из AST
    *Пройтись по аргументам начиная с 1 (пропустить echo)
    *Печатать аргумент и пробел между ними, В конце \n
*/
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

// реализация exit
/*Идея:
    *Взять код выхода из argv[1], если есть
    *Вернуть специальное значение, где:
        верхние биты = магия
        нижние 8 бит = exit code (0..255)
*/
int builtin_exit(ASTNode *node)
{
    int code = 0;
    if (node->u.simple.argc >= 2) code = atoi(node->u.simple.argv[1]);
    return SHELL_EXIT_MAGIC | (code & 0xff);
}


// реализация help
/*Идея:
    *Игнорировать node
    *Вывести список команд и краткое описание
*/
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
