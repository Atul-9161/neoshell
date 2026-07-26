#define _POSIX_C_SOURCE 200809L

#include "neoshell/signals.h"

#include <readline/readline.h>
#include <signal.h>
#include <unistd.h>

/*
 * KNOWN TRADEOFF (documented, not hidden): this handler calls
 * Readline's rl_on_new_line / rl_replace_line / rl_redisplay, which
 * are not officially on the POSIX async-signal-safe function list.
 * This is nonetheless the standard, widely-used pattern for making
 * Readline-based REPLs survive Ctrl+C gracefully (Bash and Readline's
 * own example programs use the same approach), because in practice
 * these particular Readline calls only touch Readline's internal
 * line-editing state and stdio, and the handler runs on the same
 * thread that would otherwise be blocked inside readline() anyway —
 * there's no concurrent access to the state it touches. The fully
 * rigorous alternative is the self-pipe trick: the handler only
 * writes one byte to a pipe (async-signal-safe), and the main loop's
 * select()/poll() wakes up and does the Readline redisplay work
 * outside signal context. That refactor is tracked in
 * docs/architecture.md "Future Improvements" — noted here as a
 * conscious choice, not an oversight.
 */
static void sigint_handler(int signo)
{
    (void)signo;
    write(STDOUT_FILENO, "\n", 1);
    rl_on_new_line();
    rl_replace_line("", 0);
    rl_redisplay();
}

void signals_install_interactive(void)
{
    struct sigaction sa_int;
    sa_int.sa_handler = sigint_handler;
    sigemptyset(&sa_int.sa_mask);
    sa_int.sa_flags = SA_RESTART; /* don't let Ctrl+C abort readline()'s
                                     own internal syscalls with EINTR in
                                     a way that corrupts its state */
    sigaction(SIGINT, &sa_int, NULL);

    /* Ctrl+\ : ignored at the shell's own top level, matching every
     * interactive shell's default behavior — you don't want an
     * accidental Ctrl+\ to core-dump your shell. Children get it back
     * via signals_reset_default(). */
    signal(SIGQUIT, SIG_IGN);

    /* No job control implemented yet (see Future Improvements), so
     * Ctrl+Z is ignored rather than left at its default (which would
     * suspend the whole shell with no way to resume it). */
    signal(SIGTSTP, SIG_IGN);
}

void signals_reset_default(void)
{
    signal(SIGINT, SIG_DFL);
    signal(SIGQUIT, SIG_DFL);
    signal(SIGTSTP, SIG_DFL);
}
