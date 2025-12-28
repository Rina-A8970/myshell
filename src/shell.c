// шелл
#include "shell.h"
#include "input.h"
#include "lexer.h"
#include "parser.h"
#include "exec.h"
#include "jobctl.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "prompt.h"

#define SHELL_EXIT_MAGIC 0x7f000000

/*static char *make_prompt(void)
{
    char host[256] = "host";
    (void)gethostname(host, sizeof(host));

    const char *user = getenv("USER");
    if (!user)
    {
        struct passwd *pw = getpwuid(getuid());
        user = (pw && pw->pw_name) ? pw->pw_name : "user";
    }

    char cwd[4096];
    if (!getcwd(cwd, sizeof(cwd)))
        strcpy(cwd, "?");

    // Барби-розовый (hot pink-ish) + reset
    const char *PINK = "\x1b[38;2;255;105;180m";
    const char *RESET = "\x1b[0m";
    const char *fmt = "%s%s@%s:%s$ %s";
    int n = snprintf(NULL, 0, fmt, PINK, user, host, cwd, RESET);
    if (n < 0)
        return NULL;

    char *p = malloc((size_t)n + 1);
    if (!p)
        return NULL;

    snprintf(p, (size_t)n + 1, fmt, PINK, user, host, cwd, RESET);
    return p;
}*/

int shell_run(void)
{
    jobctl_init();

    for (;;)
    {
        char prompt[1024];
        prompt_build(prompt, sizeof(prompt));
        char *line = input_readline(prompt);

        // fprintf(stderr, "DBG INPUT: [%s]\n", line);

        if (!line)
            break; // EOF

        // пустая строка
        if (line[0] == '\0')
        {
            free(line);
            continue;
        }

        // лексер
        TokenVec tv;
        tokenvec_init(&tv);
        LexError err;
        memset(&err, 0, sizeof(err));

        if (lex_line(line, &tv, &err) != 0)
        {
            fprintf(stderr, "lex error: %s\n", err.message);
            tokenvec_free(&tv);
            free(line);
            continue;
        }

        if (tv.size == 1 && tv.data[0].type == T_EOL)
        {
            tokenvec_free(&tv);
            free(line);
            continue;
        }

        // парсер
        ASTNode *root = parse_line_tokens(&tv, &err);
        if (!root)
        {
            fprintf(stderr, "parse error: %s\n", err.message);
            tokenvec_free(&tv);
            free(line);
            continue;
        }

        int rc = execute_ast_with_cmdline(root, line);

        // зачистка на каждой итерации
        ast_free(root);
        tokenvec_free(&tv);
        free(line);

        // мягкий выход (после cleanup текущей команды)
        if ((rc & 0x7f000000) != SHELL_EXIT_MAGIC)
            g_last_status = rc & 0xff;
        if ((rc & 0x7f000000) == SHELL_EXIT_MAGIC)
        {
            int code = rc & 0xff;

            jobctl_shutdown();
            input_shutdown();

            return code;
        }
    }

    jobctl_shutdown();
    input_shutdown();
    return 0;
}
