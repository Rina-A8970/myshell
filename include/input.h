#pragma once

#include <stddef.h>

/*
 * input_readline:
 *  - если stdin isatty() -> raw line editor (стрелки, backspace, history)
 *  - иначе -> getline() (для скриптов/пайпов)
 * Возвращает malloc()'нутую строку БЕЗ '\n' или NULL на EOF.
 */
char *input_readline(const char *prompt);

/* Можно вызвать один раз при старте, но не обязательно (лениво инициализируется). */
void input_shutdown(void);
void input_history_print(void);



