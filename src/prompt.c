#define _POSIX_C_SOURCE 200809L
#include "prompt.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <stdlib.h>

/* Вернуть env var или fallback */
static const char *env_or(const char *name, const char *fallback)
{
    const char *v = getenv(name);
    return (v && v[0]) ? v : fallback;
}

/* basename без аллокаций */
static const char *path_basename(const char *cwd)
{
    if (!cwd || !cwd[0])
        return "?";
    const char *last = strrchr(cwd, '/');
    if (!last)
        return cwd;
    if (last == cwd && last[1] == '\0')
        return "/"; /* "/" */
    return last + 1;
}

void prompt_build(char *buf, size_t cap)
{
    if (!buf || cap == 0)
        return;

    /* Ключевой момент:
       prompt “красивый” только когда мы в интерактиве.
       Мы рисуем prompt в STDERR (raw-редактор тоже рисует туда),
       поэтому проверяем STDERR + STDIN как tty. */
    int interactive = isatty(STDIN_FILENO) && isatty(STDERR_FILENO);

    char host[128];
    if (gethostname(host, sizeof(host)) < 0)
    {
        snprintf(host, sizeof(host), "?");
    }
    else
    {
        host[sizeof(host) - 1] = '\0';
    }

    char cwd[512];
    if (!getcwd(cwd, sizeof(cwd)))
    {
        snprintf(cwd, sizeof(cwd), "?");
    }

    const char *user = env_or("USER", "user");
    const char *base = path_basename(cwd);

    /* “Скелет” промпта как у подруги: user@host:dir$ */
    char plain[1024];
    snprintf(plain, sizeof(plain), "%s@%s:%s$ ", user, host, base);

    if (interactive)
    {
        /* Важно: reset в конце, чтобы стиль не “тёк” дальше по выводу */
        snprintf(buf, cap,
                 "\x1b[1m"                /* bold */
                 "\x1b[3m"                /* italic */
                 "\x1b[38;2;255;105;180m" /* pink */
                 "%s"
                 "\x1b[0m", /* reset */
                 plain);
    }
    else
    {
        /* Не-tty: никаких ESC, только текст */
        snprintf(buf, cap, "%s", plain);
    }
}
