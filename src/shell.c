#define _POSIX_C_SOURCE 200809L
#include "shell.h"

#include "input.h"
#include "lexer.h"
#include "parser.h"
#include "exec.h"
#include "jobctl.h"

#include <errno.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/*
 * ДОЛЖНО совпадать с тем, что возвращает builtin_exit().
 * Никаких exit() внутри builtin.
 */
#define SHELL_EXIT_MAGIC 0x7f000000



static void make_prompt(char *buf, size_t cap)
{
    if (!buf || cap == 0) return;

    // простой prompt: user:cwd$
    const char *user = "user";
    struct passwd *pw = getpwuid(getuid());
    if (pw && pw->pw_name) user = pw->pw_name;

    char cwd[256];
    if (!getcwd(cwd, sizeof(cwd))) {
        snprintf(cwd, sizeof(cwd), "?");
    }

    snprintf(buf, cap, "%s:%s$ ", user, cwd);
}

int shell_run(void)
{
    jobctl_init();

    for (;;) {
        char prompt[512];
        make_prompt(prompt, sizeof(prompt));

        char *line = input_readline(prompt);
        if (!line) break; // EOF

        // пустая строка
        if (line[0] == '\0') {
            free(line);
            continue;
        }

        TokenVec tv;
        tokenvec_init(&tv);

        LexError err;
        memset(&err, 0, sizeof(err));

        if (lex_line(line, &tv, &err) != 0) {
            fprintf(stderr, "lex error: %s\n", err.message);
            tokenvec_free(&tv);
            free(line);
            continue;
        }

         
        if (tv.size == 1 && tv.data[0].type == T_EOL) {
            tokenvec_free(&tv);
            free(line);
            continue;
        }


        ASTNode *root = parse_line_tokens(&tv, &err);
        if (!root) {
            fprintf(stderr, "parse error: %s\n", err.message);
            tokenvec_free(&tv);
            free(line);
            continue;
        }

        int rc = execute_ast_with_cmdline(root, line);

        // нормальная зачистка на каждой итерации
        ast_free(root);
        tokenvec_free(&tv);
        free(line);

        // мягкий выход (после cleanup текущей команды)
        if ((rc & 0x7f000000) == SHELL_EXIT_MAGIC) {
            int code = rc & 0xff;

            // СНАЧАЛА чистим все подсистемы:
            jobctl_shutdown();
            input_shutdown();

            return code;
        }
    }

    // EOF: нормальный выход
    jobctl_shutdown();
    input_shutdown();
    // jobctl_shutdown(); // если добавишь

    return 0;
}
