#define _POSIX_C_SOURCE 200809L

#include "neoshell/executor.h"
#include "neoshell/builtins.h"
#include "neoshell/expander.h"
#include "neoshell/process.h"
#include "neoshell/redirection.h"
#include "neoshell/signals.h"

#include <stdio.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

/* Forward declaration: AST_SUBSHELL and AST_PIPE both need to
 * recursively evaluate an arbitrary sub-tree inside a forked child. */
static int exec_node(ast_node_t *node);

static const char *describe_signal(int sig)
{
    switch (sig) {
        case SIGSEGV: return "Segmentation fault";
        case SIGBUS:  return "Bus error";
        case SIGABRT: return "Aborted";
        case SIGFPE:  return "Floating point exception";
        case SIGILL:  return "Illegal instruction";
        case SIGQUIT: return "Quit";
        default:      return NULL; /* not worth a message, e.g. SIGINT/SIGTERM */
    }
}

/*
 * status_from_wait — POSIX exit-status convention: normal exit keeps
 * its code as-is; death by signal is reported as 128 + signal number
 * (the same convention bash uses), so callers of `&&`/`||`/`$?` see a
 * value that's always in 0-255 and unambiguous.
 */
static int status_from_wait(int wstatus)
{
    if (WIFEXITED(wstatus)) {
        return WEXITSTATUS(wstatus);
    }
    if (WIFSIGNALED(wstatus)) {
        int sig = WTERMSIG(wstatus);
        const char *desc = describe_signal(sig);
        if (desc != NULL) {
            fprintf(stderr, "neoshell: %s\n", desc);
        }
        return 128 + sig;
    }
    return 1;
}

static int exec_command(ast_node_t *node)
{
    int expanded_argc;
    char **expanded = expander_expand_argv(node->as.command.argv,
                                            node->as.command.quotes,
                                            node->as.command.argc,
                                            &expanded_argc);
    if (expanded == NULL) {
        fprintf(stderr, "neoshell: out of memory during expansion\n");
        return 1;
    }

    /* A command that's ONLY redirections with no words left after
     * expansion (e.g. bare `> file`, or `$EMPTY > file` where $EMPTY
     * expands to nothing) still performs the redirection as a side
     * effect on the shell itself, with no process spawned — matching
     * POSIX behavior for a "simple command" with an empty command name. */
    if (expanded_argc == 0) {
        int status = 0;
        if (node->as.command.redirs != NULL) {
            int saved[3];
            redirection_save_std_fds(saved);
            status = (redirection_apply_all(node->as.command.redirs) == 0) ? 0 : 1;
            redirection_restore_std_fds(saved);
        }
        expander_free_argv(expanded);
        return status;
    }

    int builtin_idx = builtin_lookup(expanded[0]);
    if (builtin_idx >= 0) {
        int saved[3];
        redirection_save_std_fds(saved);
        int status;
        if (redirection_apply_all(node->as.command.redirs) != 0) {
            status = 1;
        } else {
            status = builtin_run(builtin_idx, expanded, expanded_argc);
        }
        /* CRITICAL: flush stdio's buffered output (e.g. printf/fputs
         * inside the builtin) to the CURRENTLY-redirected fd before we
         * restore the original fd underneath it. Standard C library
         * streams buffer writes and only flush lazily; if we restore
         * fd 1 first, the buffered bytes get flushed to whatever fd 1
         * points to AFTER restoration (the shell's own stdout) instead
         * of the file the user asked for — silently corrupting output.
         * This is a classic, easy-to-miss redirection bug and exactly
         * the kind of thing this test suite exists to catch. */
        fflush(NULL);
        redirection_restore_std_fds(saved);
        expander_free_argv(expanded);
        return status;
    }

    pid_t pid = fork();
    if (pid < 0) {
        perror("neoshell: fork");
        expander_free_argv(expanded);
        return 1;
    }

    if (pid == 0) {
        signals_reset_default();
        if (redirection_apply_all(node->as.command.redirs) != 0) {
            _exit(1);
        }
        process_exec_or_exit(expanded); /* never returns */
    }

    int wstatus;
    waitpid(pid, &wstatus, 0);
    expander_free_argv(expanded);
    return status_from_wait(wstatus);
}

static int exec_pipe(ast_node_t *left, ast_node_t *right)
{
    int fd[2];
    if (pipe(fd) != 0) {
        perror("neoshell: pipe");
        return 1;
    }

    pid_t p1 = fork();
    if (p1 < 0) {
        perror("neoshell: fork");
        close(fd[0]);
        close(fd[1]);
        return 1;
    }
    if (p1 == 0) {
        close(fd[0]);
        dup2(fd[1], STDOUT_FILENO);
        close(fd[1]);
        signals_reset_default();
        _exit(exec_node(left));
    }

    pid_t p2 = fork();
    if (p2 < 0) {
        perror("neoshell: fork");
        close(fd[0]);
        close(fd[1]);
        waitpid(p1, NULL, 0);
        return 1;
    }
    if (p2 == 0) {
        close(fd[1]);
        dup2(fd[0], STDIN_FILENO);
        close(fd[0]);
        signals_reset_default();
        _exit(exec_node(right));
    }

    close(fd[0]);
    close(fd[1]);

    int w1, w2;
    waitpid(p1, &w1, 0);
    waitpid(p2, &w2, 0);

    /* Pipeline exit status is the LAST command's status (standard
     * POSIX behavior without `set -o pipefail`, which NeoShell does
     * not yet implement — tracked in Future Improvements). */
    (void)w1;
    return status_from_wait(w2);
}

static int exec_subshell(ast_node_t *child)
{
    pid_t pid = fork();
    if (pid < 0) {
        perror("neoshell: fork");
        return 1;
    }
    if (pid == 0) {
        signals_reset_default();
        _exit(exec_node(child));
    }
    int wstatus;
    waitpid(pid, &wstatus, 0);
    return status_from_wait(wstatus);
}

static int exec_negate(ast_node_t *child)
{
    int status = exec_node(child);
    return (status == 0) ? 1 : 0;
}

static int exec_node(ast_node_t *node)
{
    switch (node->type) {
        case AST_COMMAND:
            return exec_command(node);
        case AST_PIPE:
            return exec_pipe(node->as.binary.left, node->as.binary.right);
        case AST_AND: {
            int status = exec_node(node->as.binary.left);
            return (status == 0) ? exec_node(node->as.binary.right) : status;
        }
        case AST_OR: {
            int status = exec_node(node->as.binary.left);
            return (status != 0) ? exec_node(node->as.binary.right) : status;
        }
        case AST_SEQ:
            exec_node(node->as.binary.left);
            return exec_node(node->as.binary.right);
        case AST_SUBSHELL:
            return exec_subshell(node->as.unary.child);
        case AST_NEGATE:
            return exec_negate(node->as.unary.child);
    }
    return 1; /* unreachable */
}

int executor_run(ast_node_t *node)
{
    return exec_node(node);
}
