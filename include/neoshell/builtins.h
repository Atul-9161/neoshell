/*
 * builtins.h — commands that must run inside the shell's own process
 * rather than a forked child (cd changing the shell's cwd, export
 * modifying the shell's environment, exit terminating the shell
 * itself — none of these can work if forked, since a child's changes
 * never propagate back to the parent).
 */

#ifndef NEOSHELL_BUILTINS_H
#define NEOSHELL_BUILTINS_H

/*
 * builtin_lookup — returns the index of `name` in the builtin table,
 * or -1 if `name` is not a builtin.
 */
int builtin_lookup(const char *name);

/*
 * builtin_run — execute the builtin at `index` (as returned by
 * builtin_lookup) with the given argv (argv[0] is the builtin's own
 * name, argc counts it). Returns the builtin's exit status.
 */
int builtin_run(int index, char **argv, int argc);

#endif /* NEOSHELL_BUILTINS_H */
