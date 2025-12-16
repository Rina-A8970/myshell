#define _POSIX_C_SOURCE 200809L
#include "input.h"
#include "input_priv.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* implemented in input_raw.c */
char *input_readline_raw(const char *prompt);

static char *readline_getline(void) {
    char *line = NULL;
    size_t cap = 0;
    ssize_t n = getline(&line, &cap, stdin);
    if (n < 0) { free(line); return NULL; }

    /* trim trailing newline */
    while (n > 0 && (line[n-1] == '\n' || line[n-1] == '\r')) {
        line[--n] = '\0';
    }
    return line;
}

char *input_readline(const char *prompt) {
    if (isatty(STDIN_FILENO)) {
        return input_readline_raw(prompt);
    }
    return readline_getline();
}

void input_history_print(void) {
    history_load_if_needed();
    history_print();
}

void input_shutdown(void) {
    term_shutdown();
    history_shutdown();
}
