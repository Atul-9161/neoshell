/*
 * token.h — Token vocabulary shared between the lexer and parser.
 *
 * OWNERSHIP CONTRACT:
 *   A `token_t` owns its `text` buffer. Whoever holds a token_t is
 *   responsible for calling token_destroy() on it exactly once.
 *   token_list_destroy() handles this for an entire stream.
 *
 * WHY A SEPARATE HEADER FROM lexer.h:
 *   The parser needs to know what a token *is* without needing to know
 *   how tokens are *produced*. Keeping token.h free of lexer internals
 *   means the parser module only ever includes token.h, never lexer.h,
 *   enforcing the "parser doesn't know how tokenization works" boundary
 *   described in docs/architecture.md.
 */

#ifndef NEOSHELL_TOKEN_H
#define NEOSHELL_TOKEN_H

#include <stddef.h>

/*
 * token_type_t — every distinct lexical category NeoShell recognizes.
 *
 * These map directly onto grammar terminals in docs/architecture.md's
 * grammar definition. If you add a new operator to the shell language,
 * it starts here.
 */
typedef enum {
    TOKEN_WORD,           /* a command name, argument, or filename          */
    TOKEN_PIPE,           /* |                                             */
    TOKEN_AND_IF,         /* &&                                            */
    TOKEN_OR_IF,          /* ||                                            */
    TOKEN_SEMI,           /* ;                                             */
    TOKEN_LPAREN,         /* (                                             */
    TOKEN_RPAREN,         /* )                                             */
    TOKEN_BANG,           /* !  (pipeline negation)                        */
    TOKEN_REDIR_IN,       /* <                                             */
    TOKEN_REDIR_OUT,      /* >                                             */
    TOKEN_REDIR_APPEND,   /* >>                                            */
    TOKEN_HEREDOC,        /* <<                                            */
    TOKEN_EOF,            /* end of input — always the last token emitted */
    TOKEN_ERROR           /* lexical error (e.g. unterminated quote)       */
} token_type_t;

/*
 * quote_context_t — records how a TOKEN_WORD was quoted in the source.
 *
 * This matters because quoting controls what the expander is allowed to
 * do to this word later:
 *   - QUOTE_NONE:   subject to variable expansion AND wildcard expansion
 *   - QUOTE_DOUBLE: subject to variable expansion, NOT wildcard expansion
 *   - QUOTE_SINGLE: subject to NEITHER — the word is already final
 *   - QUOTE_MIXED:  the word contains multiple quoting styles concatenated
 *                    (e.g. hello"world"'!'$USER) — see docs/architecture.md
 *                    "Known Limitations" for how this is handled today and
 *                    what Milestone 3 (expander) will refine.
 *
 * DESIGN NOTE (documented, not hidden): true POSIX-correct quote handling
 * tracks quoting *per character*, not per token, because a single word can
 * mix quoted and unquoted regions with different expansion rules for each
 * region. NeoShell's lexer collapses this to one dominant context per
 * token for Milestone 1, and flags QUOTE_MIXED when this collapse would
 * lose information. The expander module (Milestone 3) will consume a
 * richer per-segment representation. This is a tracked, intentional
 * simplification — not an oversight.
 */
typedef enum {
    QUOTE_NONE,
    QUOTE_SINGLE,
    QUOTE_DOUBLE,
    QUOTE_MIXED
} quote_context_t;

typedef struct token {
    token_type_t     type;
    char            *text;      /* heap-owned, NUL-terminated, dequoted   */
    quote_context_t  quoting;   /* meaningful only when type == TOKEN_WORD */
    size_t           line;      /* 1-based line number, for error messages */
    size_t           col;       /* 1-based column where the token started  */
} token_t;

/*
 * token_list_t — a growable array of tokens produced by one lex pass.
 *
 * Chosen over a linked list because:
 *   (1) the parser needs random-access lookahead (peek(n)), which is O(1)
 *       on an array and O(n) on a list;
 *   (2) the total token count for one input line is small and bounded by
 *       input length, so amortized-doubling growth has negligible cost;
 *   (3) cache locality during the parse's repeated peeks is better.
 */
typedef struct {
    token_t *items;
    size_t   count;
    size_t   capacity;
} token_list_t;

/* Construction / destruction. See src/lexer/token.c for implementations
 * and detailed ownership commentary. */
token_list_t *token_list_create(void);
void          token_list_destroy(token_list_t *list);
int           token_list_push(token_list_t *list, token_t token);

/*
 * token_destroy — free a single token's owned buffer (token.text).
 *
 * Used by the parser when it consumes a token out of a token_list_t and
 * wants to release it individually rather than waiting for
 * token_list_destroy() to free the whole stream. Safe to call on a
 * token whose text is NULL (e.g. operator tokens with no text).
 */
void token_destroy(token_t *token);

/* Human-readable name for a token type, used in error messages and tests. */
const char *token_type_name(token_type_t type);

#endif /* NEOSHELL_TOKEN_H */
