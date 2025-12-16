#pragma once

#include <stddef.h>
#include <stdio.h>
#include <stdbool.h>


// Типы токенов
typedef enum TokenType
{
    T_EOF = 0, // конец файлва
    T_EOL,  // конец текущей строки (или ввода)
    T_WORD, // слово (команда/аргумент/путь)

    // Перенаправления
    T_GT,       // >
    T_GTGT,     // >>
    T_LT,       // <
    T_ERR_GT,   // &>
    T_ERR_GTGT, // &>>

    // Конвейеры
    T_PIPE,     // |
    T_PIPE_ERR, // |&

    // Списки/логические связки
    T_SEMI,   // ;
    T_AND_IF, // &&
    T_OR_IF,  // ||
    T_BG,     // & (фон)

    // Скобки
    T_LPAREN, // (
    T_RPAREN  // )
} TokenType;

const char *token_type_name(TokenType t); // имя токена

 
// Структуры данных
 
typedef struct SrcPos // aдресс начала токена
{
    size_t index; // байтовый индекс в строке
    size_t line;  // номер строки (1-based)
    size_t col;   // номер столбца (1-based)
} SrcPos;

typedef struct Token // один токен
{
    TokenType type;
    char *lexeme; // для T_WORD: выделенная строка; иначе NULL
    size_t len;   // длина лексемы
    SrcPos pos;   // позиция начала токена
} Token;

// Вектор токенов (динамический массив)
typedef struct TokenVec
{
    Token *data;
    size_t size;
    size_t cap;
} TokenVec;

// Ошибки лексера
#define LEX_MSG_MAX 160  
typedef struct LexError
{
    int has_error; // 0 если ошибок нет
    SrcPos pos;    // где произошла ошибка
    char message[LEX_MSG_MAX]; // буфер текста ошибки
} LexError;

 
// Инициализация/освобождение TokenVec
void tokenvec_init(TokenVec *tv);  // подготовить и обнулить
void tokenvec_free(TokenVec *tv); // освободить весь массив и токены внутри
void token_free(Token *t);        // Освобождение одного токена

// Лексический анализ строки (строка без \n, будет добавлен T_EOL в конце)
int lex_line(const char *input, TokenVec *out_tokens, LexError *err);

// Отладочный дамп токенов
void tokens_dump(FILE *out, const TokenVec *tv);
