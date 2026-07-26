/*
 * executor.h — walks the AST and actually runs the shell.
 *
 * This is the one module allowed to orchestrate across expander,
 * redirection, process, builtins, and pipeline concerns — everything
 * else is a specialist; executor.c is the conductor.
 */

#ifndef NEOSHELL_EXECUTOR_H
#define NEOSHELL_EXECUTOR_H

#include "neoshell/ast.h"

/*
 * executor_run — evaluate an AST rooted at `node` and return its exit
 * status (POSIX convention: 0 = success, 1-255 = failure/signal).
 * Recurses through AST_AND/OR/SEQ, forks for AST_PIPE and AST_SUBSHELL,
 * and either runs builtins in-process or forks+execve's external
 * commands for AST_COMMAND.
 */
int executor_run(ast_node_t *node);

#endif /* NEOSHELL_EXECUTOR_H */
