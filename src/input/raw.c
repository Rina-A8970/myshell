// Реализовать интерактивный ввод строки в raw-режиме терминала

#include "input_priv.h"

#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

// чтение минимальной ANSI escape-последовательности
static bool read_escape_seq(unsigned char *b1, unsigned char *b2){
    if (!term_read_byte(b1))
        return false;
    if (!term_read_byte(b2))
        return false;
    return true;
}

// Убедиться, что буфер ввода достаточно большой.
static void buf_ensure(char **buf, size_t *cap, size_t need){
    if (*cap >= need)
        return;
    size_t ncap = (*cap ? *cap : 128);
    while (ncap < need)
        ncap *= 2;
    char *nb = realloc(*buf, ncap);
    if (!nb)
        return;
    *buf = nb;
    *cap = ncap;
}

// вставить символ в позицию курсора, а не в конец
static void buf_insert(char *buf, size_t *len, size_t *cur, char c){
    memmove(buf + *cur + 1, buf + *cur, (*len) - (*cur));
    buf[*cur] = c;
    (*len)++;
    (*cur)++;
    buf[*len] = '\0';
}

// удалить символ слева от курсора
static void buf_backspace(char *buf, size_t *len, size_t *cur){
    if (*cur == 0)
        return;
    memmove(buf + (*cur) - 1, buf + (*cur), (*len) - (*cur));
    (*len)--;
    (*cur)--;
    buf[*len] = '\0';
}

// удалить символ под курсором
static void buf_delete(char *buf, size_t *len, size_t *cur){
    if (*cur >= *len)
        return;
    memmove(buf + *cur, buf + (*cur) + 1, (*len) - (*cur) - 1);
    (*len)--;
    buf[*len] = '\0';
}

// Заменить текущий буфер строкой из истории и перерисовать.
static void set_buf_to_history(const char *prompt, char *buf, size_t *len, size_t *cur, const char *h){
    if (!h)
    {
        *len = 0;
        *cur = 0;
        buf[0] = '\0';
    }
    else
    {
        size_t n = strlen(h);
        memcpy(buf, h, n);
        buf[n] = '\0';
        *len = n;
        *cur = n;
    }
    term_redraw(prompt, buf, *len, *cur);
}


/*Идея:
    *загрузить историю
    *включить raw mode
    *инициализировать буфер
    *напечатать prompt
    *бесконечный цикл:
        читать байт
        интерпретировать
        менять буфер/курсор
        перерисовывать
    *при Enter:
        отключить raw
        сохранить в историю
        вернуть строку
    при Ctrl-D на пустой строке:
        вернуть NULL
*/
// полный цикл интерактивного ввода строки
char *input_readline_raw(const char *prompt){
    // Инициализация
    history_load_if_needed();
    term_enable_raw();

    size_t cap = 128, len = 0, cur = 0;
    char *buf = malloc(cap);
    if (!buf)
        return NULL;
    buf[0] = '\0';

    history_nav_reset();

    if (prompt)
        term_write_str(STDERR_FILENO, prompt); // prompt печатается в stderr, чтобы не мешать stdout

    for (;;)
    {
        unsigned char c = 0;
        if (!term_read_byte(&c))
        {
            free(buf);
            return NULL;
        }

        // Enter
        if (c == '\n' || c == '\r')
        {
            term_write_str(STDERR_FILENO, "\r\n");
            buf[len] = '\0';
            term_disable_raw();
            history_add(buf);

            return buf;
        }

        // Ctrl-C
        if (c == 3)
        {
            term_write_str(STDERR_FILENO, "^C\r\n");
            len = cur = 0;
            buf[0] = '\0';
            history_nav_reset();

            if (prompt)
                term_write_str(STDERR_FILENO, prompt);
            continue;
        }

        // Ctrl-D
        if (c == 4)
        {
            if (len == 0)
            {
                term_write_str(STDERR_FILENO, "\r\n");
                free(buf);
                term_disable_raw();
                return NULL;
            }
            continue;
        }

        // Ctrl-A
        if (c == 1)
        {
            cur = 0;
            term_redraw(prompt, buf, len, cur);
            continue;
        }
        // Ctrl-Е
        if (c == 5)
        {
            cur = len;
            term_redraw(prompt, buf, len, cur);
            continue;
        }

        // Ctrl-U
        if (c == 21)
        {
            if (cur > 0)
            {
                memmove(&buf[0], &buf[cur], len - cur);
                len -= cur;
                cur = 0;
                buf[len] = '\0';
                term_redraw(prompt, buf, len, cur);
            }
            continue;
        }

        // Ctrl-K
        if (c == 11)
        {
            if (cur < len)
            {
                len = cur;
                buf[len] = '\0';
                term_redraw(prompt, buf, len, cur);
            }
            continue;
        }

        // Backspace / Del
        if (c == 127 || c == 8)
        {
            if (cur > 0)
            {
                buf_backspace(buf, &len, &cur);
                term_redraw(prompt, buf, len, cur);
            }
            continue;
        }

        // Escape-последовательности
        if (c == 27)
        {
            unsigned char b1 = 0, b2 = 0;
            if (!read_escape_seq(&b1, &b2))
                continue;

            if (b1 == '[')
            {
                // Стрелки
                if (b2 == 'D')
                {
                    if (cur > 0)
                        cur--;
                    term_redraw(prompt, buf, len, cur);
                    continue;
                } /* left */
                if (b2 == 'C')
                {
                    if (cur < len)
                        cur++;
                    term_redraw(prompt, buf, len, cur);
                    continue;
                } /* right */
                if (b2 == 'A')
                { // up
                    const char *h = history_prev();
                    set_buf_to_history(prompt, buf, &len, &cur, h);
                    continue;
                }
                if (b2 == 'B')
                { // down
                    const char *h = history_next();
                    set_buf_to_history(prompt, buf, &len, &cur, h);
                    continue;
                }

                // delete
                if (b2 == '3')
                {
                    unsigned char b3 = 0;
                    if (!term_read_byte(&b3))
                        continue;
                    if (b3 == '~')
                    {
                        buf_delete(buf, &len, &cur);
                        term_redraw(prompt, buf, len, cur);
                    }
                    continue;
                }

                // home/end
                if (b2 == 'H')
                {
                    cur = 0;
                    term_redraw(prompt, buf, len, cur);
                    continue;
                }
                if (b2 == 'F')
                {
                    cur = len;
                    term_redraw(prompt, buf, len, cur);
                    continue;
                }
            }
            continue;
        }

        // Печатные символы
        if (c >= 0x20 && c != 0x7f)
        {
            buf_ensure(&buf, &cap, len + 2);
            buf_insert(buf, &len, &cur, (char)c);
            term_redraw(prompt, buf, len, cur);
            continue;
        }
    }
}
