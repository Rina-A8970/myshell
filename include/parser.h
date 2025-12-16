#pragma once

#include "lexer.h"
#include <stdbool.h>
#include <stddef.h>

// Тип перенаправления
typedef enum RedirKind {
    REDIR_INPUT,          // <
    REDIR_OUTPUT_TRUNC,   // >
    REDIR_OUTPUT_APPEND,  // >>
    REDIR_ERR_TRUNC,      // &>
    REDIR_ERR_APPEND      // &>>
} RedirKind;

// Описание одного перенаправления
typedef struct Redir {
    RedirKind kind;
    char    *filename;   // копия строки (strdup)
    SrcPos   op_pos;     // позиция оператора
    SrcPos   filename_pos;
} Redir;

// Тип узла AST
typedef enum ASTKind {
    AST_SIMPLE,   // простая команда: argv + редиректы
    AST_SUBSHELL, // ( список )
    AST_PIPELINE, // left | right  или left |& right
    AST_AND_OR,   // left && right или left || right
    AST_LIST      // left ; right  или left & right
} ASTKind;

// Узел AST
typedef struct ASTNode ASTNode;

struct ASTNode {
    ASTKind kind;
    SrcPos  pos;      // примерно позиция "начала" конструкции

    // Общие для команд (SIMPLE / SUBSHELL) перенаправления
    Redir  *redirs;
    size_t  redir_count;

    union {
        struct {
            char  **argv;   // argv[argc] == NULL
            size_t argc;
        } simple;

        struct {
            ASTNode *body;  // внутри скобок
        } subshell;

        struct {
            ASTNode *left;
            ASTNode *right;
            bool     pipe_err; // true для "|&"
        } pipeline;

        struct {
            ASTNode *left;
            ASTNode *right;
            bool     is_and; // true для &&
        } and_or;

        struct {
            ASTNode *left;
            ASTNode *right;
            bool     background; // true для "&", false для ";"
        } list;
    } u;
};

// ---------------------- Публичный интерфейс парсера ----------------------

// Парсит одну строку (TokenVec, полученный из lex_line).
// Возвращает корень AST или NULL при ошибке.
// При ошибке заполняет err (та же структура, что и у лексера).
ASTNode *parse_line_tokens(const TokenVec *tokens, LexError *err);

// Освобождает всё дерево AST.
void ast_free(ASTNode *node);

// Отладочный дамп дерева в человекочитаемом виде.
void ast_dump(const ASTNode *node, FILE *out, int indent);

