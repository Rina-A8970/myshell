#define _POSIX_C_SOURCE 200809L
/*
 * builtins_dispatch.c
 *
 * - builtin_resolve: string -> enum BuiltinKind
 * - builtin_run: dispatch enum -> implementation
 *
 * This file is intentionally tiny so "what is a builtin" stays separate
 * from "how builtin X works".
 */

#include "builtins.h"
#include "builtins_internal.h"

#include <string.h>

BuiltinKind builtin_resolve(const char *name)
{
    if (!name) return BUILTIN_NONE;

    /* core */
    if (strcmp(name, "cd") == 0)      return BUILTIN_CD;
    if (strcmp(name, "pwd") == 0)     return BUILTIN_PWD;
    if (strcmp(name, "echo") == 0)    return BUILTIN_ECHO;
    if (strcmp(name, "exit") == 0)    return BUILTIN_EXIT;
    if (strcmp(name, "help") == 0)    return BUILTIN_HELP;

    /* optional extras implemented */
    if (strcmp(name, "history") == 0) return BUILTIN_HISTORY;
    if (strcmp(name, "ls") == 0)      return BUILTIN_LS;

    /* job control */
    if (strcmp(name, "jobs") == 0)    return BUILTIN_JOBS;
    if (strcmp(name, "fg") == 0)      return BUILTIN_FG;
    if (strcmp(name, "bg") == 0)      return BUILTIN_BG;
    if (strcmp(name, "kill") == 0)    return BUILTIN_KILL;

    return BUILTIN_NONE;
}

int builtin_run(BuiltinKind kind, ASTNode *node)
{
    switch (kind) {
    case BUILTIN_CD:      return builtin_cd(node);
    case BUILTIN_PWD:     return builtin_pwd(node);
    case BUILTIN_ECHO:    return builtin_echo(node);
    case BUILTIN_EXIT:    return builtin_exit(node);
    case BUILTIN_HELP:    return builtin_help(node);
    case BUILTIN_HISTORY: return builtin_history(node);
    case BUILTIN_LS:      return builtin_ls(node);

    case BUILTIN_JOBS:    return builtin_jobs(node);
    case BUILTIN_FG:      return builtin_fg(node);
    case BUILTIN_BG:      return builtin_bg(node);
    case BUILTIN_KILL:    return builtin_kill(node);

    case BUILTIN_NONE:
    default:
        return 1;
    }
}
