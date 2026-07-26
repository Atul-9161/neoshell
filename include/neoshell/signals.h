/*
 * signals.h — signal disposition management.
 *
 * NeoShell needs two different signal setups depending on who's
 * running: the interactive shell itself must survive Ctrl+C (abort
 * the current line, redisplay the prompt) and ignore Ctrl+\, while a
 * child process running an external command must get the vanilla
 * default disposition for both, so `cat` blocked on read() actually
 * dies on Ctrl+C like it would under any other shell.
 */

#ifndef NEOSHELL_SIGNALS_H
#define NEOSHELL_SIGNALS_H

/* Call once at startup, before entering the REPL loop. */
void signals_install_interactive(void);

/*
 * Call in a forked child, before execve() or before running a
 * builtin inside that child (e.g. inside a subshell/pipeline branch),
 * to restore default signal behavior so the child - and whatever it
 * execs - responds to Ctrl+C / Ctrl+\ the normal way.
 */
void signals_reset_default(void);

#endif /* NEOSHELL_SIGNALS_H */
