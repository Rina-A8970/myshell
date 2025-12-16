    #define _POSIX_C_SOURCE 200809L
    #include "jobctl.h"
    #include "jobctl_internal.h"

    /* Parse job id syntax: %N, N, %, %%, %+, %-. */

    int jobctl_parse_job_id(const char *s) {
    if (!s || !*s) return -1;

    if (s[0] == '%') s++;

    /* specials */
    if (*s == '\0')          return 0;   /* "%" -> current */
    if (strcmp(s, "+") == 0) return 0;   /* "%+" */
    if (strcmp(s, "-") == 0) return -1;  /* "%-" */

    char *end = NULL;
    long v = strtol(s, &end, 10);
    if (!end || *end != '\0' || v <= 0 || v > 1000000) return -1;
    return (int)v;
}
