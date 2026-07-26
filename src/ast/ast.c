#define _POSIX_C_SOURCE 200809L

#include "neoshell/ast.h"

#include <stdlib.h>
#include <string.h>

#define COMMAND_ARGV_INITIAL_CAPACITY 8

/*
 * Internal detail: command.argv is grown with realloc-doubling, same
 * pattern as token_list_t (see src/lexer/token.c). We track capacity
 * out-of-band in a small header trick would be overkill here since the
 * only place that resizes is ast_command_add_arg — capacity is derived
 * from argc rounded up to the next power-of-two-ish step, recomputed
 * cheaply each call. Simpler and just as correct as storing it.
 */
static size_t next_capacity(int current_argc)
{
    size_t cap = COMMAND_ARGV_INITIAL_CAPACITY;
    while ((int)cap <= current_argc) {
        cap *= 2;
    }
    return cap;
}

ast_node_t *ast_new_command(void)
{
    ast_node_t *node = malloc(sizeof(ast_node_t));
    if (node == NULL) {
        return NULL;
    }
    node->type = AST_COMMAND;
    /* argv is allocated lazily on first add_arg/add_redirection so an
     * empty-but-valid command (rare, but `> file` alone is legal) still
     * has a clean NULL-terminated argv of length 0. */
    node->as.command.argv = malloc(sizeof(char *) * COMMAND_ARGV_INITIAL_CAPACITY);
    if (node->as.command.argv == NULL) {
        free(node);
        return NULL;
    }
    node->as.command.argv[0] = NULL;

    node->as.command.quotes = malloc(sizeof(quote_context_t) * COMMAND_ARGV_INITIAL_CAPACITY);
    if (node->as.command.quotes == NULL) {
        free(node->as.command.argv);
        free(node);
        return NULL;
    }

    node->as.command.argc = 0;
    node->as.command.redirs = NULL;
    return node;
}

ast_node_t *ast_new_binary(ast_type_t type, ast_node_t *left, ast_node_t *right)
{
    ast_node_t *node = malloc(sizeof(ast_node_t));
    if (node == NULL) {
        return NULL;
    }
    node->type = type;
    node->as.binary.left = left;
    node->as.binary.right = right;
    return node;
}

ast_node_t *ast_new_unary(ast_type_t type, ast_node_t *child)
{
    ast_node_t *node = malloc(sizeof(ast_node_t));
    if (node == NULL) {
        return NULL;
    }
    node->type = type;
    node->as.unary.child = child;
    return node;
}

int ast_command_add_arg(ast_node_t *cmd, const char *text, quote_context_t quoting)
{
    int argc = cmd->as.command.argc;
    size_t cap = next_capacity(argc);

    /* Reallocate every call to next_capacity(argc); realloc() is a
     * no-op cost-wise when the requested size already matches the
     * block's size, and recomputing from argc means we don't need a
     * separate stored "capacity" field to keep in sync — argc is
     * always small per command, so this is negligible overhead. */
    char **new_argv = realloc(cmd->as.command.argv, sizeof(char *) * (cap + 1));
    if (new_argv == NULL) {
        return -1;
    }
    cmd->as.command.argv = new_argv;

    quote_context_t *new_quotes = realloc(cmd->as.command.quotes,
                                           sizeof(quote_context_t) * cap);
    if (new_quotes == NULL) {
        return -1;
    }
    cmd->as.command.quotes = new_quotes;

    char *copy = strdup(text);
    if (copy == NULL) {
        return -1;
    }

    cmd->as.command.argv[argc] = copy;
    cmd->as.command.argv[argc + 1] = NULL;
    cmd->as.command.quotes[argc] = quoting;
    cmd->as.command.argc = argc + 1;
    return 0;
}

int ast_command_add_redirection(ast_node_t *cmd, redir_type_t type, const char *target)
{
    redirection_t *r = malloc(sizeof(redirection_t));
    if (r == NULL) {
        return -1;
    }
    r->target = strdup(target);
    if (r->target == NULL) {
        free(r);
        return -1;
    }
    r->type = type;

    /* Append to the tail so redirections execute in the order the user
     * wrote them — matters when a command redirects the same fd twice,
     * e.g. `cmd > a.txt > b.txt` (POSIX: last one wins, which only
     * happens naturally if we apply them in original order). */
    r->next = NULL;
    if (cmd->as.command.redirs == NULL) {
        cmd->as.command.redirs = r;
    } else {
        redirection_t *tail = cmd->as.command.redirs;
        while (tail->next != NULL) {
            tail = tail->next;
        }
        tail->next = r;
    }
    return 0;
}

static void ast_destroy_command(ast_node_t *node)
{
    for (int i = 0; i < node->as.command.argc; i++) {
        free(node->as.command.argv[i]);
    }
    free(node->as.command.argv);
    free(node->as.command.quotes);

    redirection_t *r = node->as.command.redirs;
    while (r != NULL) {
        redirection_t *next = r->next;
        free(r->target);
        free(r);
        r = next;
    }
}

void ast_destroy(ast_node_t *node)
{
    if (node == NULL) {
        return;
    }

    switch (node->type) {
        case AST_COMMAND:
            ast_destroy_command(node);
            break;
        case AST_PIPE:
        case AST_AND:
        case AST_OR:
        case AST_SEQ:
            ast_destroy(node->as.binary.left);
            ast_destroy(node->as.binary.right);
            break;
        case AST_SUBSHELL:
        case AST_NEGATE:
            ast_destroy(node->as.unary.child);
            break;
    }

    free(node);
}
