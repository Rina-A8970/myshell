// Дать единый интерфейс чтения строки для shell’а

#include "input.h"
#include "input_priv.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

// raw line editor
char *input_readline_raw(const char *prompt);

// Fallback-вариант чтения строки
static char *readline_getline(void)
{
    char *line = NULL;
    size_t cap = 0;
    ssize_t n = getline(&line, &cap, stdin);
    if (n < 0)
    {
        free(line);
        return NULL;
    }

    // удаляем \n и \r с конца.
    while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r'))
    {
        line[--n] = '\0';
    }
    return line;
}

// Главная точка входа для чтения строки
char *input_readline(const char *prompt)
{
    if (isatty(STDIN_FILENO))
    {
        return input_readline_raw(prompt);
    }
    return readline_getline();
}

// Обёртка для builtin history.
void input_history_print(void)
{
    history_load_if_needed();
    history_print();
}

void input_shutdown(void)
{
    term_shutdown();
    history_shutdown();
}
