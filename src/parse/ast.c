#include "parser.h"
#include <stdlib.h>

// освобождение
void ast_free(ASTNode *node)
{
    if (!node)
        return;

    for (size_t i = 0; i < node->redir_count; ++i)
    {
        free(node->redirs[i].filename);
    }
    free(node->redirs);

    switch (node->kind)
    {
    case AST_SIMPLE:
        for (size_t i = 0; i < node->u.simple.argc; ++i)
            free(node->u.simple.argv[i]);
        free(node->u.simple.argv);
        break;
    case AST_SUBSHELL:
        ast_free(node->u.subshell.body);
        break;
    case AST_PIPELINE:
        ast_free(node->u.pipeline.left);
        ast_free(node->u.pipeline.right);
        break;
    case AST_AND_OR:
        ast_free(node->u.and_or.left);
        ast_free(node->u.and_or.right);
        break;
    case AST_LIST:
        ast_free(node->u.list.left);
        ast_free(node->u.list.right);
        break;
    }

    free(node);
}
