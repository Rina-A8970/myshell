//глобальная строка команды, сброс сигналов в child, и два маленьких хелпера для строк.
 
#include "exec.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

//Текущая строка ввода (cmdline) при выполнении AST.
const char *g_exec_cmdline = NULL;


void set_child_signals_default(void) {
    signal(SIGINT,  SIG_DFL);
    signal(SIGQUIT, SIG_DFL);
    signal(SIGTSTP, SIG_DFL);
    signal(SIGTTIN, SIG_DFL);
    signal(SIGTTOU, SIG_DFL);
    signal(SIGCHLD, SIG_DFL);
}

//Собрать массив аргументов argv в одну строку
/*Идея:
    *Если argv пустой → вернуть "(job)" (fallback).
    *Посчитать общую длину будущей строки.
    *Выделить память.
    *Склеить аргументы с пробелами.
*/
char *join_argv(char **argv) {
    if (!argv || !argv[0]) return strdup("(job)");

    size_t total = 0;
    for (size_t i = 0; argv[i]; ++i) total += strlen(argv[i]) + 1;

    char *s = malloc(total + 1);
    if (!s) return strdup("(job)");
    s[0] = '\0';

    for (size_t i = 0; argv[i]; ++i) {
        strcat(s, argv[i]);
        if (argv[i + 1]) strcat(s, " ");
    }
    return s;
}

//Убрать хвостовой & и пробелы вокруг него из строки команды.
/*Идея:
    *Найти длину n = strlen(s).
    *Срезать trailing whitespace справа.
    *Если последний символ теперь & то убрать его.
    *Снова срезать whitespace справа.
    *Выделить n+1, скопировать первые n символов, поставить '\0
*/
char *strip_trailing_amp(const char *s) {
    if (!s) return strdup("(job)");
    size_t n = strlen(s);

    while (n > 0 && (s[n-1] == ' ' || s[n-1] == '\t')) n--;

    if (n > 0 && s[n-1] == '&') {
        n--;
        while (n > 0 && (s[n-1] == ' ' || s[n-1] == '\t')) n--;
    }

    char *out = malloc(n + 1);
    if (!out) return strdup("(job)");
    memcpy(out, s, n);
    out[n] = '\0';
    return out;
}
