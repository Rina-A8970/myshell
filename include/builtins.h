#pragma once

#include "parser.h"

typedef enum BuiltinKind {
    BUILTIN_NONE = 0,
    BUILTIN_CD,
    BUILTIN_PWD,
    BUILTIN_ECHO,
    BUILTIN_EXIT,
    BUILTIN_HELP,
    BUILTIN_HISTORY,
    BUILTIN_LS,

    // job control
    BUILTIN_JOBS,
    BUILTIN_FG,
    BUILTIN_BG,
    BUILTIN_KILL,
} BuiltinKind;

BuiltinKind builtin_resolve(const char *name);
int builtin_run(BuiltinKind kind, ASTNode *node);
