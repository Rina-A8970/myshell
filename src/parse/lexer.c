#include "lexer.h"
#include <ctype.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ----------------------------- Константы -----------------------------

#define TOKEN_VECTOR_INITIAL_CAPACITY 32
#define TOKEN_VECTOR_GROW_FACTOR 2

// ----------------------------- Внутренние утилиты -----------------------------

// Безопасная обёртка над realloc: при неудачном выделении памяти завершает программу.
static void *xrealloc(void *ptr, size_t new_size)
{
    void *reallocated = realloc(ptr, new_size);
    if (!reallocated)
    {
        fprintf(stderr, "minishell-lexer: out of memory while realloc(%zu)\n", new_size);
        abort();
    }
    return reallocated;
}

// Устанавливает сведения об ошибке лексера: флаг, позицию и форматированное сообщение.
static void lex_set_error(LexError *error, SrcPos pos, const char *fmt, ...)
{
    if (!error)
        return;

    error->has_error = 1;
    error->pos = pos;

    va_list args;
    va_start(args, fmt);
    vsnprintf(error->message, LEX_MSG_MAX, fmt, args);
    va_end(args);
}

// Расширяет буфер токенов: при нехватке места увеличивает вместимость.
static void tokenvec_reserve(TokenVec *token_vec, size_t required_capacity)
{
    if (token_vec->cap >= required_capacity)
        return;

    size_t new_capacity = token_vec->cap ? token_vec->cap * TOKEN_VECTOR_GROW_FACTOR
                                         : TOKEN_VECTOR_INITIAL_CAPACITY;

    while (new_capacity < required_capacity)
        new_capacity *= TOKEN_VECTOR_GROW_FACTOR;

    token_vec->data = (Token *)xrealloc(token_vec->data, new_capacity * sizeof(Token));
    token_vec->cap = new_capacity;
}

// Добавляет новый токен в конец вектора.
static void token_push(TokenVec *token_vec, Token token)
{
    tokenvec_reserve(token_vec, token_vec->size + 1);
    token_vec->data[token_vec->size++] = token;
}

// ----------------------------- Публичный интерфейс -----------------------------

// Инициализирует пустой вектор токенов.
void tokenvec_init(TokenVec *token_vec)
{
    token_vec->data = NULL;
    token_vec->size = 0;
    token_vec->cap = 0;
}

// Если токен — WORD, освобождает его lexeme, обнуляет данные.
void token_free(Token *token)
{
    if (!token)
        return;

    if (token->type == T_WORD && token->lexeme)
    {
        free(token->lexeme);
        token->lexeme = NULL;
    }

    token->len = 0;
    token->pos.index = 0;
    token->pos.line = 0;
    token->pos.col = 0;
}

// Освобождает массив токенов и их содержимое.
void tokenvec_free(TokenVec *token_vec)
{
    if (!token_vec)
        return;

    for (size_t i = 0; i < token_vec->size; ++i)
        token_free(&token_vec->data[i]);

    free(token_vec->data);
    token_vec->data = NULL;
    token_vec->size = 0;
    token_vec->cap = 0;
}

// Имя (строковое представление) типа токена.
const char *token_type_name(TokenType type)
{
    switch (type)
    {
    case T_EOF:
        return "EOF";
    case T_EOL:
        return "EOL";
    case T_WORD:
        return "WORD";
    case T_GT:
        return ">";
    case T_GTGT:
        return ">>";
    case T_LT:
        return "<";
    case T_ERR_GT:
        return "&>";
    case T_ERR_GTGT:
        return "&>>";
    case T_PIPE:
        return "|";
    case T_PIPE_ERR:
        return "|&";
    case T_SEMI:
        return ";";
    case T_AND_IF:
        return "&&";
    case T_OR_IF:
        return "||";
    case T_BG:
        return "&";
    case T_LPAREN:
        return "(";
    case T_RPAREN:
        return ")";
    default:
        return "?";
    }
}

// Выводит строку с заменой специальных символов.
static void fputs_escaped(FILE *out, const char *str)
{
    if (!str)
    {
        fputs("(null)", out);
        return;
    }

    for (; *str; ++str)
    {
        unsigned char ch = (unsigned char)*str;
        switch (ch)
        {
        case '\n':
            fputs("\\n", out);
            break;
        case '\t':
            fputs("\\t", out);
            break;
        case '\r':
            fputs("\\r", out);
            break;
        case '\"':
            fputs("\\\"", out);
            break;
        case '\\':
            fputs("\\\\", out);
            break;
        default:
            if (ch < 0x20)
                fprintf(out, "\\x%02X", ch);
            else
                fputc(ch, out);
        }
    }
}

// Печатает содержимое вектора токенов.
void tokens_dump(FILE *out, const TokenVec *token_vec)
{
    for (size_t i = 0; i < token_vec->size; ++i)
    {
        const Token *token = &token_vec->data[i];
        fprintf(out, "[%zu] %s", i, token_type_name(token->type));

        if (token->type == T_WORD)
        {
            fputs("(\"", out);
            fputs_escaped(out, token->lexeme ? token->lexeme : "");
            fputs("\")", out);
        }

        fprintf(out, " @%zu:%zu\n", token->pos.line, token->pos.col);
    }
}

// ----------------------------- Реализация лексера -----------------------------

// Курсор по исходной строке.
typedef struct Cursor
{
    const char *current; // текущая позиция
    const char *begin;   // начало буфера
    size_t line;
    size_t column;
} Cursor;

// Позиция курсора в тексте.
static SrcPos cursor_pos(const Cursor *cursor)
{
    SrcPos pos;
    pos.index = (size_t)(cursor->current - cursor->begin);
    pos.line = cursor->line;
    pos.col = cursor->column;
    return pos;
}

// Текущий символ без продвижения курсора.
static int cursor_peek(const Cursor *cursor)
{
    return (unsigned char)*cursor->current;
}

// Достигнут ли конец строки.
static int cursor_at_end(const Cursor *cursor)
{
    return *cursor->current == '\0';
}

// Продвинуть курсор на один символ с учётом строки/столбца.
static void cursor_advance(Cursor *cursor)
{
    if (*cursor->current == '\0')
        return;

    if (*cursor->current == '\n')
    {
        cursor->line++;
        cursor->column = 1;
    }
    else
    {
        cursor->column++;
    }
    cursor->current++;
}

// Пропуск пробельных символов.
static void skip_whitespace(Cursor *cursor)
{
    while (isspace((unsigned char)cursor_peek(cursor)))
        cursor_advance(cursor);
}

// Динамический буфер для WORD.
static void string_buffer_push(char **buffer, size_t *length, size_t *capacity, char ch)
{
    if (*length + 1 >= *capacity)
    {
        size_t new_capacity = (*capacity != 0) ? (*capacity * 2) : 16;
        *buffer = (char *)xrealloc(*buffer, new_capacity);
        *capacity = new_capacity;
    }
    (*buffer)[(*length)++] = ch;
}

// Завершает строку добавлением '\0'.
static void string_buffer_terminate(char **buffer, size_t *length, size_t *capacity)
{
    (void)capacity;
    string_buffer_push(buffer, length, capacity, '\0');
    (*length)--; // логическая длина без завершающего NUL
}

// Чтение строки в кавычках.
static int consume_quoted(Cursor *cursor,
                          char quote,
                          char **buffer,
                          size_t *length,
                          size_t *capacity,
                          LexError *error)
{
    SrcPos start_pos = cursor_pos(cursor);
    cursor_advance(cursor); // пропустить открывающую кавычку

    for (;;)
    {
        int current_char = cursor_peek(cursor);
        if (current_char == '\0' || current_char == '\n')
        {
            lex_set_error(error, start_pos, "незакрытая кавычка %c", quote);
            return -1;
        }

        cursor_advance(cursor);

        if (current_char == quote)
            break; // закрывающая кавычка

        // В двойных кавычках обрабатываем escape-последовательности.
        if (quote == '\"' && current_char == '\\')
        {
            int next_char = cursor_peek(cursor);
            if (next_char == '\0')
            {
                lex_set_error(error, cursor_pos(cursor), "незавершённая escape-последовательность");
                return -1;
            }

            if (next_char == '\n')
            {
                // Склейка строк: \ + \n просто исчезают.
                cursor_advance(cursor);
                continue;
            }

            // Специальные экранируемые в двойных кавычках символы.
            if (strchr("$`\"\\", next_char))
            {
                cursor_advance(cursor);
                string_buffer_push(buffer, length, capacity, (char)next_char);
                continue;
            }

            // Не особый случай: сохраняем сам backslash.
            string_buffer_push(buffer, length, capacity, '\\');
            continue;
        }

        // В одинарных кавычках всё буквально; в двойных — обычный символ.
        string_buffer_push(buffer, length, capacity, (char)current_char);
    }

    return 0;
}

// Создание токена-оператора и добавление его в список токенов.
static void push_operator_token(TokenVec *out_tokens, TokenType type, SrcPos pos)
{
    Token token;
    token.type = type;
    token.lexeme = NULL;
    token.len = 0;
    token.pos = pos;
    token_push(out_tokens, token);
}

// Соответствует ли текущий символ ожидаемому символу.
static bool cursor_match_char(Cursor *cursor, char expected)
{
    if (cursor_peek(cursor) == expected)
    {
        cursor_advance(cursor);
        return true;
    }
    return false;
}

// Начинается ли токен с символа оператора.
static bool is_operator_start(int ch)
{
    return strchr("|&;<>()", ch) != NULL;
}

// Разбор оператора (>, >>, &, &&, |, ||, |&, &, &>, &>>, ;, (, )).
static int lex_operator(Cursor *cursor, TokenVec *out_tokens, LexError *error)
{
    SrcPos op_pos = cursor_pos(cursor);
    int ch = cursor_peek(cursor);
    cursor_advance(cursor);

    switch (ch)
    {
    case '>':
        if (cursor_match_char(cursor, '>'))
            push_operator_token(out_tokens, T_GTGT, op_pos);
        else
            push_operator_token(out_tokens, T_GT, op_pos);
        break;

    case '<':
        push_operator_token(out_tokens, T_LT, op_pos);
        break;

    case '|':
        if (cursor_match_char(cursor, '&'))
            push_operator_token(out_tokens, T_PIPE_ERR, op_pos);
        else if (cursor_match_char(cursor, '|'))
            push_operator_token(out_tokens, T_OR_IF, op_pos);
        else
            push_operator_token(out_tokens, T_PIPE, op_pos);
        break;

    case '&':
        if (cursor_match_char(cursor, '>'))
        {
            if (cursor_match_char(cursor, '>'))
                push_operator_token(out_tokens, T_ERR_GTGT, op_pos);
            else
                push_operator_token(out_tokens, T_ERR_GT, op_pos);
        }
        else if (cursor_match_char(cursor, '&'))
        {
            push_operator_token(out_tokens, T_AND_IF, op_pos);
        }
        else
        {
            push_operator_token(out_tokens, T_BG, op_pos);
        }
        break;

    case ';':
        push_operator_token(out_tokens, T_SEMI, op_pos);
        break;

    case '(':
        push_operator_token(out_tokens, T_LPAREN, op_pos);
        break;

    case ')':
        push_operator_token(out_tokens, T_RPAREN, op_pos);
        break;

    default:
        lex_set_error(error, op_pos, "неизвестный оператор");
        return -1;
    }

    skip_whitespace(cursor);
    return 0;
}

// Главная функция лексера для одной строки.
int lex_line(const char *input, TokenVec *out_tokens, LexError *error)
{
    if (error)
        memset(error, 0, sizeof *error);

    Cursor cursor = {
        .current = input,
        .begin = input,
        .line = 1,
        .column = 1,
    };

    skip_whitespace(&cursor);

    while (!cursor_at_end(&cursor))
    {
        // Комментарий: '#' вне слова/кавычек до конца строки.
        if (cursor_peek(&cursor) == '#')
        {
            const char *newline_pos = strchr(cursor.current, '\n');
            if (newline_pos)
            {
                // Доходим до '\n', не потребляя его.
                cursor.column += (size_t)(newline_pos - cursor.current);
                cursor.current = newline_pos;
            }
            else
            {
                size_t rest_len = strlen(cursor.current);
                cursor.column += rest_len;
                cursor.current += rest_len; // на '\0'
            }
            break;
        }

        // Операторы.
        if (is_operator_start(cursor_peek(&cursor)))
        {
            if (lex_operator(&cursor, out_tokens, error) < 0)
                return -1;
            continue;
        }

        // WORD: учитываем кавычки и escapes вне кавычек.
        char *word_buffer = NULL;
        size_t word_length = 0;
        size_t word_capacity = 0;
        bool has_word = false;             // фиксируем факт "есть слово", даже если лексема пустая
        SrcPos word_start_pos = cursor_pos(&cursor);

        for (;;)
        {
            int current_char = cursor_peek(&cursor);

            if (current_char == '\0' || current_char == '\n')
                break;

            if (isspace((unsigned char)current_char))
            {
                cursor_advance(&cursor);
                skip_whitespace(&cursor);
                break;
            }

            // Впереди не слово, а оператор.
            if (is_operator_start(current_char))
                break;

            if (current_char == '\"')
            {
                has_word = true;
                if (consume_quoted(&cursor, '\"', &word_buffer, &word_length, &word_capacity, error) < 0)
                {
                    free(word_buffer);
                    return -1;
                }
                continue;
            }

            if (current_char == '\'')
            {
                has_word = true;
                if (consume_quoted(&cursor, '\'', &word_buffer, &word_length, &word_capacity, error) < 0)
                {
                    free(word_buffer);
                    return -1;
                }
                continue;
            }

            // Обычный символ или backslash-escape (вне кавычек).
            cursor_advance(&cursor);
            has_word = true;

            if (current_char == '\\')
            {
                int next_char = cursor_peek(&cursor);
                if (next_char == '\0')
                {
                    string_buffer_push(&word_buffer, &word_length, &word_capacity, '\\');
                    break;
                }

                if (next_char == '\n')
                {
                    // Склейка строк \ + \n → оба исчезают.
                    cursor_advance(&cursor);
                    continue;
                }

                // Обычное экранирование одиночного символа.
                cursor_advance(&cursor);
                string_buffer_push(&word_buffer, &word_length, &word_capacity, (char)next_char);
                continue;
            }
            else
            {
                string_buffer_push(&word_buffer, &word_length, &word_capacity, (char)current_char);
            }
        }

        if (has_word)
        {
            if (word_length == 0)
            {
                // Пустые кавычки → создаём пустую строку.
                word_buffer = (char *)xrealloc(word_buffer, 1);
                word_buffer[0] = '\0';
            }
            else
            {
                string_buffer_terminate(&word_buffer, &word_length, &word_capacity);
            }

            Token word_token = {
                .type = T_WORD,
                .lexeme = word_buffer,
                .len = word_length,
                .pos = word_start_pos,
            };
            token_push(out_tokens, word_token);
        }
        else
        {
            free(word_buffer);
        }

        skip_whitespace(&cursor);
    }

    // Завершаем логическую строку маркером EOL.
    Token eol_token = {
        .type = T_EOL,
        .lexeme = NULL,
        .len = 0,
        .pos = cursor_pos(&cursor),
    };
    token_push(out_tokens, eol_token);

    return 0;
}
