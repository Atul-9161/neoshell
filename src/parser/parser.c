/*
 * parser.c — recursive-descent implementation of the grammar in
 * parser.h.
 *
 * Each grammar production gets exactly one static function, named
 * after the production, so the code and the grammar comment in
 * parser.h read as the same document in two forms. Every parse_*
 * function follows the same error-propagation contract: on failure it
 * sets state->error (and state->error_col), frees anything it
 * partially built, and returns NULL. Callers check for NULL and
 * propagate immediately — no error is ever silently swallowed.
 */

#include "neoshell/parser.h"

#include <stddef.h>

typedef struct {
    const token_list_t *tokens;
    size_t               pos;
    parser_error_t        error;
    size_t                error_col;
} parser_state_t;

static const token_t *peek(parser_state_t *st)
{
    return &st->tokens->items[st->pos];
}

static void advance(parser_state_t *st)
{
    if (st->tokens->items[st->pos].type != TOKEN_EOF) {
        st->pos++;
    }
}

static void set_error(parser_state_t *st, parser_error_t err)
{
    st->error = err;
    st->error_col = peek(st)->col;
}

static int is_redir_token(token_type_t t)
{
    return t == TOKEN_REDIR_IN || t == TOKEN_REDIR_OUT ||
           t == TOKEN_REDIR_APPEND || t == TOKEN_HEREDOC;
}

static redir_type_t redir_type_from_token(token_type_t t)
{
    switch (t) {
        case TOKEN_REDIR_IN:     return REDIR_IN;
        case TOKEN_REDIR_OUT:    return REDIR_OUT;
        case TOKEN_REDIR_APPEND: return REDIR_APPEND;
        case TOKEN_HEREDOC:      return REDIR_HEREDOC;
        default:                 return REDIR_IN; /* unreachable */
    }
}

/* Forward declaration: simple_command can recurse into command_list
 * for the '(' command_list ')' subshell case. */
static ast_node_t *parse_command_list(parser_state_t *st);

static ast_node_t *parse_simple_command(parser_state_t *st)
{
    if (peek(st)->type == TOKEN_LPAREN) {
        advance(st);
        ast_node_t *inner = parse_command_list(st);
        if (st->error != PARSE_OK) {
            ast_destroy(inner);
            return NULL;
        }
        if (inner == NULL) {
            /* `()` — parentheses with nothing inside is not a valid
             * command in any shell; reject explicitly rather than
             * silently producing a no-op subshell. */
            set_error(st, PARSE_ERR_EMPTY_COMMAND);
            return NULL;
        }
        if (peek(st)->type != TOKEN_RPAREN) {
            set_error(st, PARSE_ERR_UNCLOSED_PAREN);
            ast_destroy(inner);
            return NULL;
        }
        advance(st); /* consume ')' */
        ast_node_t *sub = ast_new_unary(AST_SUBSHELL, inner);
        if (sub == NULL) {
            set_error(st, PARSE_ERR_OUT_OF_MEMORY);
            ast_destroy(inner);
            return NULL;
        }
        return sub;
    }

    ast_node_t *cmd = ast_new_command();
    if (cmd == NULL) {
        set_error(st, PARSE_ERR_OUT_OF_MEMORY);
        return NULL;
    }

    int saw_anything = 0;
    while (1) {
        token_type_t t = peek(st)->type;

        if (t == TOKEN_WORD) {
            if (ast_command_add_arg(cmd, peek(st)->text, peek(st)->quoting) != 0) {
                set_error(st, PARSE_ERR_OUT_OF_MEMORY);
                ast_destroy(cmd);
                return NULL;
            }
            advance(st);
            saw_anything = 1;

        } else if (is_redir_token(t)) {
            redir_type_t rt = redir_type_from_token(t);
            advance(st); /* consume the operator */
            if (peek(st)->type != TOKEN_WORD) {
                set_error(st, PARSE_ERR_EXPECTED_WORD);
                ast_destroy(cmd);
                return NULL;
            }
            if (ast_command_add_redirection(cmd, rt, peek(st)->text) != 0) {
                set_error(st, PARSE_ERR_OUT_OF_MEMORY);
                ast_destroy(cmd);
                return NULL;
            }
            advance(st); /* consume the target word */
            saw_anything = 1;

        } else {
            break;
        }
    }

    if (!saw_anything) {
        set_error(st, PARSE_ERR_EMPTY_COMMAND);
        ast_destroy(cmd);
        return NULL;
    }

    return cmd;
}

static ast_node_t *parse_pipeline(parser_state_t *st)
{
    int negate = 0;
    if (peek(st)->type == TOKEN_BANG) {
        negate = 1;
        advance(st);
    }

    ast_node_t *left = parse_simple_command(st);
    if (st->error != PARSE_OK) {
        return NULL;
    }

    while (peek(st)->type == TOKEN_PIPE) {
        advance(st);
        ast_node_t *right = parse_simple_command(st);
        if (st->error != PARSE_OK) {
            ast_destroy(left);
            return NULL;
        }
        ast_node_t *combined = ast_new_binary(AST_PIPE, left, right);
        if (combined == NULL) {
            set_error(st, PARSE_ERR_OUT_OF_MEMORY);
            ast_destroy(left);
            ast_destroy(right);
            return NULL;
        }
        left = combined;
    }

    if (negate) {
        ast_node_t *neg = ast_new_unary(AST_NEGATE, left);
        if (neg == NULL) {
            set_error(st, PARSE_ERR_OUT_OF_MEMORY);
            ast_destroy(left);
            return NULL;
        }
        left = neg;
    }

    return left;
}

static ast_node_t *parse_and_or(parser_state_t *st)
{
    ast_node_t *left = parse_pipeline(st);
    if (st->error != PARSE_OK) {
        return NULL;
    }

    while (peek(st)->type == TOKEN_AND_IF || peek(st)->type == TOKEN_OR_IF) {
        ast_type_t type = (peek(st)->type == TOKEN_AND_IF) ? AST_AND : AST_OR;
        advance(st);
        ast_node_t *right = parse_pipeline(st);
        if (st->error != PARSE_OK) {
            ast_destroy(left);
            return NULL;
        }
        ast_node_t *combined = ast_new_binary(type, left, right);
        if (combined == NULL) {
            set_error(st, PARSE_ERR_OUT_OF_MEMORY);
            ast_destroy(left);
            ast_destroy(right);
            return NULL;
        }
        left = combined;
    }

    return left;
}

static ast_node_t *parse_command_list(parser_state_t *st)
{
    /* An empty command_list (e.g. inside `()`, or a stray leading `;`)
     * is represented as NULL with no error — the caller decides
     * whether that's acceptable in context (it is NOT acceptable for
     * `()`, but IS acceptable for the top-level "blank line" case,
     * which main.c already filters out before ever calling the parser
     * — see main.c's REPL loop). */
    if (peek(st)->type == TOKEN_EOF || peek(st)->type == TOKEN_RPAREN) {
        return NULL;
    }

    ast_node_t *left = parse_and_or(st);
    if (st->error != PARSE_OK) {
        return NULL;
    }

    while (peek(st)->type == TOKEN_SEMI) {
        advance(st);
        if (peek(st)->type == TOKEN_EOF || peek(st)->type == TOKEN_RPAREN) {
            break; /* trailing semicolon: `cmd1; cmd2;` is valid */
        }
        ast_node_t *right = parse_and_or(st);
        if (st->error != PARSE_OK) {
            ast_destroy(left);
            return NULL;
        }
        ast_node_t *combined = ast_new_binary(AST_SEQ, left, right);
        if (combined == NULL) {
            set_error(st, PARSE_ERR_OUT_OF_MEMORY);
            ast_destroy(left);
            ast_destroy(right);
            return NULL;
        }
        left = combined;
    }

    return left;
}

ast_node_t *parser_parse(const token_list_t *tokens, parser_error_t *out_error,
                          size_t *out_error_col)
{
    parser_state_t st;
    st.tokens = tokens;
    st.pos = 0;
    st.error = PARSE_OK;
    st.error_col = 0;

    ast_node_t *root = parse_command_list(&st);

    if (st.error != PARSE_OK) {
        if (out_error != NULL) {
            *out_error = st.error;
        }
        if (out_error_col != NULL) {
            *out_error_col = st.error_col;
        }
        return NULL;
    }

    if (peek(&st)->type != TOKEN_EOF) {
        /* We finished parsing a valid command_list but tokens remain —
         * classic case: a stray unmatched ')' with no opening '('. */
        ast_destroy(root);
        if (out_error != NULL) {
            *out_error = PARSE_ERR_UNEXPECTED_TOKEN;
        }
        if (out_error_col != NULL) {
            *out_error_col = peek(&st)->col;
        }
        return NULL;
    }

    if (out_error != NULL) {
        *out_error = PARSE_OK;
    }
    return root;
}

const char *parser_error_message(parser_error_t error)
{
    switch (error) {
        case PARSE_OK:
            return "no error";
        case PARSE_ERR_EXPECTED_WORD:
            return "expected a word after redirection operator";
        case PARSE_ERR_EMPTY_COMMAND:
            return "expected a command";
        case PARSE_ERR_UNCLOSED_PAREN:
            return "unclosed '('";
        case PARSE_ERR_UNEXPECTED_TOKEN:
            return "unexpected token";
        case PARSE_ERR_OUT_OF_MEMORY:
            return "out of memory";
        default:
            return "unknown parse error";
    }
}
