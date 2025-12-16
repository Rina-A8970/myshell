#define _POSIX_C_SOURCE 200809L
/*
 * builtins_util.c
 *
 * Shared helpers: colors + HOME + "~" expansion.
 */

#include "builtins_util.h"

#include <pwd.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>

const char *out_light_pink(void) {
    return isatty(STDOUT_FILENO) ? "\x1b[38;2;255;182;193m" : "";
}

const char *out_reset(void) {
    return isatty(STDOUT_FILENO) ? "\x1b[0m" : "";
}

const char *builtin_home_dir(void) {
    const char *h = getenv("HOME");
    if (h && h[0]) return h;

    /* Fallback for cases when HOME isn't set (non-login shells, tests, etc.) */
    struct passwd *pw = getpwuid(getuid());
    if (pw && pw->pw_dir && pw->pw_dir[0]) return pw->pw_dir;

    return NULL;
}

char *builtin_expand_tilde(const char *arg) {
    if (!arg) return NULL;

    const char *home = builtin_home_dir();
    if (!home) return strdup(arg);

    if (strcmp(arg, "~") == 0) return strdup(home);

    if (arg[0] == '~' && arg[1] == '/') {
        size_t hl = strlen(home);
        size_t rl = strlen(arg + 1); /* includes leading '/' */
        char *out = (char *)malloc(hl + rl + 1);
        if (!out) return NULL;
        memcpy(out, home, hl);
        memcpy(out + hl, arg + 1, rl);
        out[hl + rl] = '\0';
        return out;
    }

    return strdup(arg);
}

const char *ls_color_mode(mode_t m) {
    if (!isatty(STDOUT_FILENO)) return "";
    if (S_ISDIR(m))  return "\x1b[38;2;135;206;250m"; // light sky blue
    if (S_ISLNK(m))  return "\x1b[38;2;175;238;238m"; // pale turquoise
    if (S_ISFIFO(m)) return "\x1b[38;2;255;215;0m";   // gold
    if (S_ISSOCK(m)) return "\x1b[38;2;221;160;221m"; // plum
    if (S_ISREG(m) && (m & (S_IXUSR|S_IXGRP|S_IXOTH)))
        return "\x1b[38;2;144;238;144m";              // light green
    return "";
}
