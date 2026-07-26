/*
 * parser.h — recursive-descent parser: token_list_t -> ast_node_t.
 *
 * Implements exactly the grammar documented in docs/architecture.md §2:
 *
 *   command_list   -> and_or (';' and_or)* [';']
 *   and_or         -> pipeline (('&&' | '||') pipeline)*
 *   pipeline       -> ['!'] simple_command ('|' simple_command)*
 *   simple_command -> (word | redirection)+
 *                   | '(' command_list ')'
 *
 * RESPONSIBILITY BOUNDARY: the parser only knows grammar. It has no
 * idea what a redirection *does* (that's redirection.c) or how a
 * command *runs* (that's executor.c) — it only knows what shapes of
 * token sequences are grammatically valid and builds the tree that
 * represents that shape.
 */

#ifndef NEOSHELL_PARSER_H
#define NEOSHELL_PARSER_H

#include "neoshell/ast.h"
#include "neoshell/token.h"

typedef enum {
    PARSE_OK = 0,
    PARSE_ERR_EXPECTED_WORD,       /* e.g. `cmd >` with nothing after   */
    PARSE_ERR_EMPTY_COMMAND,       /* e.g. `| cmd`, `&& cmd`, or `()`   */
    PARSE_ERR_UNCLOSED_PAREN,      /* `(cmd` with no matching `)`       */
    PARSE_ERR_UNEXPECTED_TOKEN,    /* trailing garbage after a valid
                                       command_list, e.g. a stray `)`   */
    PARSE_ERR_OUT_OF_MEMORY
} parser_error_t;

/*
 * parser_parse — parse a full token stream into an AST.
 *
 * Parameters:
 *   tokens        - token stream from lexer_tokenize(), must end in
 *                    TOKEN_EOF. Not modified, not consumed — the
 *                    caller still owns and must destroy `tokens`
 *                    after this call (the AST holds its own copies).
 *   out_error      - set to PARSE_OK on success, or the specific
 *                    failure reason.
 *   out_error_col  - if non-NULL and parsing fails, set to the column
 *                    of the token that caused the failure (for
 *                    "syntax error near column N" style messages).
 *
 * Returns the root ast_node_t on success (caller owns it, must call
 * ast_destroy()), or NULL on failure. Also returns NULL (with
 * *out_error == PARSE_OK) if the token stream was empty (just EOF) —
 * that's not an error, it's "nothing to execute."
 */
ast_node_t *parser_parse(const token_list_t *tokens, parser_error_t *out_error,
                          size_t *out_error_col);

const char *parser_error_message(parser_error_t error);

#endif /* NEOSHELL_PARSER_H */
