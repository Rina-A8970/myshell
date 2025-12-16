#define _POSIX_C_SOURCE 200809L
#include "input_priv.h"

#include <errno.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define HIST_MAX 64

static char *g_hist_path = NULL;
static int g_hist_loaded = 0;
static int g_hist_loading = 0;

static char *g_hist[HIST_MAX];
static size_t g_hist_len = 0;
static ssize_t g_hist_pos = -1; /* -1 = not browsing */

static const char *get_home_dir(void) {
    const char *h = getenv("HOME");
    if (h && h[0]) return h;

    struct passwd *pw = getpwuid(getuid());
    if (pw && pw->pw_dir && pw->pw_dir[0]) return pw->pw_dir;

    return NULL;
}

static char *make_history_path(void) {
    const char *home = get_home_dir();
    if (!home) return NULL;

    const char *fname = "/.my_shell_history";
    size_t hl = strlen(home);
    size_t fl = strlen(fname);

    char *p = malloc(hl + fl + 1);
    if (!p) return NULL;

    memcpy(p, home, hl);
    memcpy(p + hl, fname, fl);
    p[hl + fl] = '\0';
    return p;
}

static void trim_newline(char *s) {
    if (!s) return;
    size_t n = strlen(s);
    while (n > 0 && (s[n-1] == '\n' || s[n-1] == '\r')) {
        s[--n] = '\0';
    }
}

void history_load_if_needed(void) {
    if (g_hist_loaded) return;

    g_hist_path = make_history_path();
    g_hist_loaded = 1;

    if (!g_hist_path) return;

    FILE *f = fopen(g_hist_path, "r");
    if (!f) return;

    g_hist_loading = 1;

    char *line = NULL;
    size_t cap = 0;
    while (getline(&line, &cap, f) != -1) {
        trim_newline(line);
        if (line[0] == '\0') continue;
        history_add(line);
    }

    free(line);
    fclose(f);

    g_hist_loading = 0;
}

void history_add(const char *line) {
    if (!line || !*line) return;

    if (g_hist_len > 0 && strcmp(g_hist[g_hist_len - 1], line) == 0) return;

    if (g_hist_len == HIST_MAX) {
        free(g_hist[0]);
        memmove(&g_hist[0], &g_hist[1], sizeof(g_hist[0]) * (HIST_MAX - 1));
        g_hist_len--;
    }
    g_hist[g_hist_len++] = strdup(line);

    if (!g_hist_loading && g_hist_path) {
        FILE *f = fopen(g_hist_path, "a");
        if (f) {
            fprintf(f, "%s\n", line);
            fclose(f);
        }
    }
}

const char *history_prev(void) {
    if (g_hist_len == 0) return NULL;
    if (g_hist_pos == -1) g_hist_pos = (ssize_t)g_hist_len - 1;
    else if (g_hist_pos > 0) g_hist_pos--;
    return g_hist[g_hist_pos];
}

const char *history_next(void) {
    if (g_hist_len == 0) return NULL;
    if (g_hist_pos == -1) return NULL;
    if (g_hist_pos < (ssize_t)g_hist_len - 1) {
        g_hist_pos++;
        return g_hist[g_hist_pos];
    }
    g_hist_pos = -1;
    return NULL;
}

void history_nav_reset(void) {
    g_hist_pos = -1;
}

void history_print(void) {
    for (size_t i = 0; i < g_hist_len; ++i) {
        printf("%zu  %s\n", i + 1, g_hist[i]);
    }
    fflush(stdout);
}

void history_shutdown(void) {
    for (size_t i = 0; i < g_hist_len; ++i) free(g_hist[i]);
    g_hist_len = 0;
    g_hist_pos = -1;

    free(g_hist_path);
    g_hist_path = NULL;
    g_hist_loaded = 0;
    g_hist_loading = 0;
}
