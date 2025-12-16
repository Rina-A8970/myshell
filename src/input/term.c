#define _POSIX_C_SOURCE 200809L
#include "input_priv.h"

#include <errno.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>
#include <stdio.h>

static struct termios g_saved;
static int g_raw_on = 0;

void term_write_all(int fd, const char *s, size_t n) {
    while (n) {
        ssize_t w = write(fd, s, n);
        if (w < 0) {
            if (errno == EINTR) continue;
            return;
        }
        s += (size_t)w;
        n -= (size_t)w;
    }
}

void term_write_str(int fd, const char *s) {
    if (!s) return;
    term_write_all(fd, s, strlen(s));
}

void term_enable_raw(void) {
    if (g_raw_on) return;
    if (!isatty(STDIN_FILENO)) return;

    if (tcgetattr(STDIN_FILENO, &g_saved) < 0) return;

    struct termios t = g_saved;
    t.c_lflag &= ~(ICANON | ECHO);
    t.c_lflag &= ~(IEXTEN);
    t.c_iflag &= ~(IXON | ICRNL);
    t.c_iflag &= ~(BRKINT | INPCK | ISTRIP);
    t.c_oflag &= ~(OPOST);
    t.c_cflag |= (CS8);

    t.c_cc[VMIN]  = 1;
    t.c_cc[VTIME] = 0;

    if (tcsetattr(STDIN_FILENO, TCSADRAIN, &t) == 0) g_raw_on = 1;
}

void term_disable_raw(void) {
    if (!g_raw_on) return;
    tcsetattr(STDIN_FILENO, TCSADRAIN, &g_saved);
    g_raw_on = 0;
}

void term_shutdown(void) {
    term_disable_raw();
}

int term_read_byte(unsigned char *out) {
    for (;;) {
        ssize_t r = read(STDIN_FILENO, out, 1);
        if (r == 1) return 1;
        if (r < 0 && errno == EINTR) continue;
        return 0;
    }
}

void term_redraw(const char *prompt, const char *buf, size_t len, size_t cur) {
    char tmp[64];

    term_write_str(STDERR_FILENO, "\r");
    if (prompt) term_write_str(STDERR_FILENO, prompt);

    if (len) term_write_all(STDERR_FILENO, buf, len);

    /* erase tail */
    term_write_str(STDERR_FILENO, " \x1b[K");

    /* move cursor back to cur */
    size_t to_left = (len + 1) - cur;
    if (to_left) {
        snprintf(tmp, sizeof(tmp), "\x1b[%zuD", to_left);
        term_write_str(STDERR_FILENO, tmp);
    }
}
