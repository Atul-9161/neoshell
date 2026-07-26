/*
 * lexer.h — Public interface for turning raw shell input into a token
 * stream.
 *
 * RESPONSIBILITY BOUNDARY:
 *   The lexer's only job is character-level recognition: it knows about
 *   quotes, operators, and word boundaries. It does NOT know about
 *   grammar (e.g. it does not know that "(" must eventually be matched
 *   by ")", or that "&&" needs a command on each side). That is the
 *   parser's job. This separation is what lets us test the lexer in
 *   complete isolation (see tests/unit/test_lexer.c).
 */

#ifndef NEOSHELL_LEXER_H
#define NEOSHELL_LEXER_H

#include "neoshell/token.h"

/*
 * lexer_error_t — specific lexical failure reasons, so the caller (and
 * our tests) can distinguish failure modes instead of a single opaque
 * "lex failed" bit.
 */
typedef enum {
    LEX_OK = 0,
    LEX_ERR_UNTERMINATED_SINGLE_QUOTE,
    LEX_ERR_UNTERMINATED_DOUBLE_QUOTE,
    LEX_ERR_UNSUPPORTED_OPERATOR,
    LEX_ERR_OUT_OF_MEMORY
} lexer_error_t;

/*
 * lexer_tokenize — tokenize a full line of input.
 *
 * Parameters:
 *   input     - NUL-terminated raw input line (as returned by readline()).
 *               Not modified. Caller retains ownership of `input`.
 *   out_error - if non-NULL, set to LEX_OK on success or the specific
 *               failure reason on failure.
 *
 * Returns:
 *   A newly heap-allocated token_list_t terminated by a TOKEN_EOF, or
 *   NULL if a lexical error occurred (see *out_error for why). On
 *   success, the caller owns the returned list and must eventually call
 *   token_list_destroy() on it.
 *
 * Time complexity: O(n) in the length of `input` — single left-to-right
 * scan, no backtracking. Each character is visited a constant number of
 * times regardless of quoting state.
 */
token_list_t *lexer_tokenize(const char *input, lexer_error_t *out_error);

/* Human-readable description of a lexer_error_t, for error reporting. */
const char *lexer_error_message(lexer_error_t error);

#endif /* NEOSHELL_LEXER_H */
