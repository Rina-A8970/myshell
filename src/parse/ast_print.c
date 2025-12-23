// дамп дерева AST

#include "parser.h"
#include <stdio.h>
#include "parser.h"
#include <stdio.h>

// печать отчтупов
static void print_indent(FILE *out, int indent)
{
    for (int i = 0; i < indent; ++i)
        fputs("  ", out);
}

// Преобразовать enum RedirKind в строку-оператор
static const char *redir_kind_name(RedirKind k)
{
    switch (k)
    {
    case REDIR_INPUT:
        return "<";
    case REDIR_OUTPUT_TRUNC:
        return ">";
    case REDIR_OUTPUT_APPEND:
        return ">>";
    case REDIR_ERR_TRUNC:
        return "&>";
    case REDIR_ERR_APPEND:
        return "&>>";
    }
    return "?";
}

// Рекурсивно распечатать AST
void ast_dump(const ASTNode *node, FILE *out, int indent)
{
    if (!node)
    {
        print_indent(out, indent);
        fputs("(null)\n", out);
        return;
    }
    print_indent(out, indent);

    // вид AST
    switch (node->kind)
    {
    case AST_SIMPLE:
        fprintf(out, "SIMPLE argc=%zu\n", node->u.simple.argc);
        for (size_t i = 0; i < node->u.simple.argc; ++i)
        {
            print_indent(out, indent + 1);
            fprintf(out, "arg[%zu] = \"%s\"\n", i, node->u.simple.argv[i]);
        }
        break;
    case AST_SUBSHELL:
        fprintf(out, "SUBSHELL\n");
        ast_dump(node->u.subshell.body, out, indent + 1);
        break;
    case AST_PIPELINE:
        fprintf(out, "PIPELINE pipe_err=%d\n", node->u.pipeline.pipe_err ? 1 : 0);
        ast_dump(node->u.pipeline.left, out, indent + 1);
        ast_dump(node->u.pipeline.right, out, indent + 1);
        break;
    case AST_AND_OR:
        fprintf(out, "AND_OR op=%s\n", node->u.and_or.is_and ? "&&" : "||");
        ast_dump(node->u.and_or.left, out, indent + 1);
        ast_dump(node->u.and_or.right, out, indent + 1);
        break;
    case AST_LIST:
        fprintf(out, "LIST sep=%s\n", node->u.list.background ? "&" : ";");
        ast_dump(node->u.list.left, out, indent + 1);
        ast_dump(node->u.list.right, out, indent + 1);
        break;
    }

    // Печать редиректов узла
    if (node->redir_count > 0)
    {
        print_indent(out, indent);
        fprintf(out, "REDIRS (%zu):\n", node->redir_count);
        for (size_t i = 0; i < node->redir_count; ++i)
        {
            const Redir *r = &node->redirs[i];
            print_indent(out, indent + 1);
            fprintf(out, "%s \"%s\"\n", redir_kind_name(r->kind), r->filename);
        }
    }
}