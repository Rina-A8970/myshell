//jobs, fg, bg, kill


#include "builtins_internal.h"
#include "jobctl.h"

#include <ctype.h>
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

// распознование id джоба в двух форматах
/*Идея:
    *Если s == NULL → 0.
    *Если начинается с % → jobctl_parse_job_id(s).
    *Иначе трактуем как число
*/
static int parse_id_maybe_percent(const char *s)
{
    if (!s) return 0;
    if (s[0] == '%') return jobctl_parse_job_id(s);
    return atoi(s);
}

//Вывести список job’ов.
/*Идея:
    *Игнорировать node
    *Обновить состояния фоновых задач (jobctl_reap)
    *Напечатать список (jobctl_print_jobs)
*/
int builtin_jobs(ASTNode *node)
{
    (void)node;
    jobctl_reap();
    jobctl_print_jobs();
    return 0;
}

//Перевести job в foreground.
/*Идея:
    *Достать argv/argc
    *Если аргумент не дан то id = 0 (текущая job)
    *Если дан то распарсить %N или N
    *Вызвать jobctl_fg(id) и вернуть его статус
*/
int builtin_fg(ASTNode *node)
{
    char **argv = node->u.simple.argv;
    int argc = (int)node->u.simple.argc;

    int id = 0; // 0 = current 
    if (argc >= 2) id = parse_id_maybe_percent(argv[1]);

    return jobctl_fg(id);
}

//Продолжить/запустить job в фоне.
/*Идея: 
    *Достать argv/argc
    *Если аргумент не дан то id = 0 (текущая job)
    *Если дан то распарсить %N или N
    *Вызвать jobctl_bg(id) и вернуть его статус
*/
int builtin_bg(ASTNode *node)
{
    char **argv = node->u.simple.argv;
    int argc = (int)node->u.simple.argc;

    int id = 0; // 0 = current 
    if (argc >= 2) id = parse_id_maybe_percent(argv[1]);

    return jobctl_bg(id);
}

//Разобрать аргумент вида -9 -SIGTERM и вернуть сигнал числом через *out_sig
/*Идея:
    *Проверить, что строка начинается с - и не пустая
    *Если дальше цифра → strtol → сигнал-число.
    *Иначе: опционально убрать префикс SIG и сверить с таблицей имён
    *Если распознали то записать в *out_sig и вернуть 1, иначе 0.
*/
static int parse_signal_spec(const char *s, int *out_sig)
{
    // не начинается с -
    if (!s || s[0] != '-' || s[1] == '\0') return 0;

    const char *p = s + 1; // символ после -

    //если цифра
    if (isdigit((unsigned char)*p)) {
        char *end = NULL;
        long v = strtol(p, &end, 10);
        if (!end || *end != '\0' || v <= 0 || v > 128) return 0; //если парсинг не дошел до конца строки
        *out_sig = (int)v;
        return 1;
    }

    //с сиг
    if (strncmp(p, "SIG", 3) == 0) p += 3;

    struct { const char *name; int sig; } map[] = {
        {"HUP",  SIGHUP},
        {"INT",  SIGINT},
        {"QUIT", SIGQUIT},
        {"KILL", SIGKILL},
        {"TERM", SIGTERM},
        {"STOP", SIGSTOP},
        {"TSTP", SIGTSTP},
        {"CONT", SIGCONT},
    };

    //поиск в таблице, при совпадении записывает сигнал
    for (size_t i = 0; i < sizeof(map)/sizeof(map[0]); ++i) {
        if (strcmp(p, map[i].name) == 0) {
            *out_sig = map[i].sig;
            return 1;
        }
    }

    return 0;
}

//Kill
/*Идея:
    *Если первый аргумент похож на -SIG и успешно распарсился то обновить sig и сдвинуть argi
    *Взять target = argv[argi]
    *Если target начинается с % то распарсить job id
    *Иначе распарсить число через strtol
    *В конце jobctl_reap()
*/
int builtin_kill(ASTNode *node)
{
    //берём аргументы
    char **argv = node->u.simple.argv;
    int argc = (int)node->u.simple.argc;

    if (argc < 2) {
        fprintf(stderr, "kill: usage: kill [-SIG] [%%N|PID|-PGID]\n");
        return 1;
    }

    int sig = SIGTERM; // по умолчанию
    int argi = 1; // индекс текущего аргумента

    if (argv[argi] && argv[argi][0] == '-') {
        int tmp = 0;
        if (parse_signal_spec(argv[argi], &tmp)) {
            sig = tmp;
            argi++;
        }
    }

    //если после сигнала цели нет
    if (argi >= argc) {
        fprintf(stderr, "kill: usage: kill [-SIG] [%%N|PID|-PGID]\n");
        return 1;
    }

    const char *target = argv[argi];//цель: %N или число

    // цель %N
    if (target[0] == '%') {
        int jid = jobctl_parse_job_id(target);

        //плохой job-id.
        if (jid < 0) {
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
    
    if (!end || *end != '\0' || v == 0) {
        fprintf(stderr, "kill: bad pid: %s\n", target);
        return 1;
    }

    int rc = 0;
    if (kill((pid_t)v, sig) < 0) {
        fprintf(stderr, "kill: %s: %s\n", target, strerror(errno));
        rc = 1;
    }

    jobctl_reap();
    return rc;
}
