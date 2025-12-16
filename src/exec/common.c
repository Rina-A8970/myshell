#define _POSIX_C_SOURCE 200809L
#include "exec.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* Current input line (cmdline) while executing AST. */
const char *g_exec_cmdline = NULL;

void set_child_signals_default(void) {
    signal(SIGINT,  SIG_DFL);
    signal(SIGQUIT, SIG_DFL);
    signal(SIGTSTP, SIG_DFL);
    signal(SIGTTIN, SIG_DFL);
    signal(SIGTTOU, SIG_DFL);
    signal(SIGCHLD, SIG_DFL);
}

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
