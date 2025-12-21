#pragma once
#include <stddef.h>

/* Собрать строку prompt в buf (с цветом только в интерактиве). */
void prompt_build(char *buf, size_t cap);
