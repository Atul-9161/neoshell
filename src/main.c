/*
 * main.c — NeoShell's REPL loop.
 *
 * Deliberately thin: this file's only job is to wire the pipeline
 * together (read -> lex -> parse -> execute) and manage the couple of
 * pieces of state that must outlive any single command ($?, and the
 * interactive-signal setup). All the actual logic lives in the
 * modules it calls.
 */

#define _POSIX_C_SOURCE 200809L

#include "neoshell/ast.h"
#include "neoshell/environment.h"
#include "neoshell/executor.h"
#include "neoshell/lexer.h"
#include "neoshell/parser.h"
#include "neoshell/signals.h"
#include "neoshell/terminal.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int main(void)
{
    signals_install_interactive();
    environment_init();

    /* Real shells don't print a prompt (or the "exit" banner on EOF)
     * when stdin isn't a terminal — e.g. `neoshell < script.sh` or, as
     * in tests/integration/run_tests.sh, `echo "cmds" | ./neoshell`.
     * Detecting this once at startup keeps piped/scripted input clean
     * for both real users and our own test harness. */
    int interactive = isatty(STDIN_FILENO);

    int last_status = 0;

    while (1) {
        char *line;
        if (interactive) {
            char *prompt = terminal_build_prompt();
            line = terminal_read_line(prompt);
            free(prompt);
        } else {
            line = terminal_read_line_plain();
        }

        if (line == NULL) {
            if (interactive) {
                printf("exit\n");
            }
            break;
        }

        /* Skip pure-whitespace lines without even engaging the lexer —
         * they're not an error, just nothing to do. */
        int only_whitespace = 1;
        for (const char *p = line; *p != '\0'; p++) {
            if (!isspace((unsigned char)*p)) { only_whitespace = 0; break; }
        }
        if (only_whitespace) {
            free(line);
            continue;
        }

        lexer_error_t lex_err;
        token_list_t *tokens = lexer_tokenize(line, &lex_err);
        free(line);

        if (tokens == NULL) {
            fprintf(stderr, "neoshell: syntax error: %s\n", lexer_error_message(lex_err));
            last_status = 2;
            environment_set_last_status(last_status);
            continue;
        }

        parser_error_t parse_err;
        size_t error_col;
        ast_node_t *ast = parser_parse(tokens, &parse_err, &error_col);
        token_list_destroy(tokens);

        if (ast == NULL) {
            if (parse_err != PARSE_OK) {
                fprintf(stderr, "neoshell: syntax error near column %zu: %s\n",
                        error_col, parser_error_message(parse_err));
                last_status = 2;
                environment_set_last_status(last_status);
            }
            /* parse_err == PARSE_OK with ast == NULL means "nothing to
             * execute" (e.g. a line that was only whitespace slipped
             * through, or — not currently reachable given the
             * whitespace pre-check above, but kept as a defensive
             * case) — not an error, leave last_status untouched. */
            continue;
        }

        last_status = executor_run(ast);
        environment_set_last_status(last_status);
        ast_destroy(ast);
    }

    return last_status;
}
