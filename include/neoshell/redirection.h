/*
 * redirection.h — applies a command's redirection list to the calling
 * process's standard file descriptors.
 *
 * OWNERSHIP / LIFETIME NOTE: this module never allocates anything the
 * caller must free. It only manipulates fds 0/1/2 of the calling
 * process via dup2(). The caller decides *when* this matters: for an
 * external command we call this after fork() (so the redirection only
 * affects the doomed child), and for a builtin run at top level we
 * save the original fds first, apply, run the builtin, then restore —
 * see redirection_save_std_fds / redirection_restore_std_fds.
 */

#ifndef NEOSHELL_REDIRECTION_H
#define NEOSHELL_REDIRECTION_H

#include "neoshell/ast.h"

/*
 * redirection_apply_all — apply every redirection in `redirs`, in
 * list order (so the last redirection targeting the same fd wins,
 * matching POSIX). For REDIR_HEREDOC, reads the heredoc body
 * interactively (prompting "> " for each line via the terminal module)
 * until a line exactly matches the delimiter, buffers it in a
 * temp file, and wires that file to stdin.
 *
 * Returns 0 on success. On failure, prints a diagnostic to stderr
 * (e.g. "neoshell: cannot open 'x': No such file or directory") and
 * returns -1 — the caller must not proceed to execute the command.
 */
int redirection_apply_all(const redirection_t *redirs);

/*
 * Save/restore of fds 0/1/2, used when a builtin runs in the shell's
 * own process (not a forked child) so its input/output redirection
 * doesn't leak into the interactive shell after the builtin returns.
 * saved must be an int[3] supplied by the caller.
 */
void redirection_save_std_fds(int saved[3]);
void redirection_restore_std_fds(const int saved[3]);

#endif /* NEOSHELL_REDIRECTION_H */
