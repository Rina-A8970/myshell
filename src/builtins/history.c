//печатает историю в памяти
 

#include "builtins_internal.h"
#include "input.h"

int builtin_history(ASTNode *node)
{
    (void)node;
    input_history_print();
    return 0;
}
