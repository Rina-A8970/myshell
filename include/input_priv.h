#pragma once
#include <stddef.h>

/* -------- term (raw mode + drawing) -------- */
void term_enable_raw(void);
void term_disable_raw(void);
void term_shutdown(void);

void term_write_all(int fd, const char *s, size_t n); //записать ровно n байт в fd.
void term_write_str(int fd, const char *s); // до \0.

// redraw текущую строку (promt + buf) и курсор в положение `cur`
void term_redraw(const char *prompt, const char *buf, size_t len, size_t cur);

// считывает один байт из stdin (обрабатывает EINTR)
int term_read_byte(unsigned char *out);

/* -------- history -------- */
void history_load_if_needed(void);
void history_shutdown(void);
void history_add(const char *line);

// навигация, возвращает NULL, если запись отсутствует 
const char *history_prev(void);
const char *history_next(void);
void history_nav_reset(void);

void history_print(void);
