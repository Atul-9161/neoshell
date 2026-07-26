/*
 * ast.h — Abstract Syntax Tree produced by the parser, consumed by the
 * executor.
 *
 * OWNERSHIP CONTRACT:
 *   Every ast_node_t owns everything reachable from it — argv strings,
 *   redirection targets, and child nodes. ast_destroy() on the root
 *   node recursively frees the entire tree exactly once. The parser
 *   copies token text into the AST (via strdup) rather than borrowing
 *   pointers into the token stream, because the token_list_t is
 *   destroyed immediately after parsing (see main.c) while the AST
 *   lives on through execution.
 */

#ifndef NEOSHELL_AST_H
#define NEOSHELL_AST_H

#include "neoshell/token.h"
#include <stddef.h>

typedef enum {
    AST_COMMAND,   /* simple command: argv + optional redirections    */
    AST_PIPE,      /* left | right                                     */
    AST_AND,       /* left && right                                    */
    AST_OR,        /* left || right                                    */
    AST_SEQ,       /* left ; right                                     */
    AST_SUBSHELL,  /* ( child )                                        */
    AST_NEGATE     /* ! pipeline                                       */
} ast_type_t;

typedef enum {
    REDIR_IN,       /* <  */
    REDIR_OUT,      /* >  */
    REDIR_APPEND,   /* >> */
    REDIR_HEREDOC   /* << */
} redir_type_t;

typedef struct redirection {
    redir_type_t         type;
    char                 *target;   /* filename or heredoc delimiter, owned */
    struct redirection   *next;
} redirection_t;

typedef struct ast_node {
    ast_type_t type;
    union {
        struct {
            char             **argv;    /* NULL-terminated, each owned    */
            quote_context_t   *quotes;  /* parallel array, length == argc */
            int                argc;
            redirection_t     *redirs;  /* singly linked list, may be NULL */
        } command;
        struct {
            struct ast_node *left;
            struct ast_node *right;
        } binary; /* used by AST_PIPE, AST_AND, AST_OR, AST_SEQ */
        struct {
            struct ast_node *child;
        } unary; /* used by AST_SUBSHELL, AST_NEGATE */
    } as;
} ast_node_t;

/* Construction. Returns NULL on allocation failure. */
ast_node_t *ast_new_command(void);
ast_node_t *ast_new_binary(ast_type_t type, ast_node_t *left, ast_node_t *right);
ast_node_t *ast_new_unary(ast_type_t type, ast_node_t *child);

/*
 * ast_command_add_arg — append one argument word to a command node.
 * Copies `text` (does not take ownership of the caller's buffer).
 * Returns 0 on success, -1 on allocation failure (node is left in a
 * consistent, destroyable state either way).
 */
int ast_command_add_arg(ast_node_t *cmd, const char *text, quote_context_t quoting);

/*
 * ast_command_add_redirection — append one redirection to a command
 * node. Copies `target`. Returns 0 on success, -1 on allocation failure.
 */
int ast_command_add_redirection(ast_node_t *cmd, redir_type_t type, const char *target);

/* Recursively frees an entire AST. Safe to call with node == NULL. */
void ast_destroy(ast_node_t *node);

#endif /* NEOSHELL_AST_H */
