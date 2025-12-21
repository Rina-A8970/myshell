
#include "builtins_util.h"

#include <pwd.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>

const char *out_light_pink(void) 
{
    return isatty(STDOUT_FILENO) ? "\x1b[38;2;255;182;193m" : "";
}

const char *out_reset(void) 
{
    return isatty(STDOUT_FILENO) ? "\x1b[0m" : "";
}

// Найти HOME
/*Идея:
    *getenv("HOME")
    *если её нет (или пустая) то взять из базы пользователей (passwd) по текущему uid
    *если и там не нашли то NULL

*/
const char *builtin_home_dir(void) 
{
    const char *h = getenv("HOME");
    if (h && h[0]) return h;

    struct passwd *pw = getpwuid(getuid());
    if (pw && pw->pw_dir && pw->pw_dir[0]) return pw->pw_dir;

    return NULL;
}

//тильда
/*Идея :
    * если "~" → "/home/user"
    * если "~/abc" → "/home/user/abc"
*/
char *builtin_expand_tilde(const char *arg) {
    if (!arg) return NULL;

    const char *home = builtin_home_dir(); // достаём HOME
    if (!home) return strdup(arg); // если HOME неизвестен то просто копируем arg

    if (strcmp(arg, "~") == 0) return strdup(home); //вернуть копию HOME.

    //с "~/".
    if (arg[0] == '~' && arg[1] == '/') {
        size_t hl = strlen(home);// длина home
        size_t rl = strlen(arg + 1); //arg + 1 — указатель на подстроку начиная со второго символа, rl включает /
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
