#define _POSIX_C_SOURCE 200809L

#include "neoshell/terminal.h"
#include "neoshell/environment.h"

#include <readline/history.h>
#include <readline/readline.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <limits.h>

char *terminal_read_line(const char *prompt)
{
    char *line = readline(prompt);
    if (line == NULL) {
        return NULL; /* Ctrl+D / EOF */
    }
    if (line[0] != '\0') {
        add_history(line);
    }
    return line; /* readline() already strips the trailing newline */
}

char *terminal_build_prompt(void)
{
    char cwd[PATH_MAX];
    const char *display = "?";
    char shortened[PATH_MAX];

    if (getcwd(cwd, sizeof(cwd)) != NULL) {
        const char *home = environment_get("HOME");
        if (home != NULL) {
            size_t home_len = strlen(home);
            if (strncmp(cwd, home, home_len) == 0 &&
                (cwd[home_len] == '\0' || cwd[home_len] == '/')) {
                snprintf(shortened, sizeof(shortened), "~%s", cwd + home_len);
                display = shortened;
            } else {
                display = cwd;
            }
        } else {
            display = cwd;
        }
    }

    size_t needed = strlen("neoshell:") + strlen(display) + strlen("$ ") + 1;
    char *prompt = malloc(needed);
    if (prompt == NULL) {
        return strdup("neoshell$ "); /* degrade gracefully, never return NULL */
    }
    snprintf(prompt, needed, "neoshell:%s$ ", display);
    return prompt;
}

char *terminal_read_line_plain(void)
{
    char *buf = NULL;
    size_t cap = 0;
    ssize_t n = getline(&buf, &cap, stdin);
    if (n < 0) {
        free(buf);
        return NULL; /* EOF or read error */
    }
    if (n > 0 && buf[n - 1] == '\n') {
        buf[n - 1] = '\0';
    }
    return buf;
}
