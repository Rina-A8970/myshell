#pragma once
/*
 * внутренний помощник для builtin-команд
 * не часть публичного api
 */

#include <sys/types.h>

const char *out_reset(void);
const char *out_light_pink(void);

//Возвращает HOME или NULL
const char *builtin_home_dir(void);

// выделяется через malloc(никогда NULL if arg!=NULL). 
char *builtin_expand_tilde(const char *arg);

const char *ls_color_mode(mode_t m);
