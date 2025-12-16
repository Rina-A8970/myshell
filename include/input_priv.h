#pragma once
#include <stddef.h>

/* -------- term (raw mode + drawing) -------- */
void term_enable_raw(void);
void term_disable_raw(void);
void term_shutdown(void);

void term_write_all(int fd, const char *s, size_t n);
void term_write_str(int fd, const char *s);

/* redraw current line (prompt + buf) and place cursor at `cur` */
void term_redraw(const char *prompt, const char *buf, size_t len, size_t cur);

/* read one byte from stdin (handles EINTR) */
int term_read_byte(unsigned char *out);

/* -------- history -------- */
void history_load_if_needed(void);
void history_shutdown(void);

/* add line to in-memory history and append to file if enabled */
void history_add(const char *line);

/* navigation: returns NULL if no entry */
const char *history_prev(void);
const char *history_next(void);
void history_nav_reset(void);

void history_print(void);
