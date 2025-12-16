#pragma once
/*
 * builtins_util.h
 *
 * Small shared helpers used across builtin modules.
 * Not part of the public API.
 */

#include <sys/types.h>

const char *out_reset(void);
const char *out_light_pink(void);

/* Returns HOME or NULL if unknown. */
const char *builtin_home_dir(void);

/* Expands "~" and "~/" forms. Returns malloc'd string (never NULL if arg!=NULL unless OOM). */
char *builtin_expand_tilde(const char *arg);

/* ls coloring (tty-only). */
const char *ls_color_mode(mode_t m);
