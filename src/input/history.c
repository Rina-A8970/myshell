// история команд для shel
#define _POSIX_C_SOURCE 200809L
#include "input_priv.h"

#include <errno.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define HIST_MAX 64 // максимальное количество записей истории в памяти

static char *g_hist_path = NULL; // путь к файлу истории
static int g_hist_loaded = 0;    // “мы уже пытались загрузить историю”
static int g_hist_loading = 0;   // “мы прямо сейчас загружаем из файла”

static char *g_hist[HIST_MAX];  // массив указателей на строки команд
static size_t g_hist_len = 0;   // сколько реально занято
static ssize_t g_hist_pos = -1; // позиция при навигации стрелками

// Найти домашнюю директорию
static const char *get_home_dir(void)
{
    const char *h = getenv("HOME");
    if (h && h[0])
        return h; // если HOME есть и непустой, возвращаем

    // иначе ищем запись текущего пользователя и берем pw_dir
    struct passwd *pw = getpwuid(getuid());
    if (pw && pw->pw_dir && pw->pw_dir[0])
        return pw->pw_dir;

    return NULL;
}

// Собрать строку пути HOME + "/.my_shell_history"
static char *make_history_path(void)
{
    const char *home = get_home_dir(); // получить home
    if (!home)
        return NULL;

    const char *fname = "/.my_shell_history";
    size_t hl = strlen(home);
    size_t fl = strlen(fname);

    // выделили буфер.
    char *p = malloc(hl + fl + 1);
    if (!p)
        return NULL;

    // склеили в одну строку и вернули.
    memcpy(p, home, hl);
    memcpy(p + hl, fname, fl);
    p[hl + fl] = '\0';
    return p;
}

// Убрать \n и \r в конце строки, потому что getline оставляет \n
static void trim_newline(char *s)
{
    if (!s)
        return;
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == '\n' || s[n - 1] == '\r'))
    {
        s[--n] = '\0';
    }
}

// Ленивая загрузка истории из файла
void history_load_if_needed(void){
    if (g_hist_loaded)
        return;

    g_hist_path = make_history_path();
    g_hist_loaded = 1;

    if (!g_hist_path)
        return;

    FILE *f = fopen(g_hist_path, "r");
    if (!f)
        return; // если файла нет или нет прав, просто выходим

    g_hist_loading = 1;

    char *line = NULL;
    size_t cap = 0; // размер буфера
    while (getline(&line, &cap, f) != -1)
    {
        trim_newline(line);
        if (line[0] == '\0')
            continue;
        history_add(line); // добавляем в память (но не пишем в файл из-за g_hist_loading)
    }

    free(line);
    fclose(f);

    g_hist_loading = 0;
}

// Добавить команду в историю
void history_add(const char *line){
    if (!line || !*line)
        return;

    // если новая строка совпадает с последней, не дублируем
    if (g_hist_len > 0 && strcmp(g_hist[g_hist_len - 1], line) == 0)
        return;

    // переполнение
    if (g_hist_len == HIST_MAX)
    {
        free(g_hist[0]);                                                     // освобождаем самую старую строку
        memmove(&g_hist[0], &g_hist[1], sizeof(g_hist[0]) * (HIST_MAX - 1)); // сдвигаем указатели на 1 влев
        g_hist_len--;
    }

    g_hist[g_hist_len++] = strdup(line); // копируем строку и кладём в конец

    // если мы не в режиме загрузки и путь известен
    if (!g_hist_loading && g_hist_path)
    {
        FILE *f = fopen(g_hist_path, "a");
        if (f)
        {
            fprintf(f, "%s\n", line);
            fclose(f);
        }
    }
}

// Перейти “назад” по истории (стрелка вверх)
const char *history_prev(void)
{
    if (g_hist_len == 0)
        return NULL;
    if (g_hist_pos == -1)
        g_hist_pos = (ssize_t)g_hist_len - 1;
    else if (g_hist_pos > 0)
        g_hist_pos--;
    return g_hist[g_hist_pos];
}

// Перейти “вперёд” по истории (стрелка вниз):
const char *history_next(void)
{
    if (g_hist_len == 0)
        return NULL;
    if (g_hist_pos == -1)
        return NULL;
    if (g_hist_pos < (ssize_t)g_hist_len - 1)
    {
        g_hist_pos++;
        return g_hist[g_hist_pos];
    }
    g_hist_pos = -1;
    return NULL;
}

// Сбросить режим навигации по истории
void history_nav_reset(void)
{
    g_hist_pos = -1;
}

// history: печатает список команд с номерами
void history_print(void)
{
    for (size_t i = 0; i < g_hist_len; ++i)
    {
        printf("%zu  %s\n", i + 1, g_hist[i]);
    }
    fflush(stdout);
}

// Освободить память истории и сбросить состояния
void history_shutdown(void)
{
    for (size_t i = 0; i < g_hist_len; ++i)
        free(g_hist[i]);
    g_hist_len = 0;
    g_hist_pos = -1;

    free(g_hist_path);
    g_hist_path = NULL;
    g_hist_loaded = 0;
    g_hist_loading = 0;
}
