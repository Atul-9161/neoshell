/*
 * terminal.h — the one module allowed to know about GNU Readline.
 *
 * Isolating Readline here means every other module (including
 * redirection.c, which needs to read heredoc body lines) depends on
 * this small interface instead of linking Readline's API surface
 * directly — if we ever swapped input libraries, this is the only
 * file that would change.
 */

#ifndef NEOSHELL_TERMINAL_H
#define NEOSHELL_TERMINAL_H

/*
 * terminal_read_line — display `prompt`, read one line of input.
 * Adds non-empty lines to Readline's history automatically.
 *
 * Returns a newly heap-allocated, NUL-terminated line (caller owns and
 * must free() it) with the trailing newline stripped, or NULL on EOF
 * (Ctrl+D).
 */
char *terminal_read_line(const char *prompt);

/*
 * terminal_build_prompt — builds the "neoshell:~$ " style prompt
 * string reflecting the current working directory (HOME shown as
 * '~'). Caller owns the returned string and must free() it.
 */
char *terminal_build_prompt(void);

/*
 * terminal_read_line_plain — read one line directly from stdin with no
 * Readline involvement at all: no prompt, no history, no line editing,
 * no echo. Used for non-interactive input (piped/redirected stdin —
 * e.g. `neoshell < script.sh`), matching how real shells switch to a
 * plain reader once they detect stdin isn't a terminal. This also
 * sidesteps a real behavioral quirk: Readline's own internal handling
 * of a non-tty input stream can still write bytes to stdout as part of
 * its line-editing state machine, which would otherwise corrupt a
 * script's output.
 *
 * Returns a newly heap-allocated, NUL-terminated line (caller owns and
 * must free()) with the trailing newline stripped, or NULL on EOF.
 */
char *terminal_read_line_plain(void);

#endif /* NEOSHELL_TERMINAL_H */
