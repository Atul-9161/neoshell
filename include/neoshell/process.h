/*
 * process.h — the only module that calls execve() directly.
 *
 * Isolating this here means executor.c's forking/waiting logic never
 * needs to know PATH-search details, and process.c never needs to
 * know about pipes, subshells, or the AST — it just turns "argv" into
 * "a running program, or a clear reason why not."
 */

#ifndef NEOSHELL_PROCESS_H
#define NEOSHELL_PROCESS_H

/*
 * process_resolve_path — find the executable for `cmd`.
 *
 * If `cmd` contains a '/', it is used as-is (POSIX rule: a name with a
 * slash is never looked up in PATH). Otherwise searches each directory
 * in the PATH environment variable, in order, for the first entry for
 * which access(candidate, X_OK) succeeds.
 *
 * Returns a newly heap-allocated absolute/relative path the caller
 * must free(), or NULL if no executable was found anywhere.
 */
char *process_resolve_path(const char *cmd);

/*
 * process_exec_or_exit — resolve and execve() `argv[0]`, passing the
 * current environment. On success this function never returns (the
 * calling process image is replaced). On failure it prints a
 * diagnostic to stderr and terminates the CALLING PROCESS via _exit()
 * with the conventional shell exit codes:
 *   127 - command not found
 *   126 - found but not executable / exec failed for another reason
 *
 * This function must only be called from a process NeoShell intends to
 * end here — i.e. always from inside a forked child, never from the
 * shell's own top-level process — since it never returns control to
 * its caller either way.
 */
void process_exec_or_exit(char **argv);

#endif /* NEOSHELL_PROCESS_H */
