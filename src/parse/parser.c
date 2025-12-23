// парсер
#include "parser.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// --------------------- Внутренние утилиты памяти ---------------------

static void *px_malloc(size_t size)
{
    void *p = malloc(size);
    if (!p)
    {
        fprintf(stderr, "minishell-parser: out of memory while malloc(%zu)\n", size);
        abort();
    }
    return p;
}

static void *px_calloc(size_t n, size_t size)
{
    void *p = calloc(n, size);
    if (!p)
    {
        fprintf(stderr, "minishell-parser: out of memory while calloc(%zu,%zu)\n", n, size);
        abort();
    }
    return p;
}

static void *px_realloc(void *ptr, size_t size)
{
    void *p = realloc(ptr, size);
    if (!p)
    {
        fprintf(stderr, "minishell-parser: out of memory while realloc(%zu)\n", size);
        abort();
    }
    return p;
}

static char *px_strdup(const char *s)
{
    if (!s)
        return NULL;
    size_t len = strlen(s);
    char *r = px_malloc(len + 1);
    memcpy(r, s, len + 1);
    return r;
}

// ---------------------- Внутреннее состояние парсера ----------------------

typedef struct Parser
{
    const TokenVec *tokens;
    size_t pos;    // индекс текущего токена
    LexError *err; // используем ту же структуру, что и лексер
} Parser;

// “посмотреть текущий токен, не съедая”.
static const Token *parser_peek(const Parser *p)
{
    if (p->pos >= p->tokens->size)
        return NULL;
    return &p->tokens->data[p->pos];
}

/* static const Token *parser_prev(const Parser *p)
{
    if (p->pos == 0 || p->pos - 1 >= p->tokens->size)
        return NULL;
    return &p->tokens->data[p->pos - 1];
} */

// вернуть текущий токен и сдвинуть pos.
static const Token *parser_advance(Parser *p)
{
    const Token *t = parser_peek(p);
    if (t)
        p->pos++;
    return t;
}

/*static bool parser_match(Parser *p, TokenType type)
{
    const Token *t = parser_peek(p);
    if (t && t->type == type) {
        p->pos++;
        return true;
    }
    return false;
}*/

// ошибки
static void parser_set_error(Parser *p, SrcPos pos, const char *fmt, ...)
{
    if (!p->err)
        return;
    if (p->err->has_error)
        return;

    p->err->has_error = 1;
    p->err->pos = pos;

    va_list ap;
    va_start(ap, fmt);
    vsnprintf(p->err->message, LEX_MSG_MAX, fmt, ap);
    va_end(ap);
}

// ----------------------------- AST утилиты -----------------------------

// Создать новый ASTNode, нулевой, с выставленным kind и pos.
static ASTNode *ast_new(ASTKind kind, SrcPos pos)
{
    ASTNode *node = px_calloc(1, sizeof(ASTNode));
    node->kind = kind;
    node->pos = pos;
    node->redirs = NULL;
    node->redir_count = 0;
    return node;
}

// ---------------------------- Парсер редиректов ----------------------------

// операторы редиректа 
static bool token_is_redir_op(TokenType t)
{
    switch (t)
    {
    case T_LT:
    case T_GT:
    case T_GTGT:
    case T_ERR_GT:
    case T_ERR_GTGT:
        return true;
    default:
        return false;
    }
}

// переводит тип токена лексера в смысловой вид редиректа AST
static RedirKind redir_kind_from_token(TokenType t)
{
    switch (t)
    {
    case T_LT:
        return REDIR_INPUT;
    case T_GT:
        return REDIR_OUTPUT_TRUNC;
    case T_GTGT:
        return REDIR_OUTPUT_APPEND;
    case T_ERR_GT:
        return REDIR_ERR_TRUNC;
    case T_ERR_GTGT:
        return REDIR_ERR_APPEND;
    default:
        return REDIR_OUTPUT_TRUNC;
    }
}

// Если на текущей позиции стоит редирект, распарсить его и добавить в cmd->redirs
static bool parse_one_redir(Parser *p, ASTNode *cmd)
{
    const Token *op_tok = parser_peek(p);
    if (!op_tok || !token_is_redir_op(op_tok->type))
        return false; // если не редирект

    // сохраняем тип оператора и “съедаем” его.
    TokenType op_type = op_tok->type;
    parser_advance(p);

    // строго требуем имя файла.
    const Token *filename_tok = parser_peek(p);
    if (!filename_tok || filename_tok->type != T_WORD)
    {
        parser_set_error(p, op_tok->pos, "ожидалось имя файла после оператора перенаправления");
        return false;
    }
    parser_advance(p);

    cmd->redirs = px_realloc(cmd->redirs, (cmd->redir_count + 1) * sizeof(Redir));
    Redir *r = &cmd->redirs[cmd->redir_count++]; // берём указатель на новый элемент и увеличиваем redir_count

    // сохраняем
    r->kind = redir_kind_from_token(op_type);                                  // вид редиректа
    r->op_pos = op_tok->pos;                                                   // пщзицию оператора
    r->filename_pos = filename_tok->pos;                                       // позицию файла
    r->filename = px_strdup(filename_tok->lexeme ? filename_tok->lexeme : ""); // копию строки filename

    return true;
}

// ---------------------------- Парсер команд ----------------------------

static ASTNode *parse_list(Parser *p);
static ASTNode *parse_and_or(Parser *p);
static ASTNode *parse_pipeline(Parser *p);
static ASTNode *parse_command(Parser *p);
static ASTNode *parse_simple_command(Parser *p);
static ASTNode *parse_subshell(Parser *p);

// Парсит последовательности, разделённые ; или &
static ASTNode *parse_list(Parser *p)
{
    ASTNode *node = parse_and_or(p);
    if (!node)
        return NULL;

    for (;;)
    {
        const Token *tok = parser_peek(p);
        if (!tok)
            break;

        if (tok->type != T_SEMI && tok->type != T_BG)
            break;

        bool background = (tok->type == T_BG);
        parser_advance(p);

        // Хвостовой ';' или '&' перед EOL или ')':
        // ';' просто заканчивает список,
        // '&' означает "запусти node в фоне"
        const Token *next = parser_peek(p);
        if (!next || next->type == T_EOL || next->type == T_RPAREN)
        {
            if (background)
            {
                ASTNode *list_node = ast_new(AST_LIST, tok->pos);
                list_node->u.list.left = node;
                list_node->u.list.right = NULL;
                list_node->u.list.background = true;
                node = list_node;
            }
            break;
        }

        // С обычным rhs:
        ASTNode *rhs = parse_and_or(p);
        if (!rhs)
        {
            ast_free(node);
            return NULL;
        }

        ASTNode *list_node = ast_new(AST_LIST, tok->pos);
        list_node->u.list.left = node;
        list_node->u.list.right = rhs;
        list_node->u.list.background = background;
        node = list_node;
    }

    return node;
}

// pipeline ( (&& или ||) pipeline )*
static ASTNode *parse_and_or(Parser *p)
{
    ASTNode *node = parse_pipeline(p);
    if (!node)
        return NULL;

    for (;;)
    {
        const Token *tok = parser_peek(p);
        if (!tok)
            break;

        if (tok->type != T_AND_IF && tok->type != T_OR_IF)
            break;

        bool is_and = (tok->type == T_AND_IF);
        parser_advance(p);

        ASTNode *rhs = parse_pipeline(p);
        if (!rhs)
        {
            ast_free(node);
            return NULL;
        }

        ASTNode *op_node = ast_new(AST_AND_OR, tok->pos);
        op_node->u.and_or.left = node;
        op_node->u.and_or.right = rhs;
        op_node->u.and_or.is_and = is_and;
        node = op_node;
    }

    return node;
}

// pipeline := command ( ('|' | '|&') command )*
static ASTNode *parse_pipeline(Parser *p)
{
    ASTNode *node = parse_command(p);
    if (!node)
        return NULL;

    for (;;)
    {
        const Token *tok = parser_peek(p);
        if (!tok)
            break;

        if (tok->type != T_PIPE && tok->type != T_PIPE_ERR)
            break;

        bool pipe_err = (tok->type == T_PIPE_ERR);
        parser_advance(p);

        ASTNode *rhs = parse_command(p);
        if (!rhs)
        {
            ast_free(node);
            return NULL;
        }

        ASTNode *pipe_node = ast_new(AST_PIPELINE, tok->pos);
        pipe_node->u.pipeline.left = node;
        pipe_node->u.pipeline.right = rhs;
        pipe_node->u.pipeline.pipe_err = pipe_err;
        node = pipe_node;
    }

    return node;
}

// command := simple_command | subshell ( с возможными редиректами после )
static ASTNode *parse_command(Parser *p)
{
    const Token *tok = parser_peek(p);
    if (!tok)
    {
        parser_set_error(p, (SrcPos){0, 0, 0}, "ожидалась команда");
        return NULL;
    }

    ASTNode *node = NULL;

    if (tok->type == T_LPAREN)
    {
        node = parse_subshell(p);
        if (!node)
            return NULL;

        // после подкоманды допустимы редиректы: (cmd) > out
        while (true)
        {
            const Token *t = parser_peek(p);
            if (!t || !token_is_redir_op(t->type))
                break;
            if (!parse_one_redir(p, node))
            {
                ast_free(node);
                return NULL;
            }
        }
    }
    else
    {
        node = parse_simple_command(p);
        if (!node)
            return NULL;
    }

    return node;
}

// subshell := '(' list ')'
static ASTNode *parse_subshell(Parser *p)
{
    const Token *lpar = parser_peek(p);
    if (!lpar || lpar->type != T_LPAREN)
    {
        parser_set_error(p, lpar ? lpar->pos : (SrcPos){0, 0, 0}, "ожидалась '('");
        return NULL;
    }
    parser_advance(p);

    ASTNode *body = parse_list(p);
    if (!body)
        return NULL;

    const Token *rpar = parser_peek(p);
    if (!rpar || rpar->type != T_RPAREN)
    {
        parser_set_error(p, rpar ? rpar->pos : lpar->pos, "ожидалась ')'");
        ast_free(body);
        return NULL;
    }
    parser_advance(p);

    ASTNode *node = ast_new(AST_SUBSHELL, lpar->pos);
    node->u.subshell.body = body;
    return node;
}

// simple_command := ( WORD | redir )+
// redir := ('<' | '>' | '>>' | '&>' | '&>>') WORD
static ASTNode *parse_simple_command(Parser *p)
{
    const Token *first_tok = parser_peek(p);
    if (!first_tok)
    {
        parser_set_error(p, (SrcPos){0, 0, 0}, "ожидалась команда");
        return NULL;
    }

    ASTNode *node = ast_new(AST_SIMPLE, first_tok->pos);

    size_t argv_cap = 4;
    size_t argc = 0;
    char **argv = px_malloc(argv_cap * sizeof(char *));

    bool seen_word = false;

    for (;;)
    {
        const Token *tok = parser_peek(p);
        if (!tok)
            break;

        // WORD:
        if (tok->type == T_WORD)
        {
            parser_advance(p);
            if (argc >= argv_cap)
            {
                argv_cap *= 2;
                argv = px_realloc(argv, argv_cap * sizeof(char *));
            }
            argv[argc++] = px_strdup(tok->lexeme ? tok->lexeme : "");
            seen_word = true;
            continue;
        }

        // redir
        if (token_is_redir_op(tok->type))
        {
            if (!parse_one_redir(p, node))
            {
                // parse_one_redir уже положил ошибку
                for (size_t i = 0; i < argc; ++i)
                    free(argv[i]);
                free(argv);
                ast_free(node);
                return NULL;
            }
            continue;
        }

        break;
    }

    // ошибка если команды нет
    if (!seen_word)
    {
        parser_set_error(p, node->pos, "ожидалось имя команды");
        for (size_t i = 0; i < argc; ++i)
            free(argv[i]);
        free(argv);
        ast_free(node);
        return NULL;
    }

    // финализация argv
    node->u.simple.argv = px_realloc(argv, (argc + 1) * sizeof(char *));
    node->u.simple.argc = argc;
    node->u.simple.argv[argc] = NULL;

    return node;
}

// ------------------------- Входная точка парсера -------------------------

ASTNode *parse_line_tokens(const TokenVec *tokens, LexError *err)
{
    if (err)
        memset(err, 0, sizeof *err);

    Parser p = {
        .tokens = tokens,
        .pos = 0,
        .err = err,
    };

    ASTNode *root = NULL;

    // Пустая строка → NULL без ошибки
    const Token *first = parser_peek(&p);
    if (!first || first->type == T_EOL)
        return NULL;

    root = parse_list(&p);
    if (!root)
        return NULL;

    const Token *end = parser_peek(&p);
    if (end && end->type != T_EOL)
    {
        parser_set_error(&p, end->pos, "неожиданный токен \"%s\" после команды",
                         token_type_name(end->type));
        ast_free(root);
        return NULL;
    }

    return root;
}
