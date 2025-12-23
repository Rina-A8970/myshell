// слой для интерактивного ввода:

#include "input_priv.h"

#include <errno.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>
#include <stdio.h>

static struct termios g_saved; // хранит старые настройки терминала, чтобы вернуть их назад
static int g_raw_on = 0;       // raw уже включён или нет

// Записать ровно n байт в fd
void term_write_all(int fd, const char *s, size_t n)
{
    while (n)
    {
        ssize_t w = write(fd, s, n);
        if (w < 0)
        {
            if (errno == EINTR)
                continue;
            return;
        }
        s += (size_t)w;
        n -= (size_t)w;
    }
}

// Удобная версия для строки (\0-terminated).
void term_write_str(int fd, const char *s)
{
    if (!s)
        return;
    term_write_all(fd, s, strlen(s));
}

// Включить raw mode
void term_enable_raw(void)
{
    if (g_raw_on)
        return; // raw нужен только для терминала
    if (!isatty(STDIN_FILENO))
        return;

    // сохраняем текущие настройки.
    if (tcgetattr(STDIN_FILENO, &g_saved) < 0)
        return;

    struct termios t = g_saved;              // работаем с копией.
    t.c_lflag &= ~(ICANON | ECHO);           // выключает канонический режим и автопечать символов
    t.c_lflag &= ~(IEXTEN);                  // отключает “расширенные” спец-возможности терминал
    t.c_iflag &= ~(IXON | ICRNL);            // выключает XON/XOFF и убирает преобразование CR в NL
    t.c_iflag &= ~(BRKINT | INPCK | ISTRIP); // выключает генерацию SIGINT на break condition, проверка чётности, не обрезать 8-й бит
    t.c_oflag &= ~(OPOST);                   // отключает post-processing вывода
    t.c_cflag |= (CS8);                      // 8 бит на символ

    t.c_cc[VMIN] = 1;  // read блокируется, пока не придёт хотя бы 1 байт.
    t.c_cc[VTIME] = 0; // без таймаута

    if (tcsetattr(STDIN_FILENO, TCSADRAIN, &t) == 0)
        g_raw_on = 1; // применяем после того, как терминал “доработает” вывод
}

// Вернуть терминал в исходный режим
void term_disable_raw(void)
{
    if (!g_raw_on)
        return;
    tcsetattr(STDIN_FILENO, TCSADRAIN, &g_saved);
    g_raw_on = 0;
}

void term_shutdown(void)
{
    term_disable_raw();
}

// прочитать один байт из stdin
int term_read_byte(unsigned char *out)
{
    for (;;)
    {
        ssize_t r = read(STDIN_FILENO, out, 1);
        if (r == 1)
            return 1;
        if (r < 0 && errno == EINTR)
            continue;
        return 0;
    }
}

/*Перерисовать строку ввода так, чтобы:
    на экране всегда было: prompt + buf
    курсор стоял в позиции cur (внутри buf)
    если новая строка короче старой, остаток старого текста стереть
*/
void term_redraw(const char *prompt, const char *buf, size_t len, size_t cur)
{
    char tmp[64]; // временный буфер под escape-команду вида ESC[12D

    term_write_str(STDERR_FILENO, "\r"); // курсор в начало строки
    if (prompt)
        term_write_str(STDERR_FILENO, prompt); // печатем промт

    if (len)
        term_write_all(STDERR_FILENO, buf, len); // печатаем текущую строку

    // печатает пробе
    term_write_str(STDERR_FILENO, " \x1b[K");

    // вернуться в cur
    size_t to_left = (len + 1) - cur;
    // сдвинуть курсор влево на N
    if (to_left)
    {
        snprintf(tmp, sizeof(tmp), "\x1b[%zuD", to_left);
        term_write_str(STDERR_FILENO, tmp);
    }
}
