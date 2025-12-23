// парсер job id
#include "jobctl.h"
#include "jobctl_internal.h"

// Преобразовать строку, которую пользователь ввёл в fg/bg/kill, в внутренний id:
int jobctl_parse_job_id(const char *s)
{
    if (!s || !*s)
        return -1;

    if (s[0] == '%')
        s++;

    // специальные
    if (*s == '\0')
        return 0; // "%" -> current
    if (strcmp(s, "+") == 0)
        return 0; // "%+"
    if (strcmp(s, "-") == 0)
        return -1; // "%-"

    char *end = NULL;
    long v = strtol(s, &end, 10); 
    if (!end || *end != '\0' || v <= 0 || v > 1000000)
        return -1;
    return (int)v;
}
