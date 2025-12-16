#define _POSIX_C_SOURCE 200809L
/*
 * builtins_history.c
 *
 * history: prints in-memory history (input.c owns persistence).
 */

#include "builtins_internal.h"
#include "input.h"

int builtin_history(ASTNode *node)
{
    (void)node;
    input_history_print();
    return 0;
}
