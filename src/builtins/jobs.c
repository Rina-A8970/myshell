// jobs, fg, bg, kill

#include "builtins_internal.h"
#include "jobctl.h"

#include <ctype.h>
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

// распознование id джоба 
static int parse_id_maybe_percent(const char *s){
    if (!s)
        return 0;
    if (s[0] == '%')
        return jobctl_parse_job_id(s);
    return atoi(s);
}

// Вывести список job’ов.
int builtin_jobs(ASTNode *node){
    (void)node;
    jobctl_reap();
    jobctl_print_jobs();
    return 0;
}

// Перевести job в foreground.
int builtin_fg(ASTNode *node){
    char **argv = node->u.simple.argv;
    int argc = (int)node->u.simple.argc;

    int id = 0; // 0 = current
    if (argc >= 2)
        id = parse_id_maybe_percent(argv[1]);

    return jobctl_fg(id);
}

// Продолжить/запустить job в фоне.
int builtin_bg(ASTNode *node){
    char **argv = node->u.simple.argv;
    int argc = (int)node->u.simple.argc;

    int id = 0; // 0 = current
    if (argc >= 2)
        id = parse_id_maybe_percent(argv[1]);

    return jobctl_bg(id);
}

// Разобрать аргумент вида -9 -SIGTERM и вернуть сигнал числом через *out_sig
static int parse_signal_spec(const char *s, int *out_sig){
    // не начинается с -
    if (!s || s[0] != '-' || s[1] == '\0')
        return 0;

    const char *p = s + 1; // символ после -

    // если цифра
    if (isdigit((unsigned char)*p))
    {
        char *end = NULL;
        long v = strtol(p, &end, 10);
        if (!end || *end != '\0' || v <= 0 || v > 128)
            return 0; // если парсинг не дошел до конца строки
        *out_sig = (int)v;
        return 1;
    }

    // с сиг
    if (strncmp(p, "SIG", 3) == 0)p += 3;

    struct{     
        const char *name;
        int sig;
    } 
    map[] = {
        {"HUP", SIGHUP},
        {"INT", SIGINT},
        {"QUIT", SIGQUIT},
        {"KILL", SIGKILL},
        {"TERM", SIGTERM},
        {"STOP", SIGSTOP},
        {"TSTP", SIGTSTP},
        {"CONT", SIGCONT},
    };

    // поиск в таблице, при совпадении записывает сигнал
    for (size_t i = 0; i < sizeof(map) / sizeof(map[0]); ++i)
    {
        if (strcmp(p, map[i].name) == 0)
        {
            *out_sig = map[i].sig;
            return 1;
        }
    }

    return 0;
}

// Kill
int builtin_kill(ASTNode *node)
{
    // берём аргументы
    char **argv = node->u.simple.argv;
    int argc = (int)node->u.simple.argc;

    if (argc < 2)
    {
        fprintf(stderr, "kill: usage: kill [-SIG] [%%N|PID|-PGID]\n");
        return 1;
    }

    int sig = SIGTERM; // по умолчанию
    int argi = 1;      // индекс текущего аргумента

    if (argv[argi] && argv[argi][0] == '-')
    {
        int tmp = 0;
        if (parse_signal_spec(argv[argi], &tmp))
        {
            sig = tmp;
            argi++;
        }
    }

    // если после сигнала цели нет
    if (argi >= argc)
    {
        fprintf(stderr, "kill: usage: kill [-SIG] [%%N|PID|-PGID]\n");
        return 1;
    }

    const char *target = argv[argi]; // цель: %N или число

    // Поддержка формата: kill TARGET SIG  
    if (argi + 1 < argc)
    {
        const char *s = argv[argi + 1];
        int tmp = 0;

        // число? (например 19)
        if (s && isdigit((unsigned char)s[0]))
        {
            char *e = NULL;
            long v2 = strtol(s, &e, 10);
            if (!e || *e != '\0' || v2 <= 0 || v2 > 128)
            {
                fprintf(stderr, "kill: bad signal: %s\n", s);
                return 1;
            }
            tmp = (int)v2;
        }
        else
        {
            // строка: SIGSTOP / STOP / SIGTERM / TERM / SIGCONT / CONT ...
            const char *p = s;

            if (p && strncmp(p, "SIG", 3) == 0)
                p += 3;

            if (p && strcmp(p, "TERM") == 0)
                tmp = SIGTERM;
            else if (p && strcmp(p, "KILL") == 0)
                tmp = SIGKILL;
            else if (p && strcmp(p, "INT") == 0)
                tmp = SIGINT;
            else if (p && strcmp(p, "STOP") == 0)
                tmp = SIGSTOP;
            else if (p && strcmp(p, "TSTP") == 0)
                tmp = SIGTSTP;
            else if (p && strcmp(p, "CONT") == 0)
                tmp = SIGCONT;
            else if (p && strcmp(p, "QUIT") == 0)
                tmp = SIGQUIT;
            else if (p && strcmp(p, "HUP") == 0)
                tmp = SIGHUP;
            else
            {
                fprintf(stderr, "kill: bad signal: %s\n", s);
                return 1;
            }
        }

        sig = tmp;
    }

    // цель %N
    if (target[0] == '%')
    {
        int jid = jobctl_parse_job_id(target);

        // плохой job-id.
        if (jid < 0)
        {
            fprintf(stderr, "kill: bad job id: %s\n", target);
            return 1;
        }

        int rc = jobctl_kill_job(jid, sig);
        jobctl_reap();
        return rc;
    }

    // pid  -pgid
    char *end = NULL;
    long v = strtol(target, &end, 10);

    if (!end || *end != '\0' || v == 0)
    {
        fprintf(stderr, "kill: bad pid: %s\n", target);
        return 1;
    }

    int rc = 0;
    if (kill((pid_t)v, sig) < 0)
    {
        fprintf(stderr, "kill: %s: %s\n", target, strerror(errno));
        rc = 1;
    }

    jobctl_reap();
    return rc;
}
