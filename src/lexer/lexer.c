/*
 * lexer.c — turns a raw input line into a token_list_t.
 *
 * ALGORITHM OVERVIEW
 *   Single left-to-right scan over `input`, no backtracking. At each
 *   position we're in exactly one of two states:
 *     (1) skipping unquoted whitespace, looking for the start of a token
 *     (2) inside an operator or a word, consuming until it ends
 *   Quoting is handled *within* word-scanning (see lex_word) rather than
 *   as a separate top-level state, because a single word can legally
 *   contain multiple quoted regions back to back, e.g.  foo'bar'"baz"$X
 *
 * WHY A HAND-WRITTEN SCANNER INSTEAD OF (F)LEX
 *   A generated scanner is the "normal" choice for a large fixed
 *   grammar, but shell quoting rules are stateful and context-sensitive
 *   in a way that fights flex's regex-per-token model (e.g. "what
 *   `>` means" doesn't change, but "what a `$` means" changes
 *   depending on whether we're inside single quotes right now). A small
 *   hand-written scanner keeps that state explicit and readable, and
 *   keeps the whole module dependency-free.
 *
 * TIME COMPLEXITY: O(n) in strlen(input). Every character is visited a
 * constant number of times: once to classify it, and — for characters
 * copied into a word buffer — once to copy it. No re-scanning.
 */

/* strdup() is POSIX (SUSv2+), not C11 — with -std=c11's strict feature
 * test macros glibc hides it unless we opt in explicitly. Requesting
 * POSIX.1-2008 here is an honest declaration of what this project
 * depends on: NeoShell targets POSIX systems, not freestanding C11. */
#define _POSIX_C_SOURCE 200809L

#include "neoshell/lexer.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* Growable output buffer used while building one dequoted word.       */
/* Kept local to this file: nothing outside lexer.c needs to know how  */
/* a word's text is assembled.                                         */
/* ------------------------------------------------------------------ */
typedef struct {
    char   *data;
    size_t  len;
    size_t  capacity;
} strbuf_t;

#define STRBUF_INITIAL_CAPACITY 32

static int strbuf_init(strbuf_t *buf)
{
    buf->data = malloc(STRBUF_INITIAL_CAPACITY);
    if (buf->data == NULL) {
        return -1;
    }
    buf->data[0] = '\0';
    buf->len = 0;
    buf->capacity = STRBUF_INITIAL_CAPACITY;
    return 0;
}

static int strbuf_push(strbuf_t *buf, char c)
{
    /* +1 for the char we're adding, +1 for the NUL terminator */
    if (buf->len + 2 > buf->capacity) {
        size_t new_capacity = buf->capacity * 2;
        char *grown = realloc(buf->data, new_capacity);
        if (grown == NULL) {
            return -1;
        }
        buf->data = grown;
        buf->capacity = new_capacity;
    }
    buf->data[buf->len] = c;
    buf->len++;
    buf->data[buf->len] = '\0';
    return 0;
}

static void strbuf_free(strbuf_t *buf)
{
    free(buf->data);
    buf->data = NULL;
    buf->len = 0;
    buf->capacity = 0;
}

/* ------------------------------------------------------------------ */
/* Scanner state                                                       */
/* ------------------------------------------------------------------ */
typedef struct {
    const char *input;
    size_t      pos;
    size_t      col;   /* 1-based column of `pos`, for error messages   */
} scanner_t;

static char peek(const scanner_t *s)
{
    return s->input[s->pos];
}

static char peek_at(const scanner_t *s, size_t offset)
{
    /* Safe lookahead: relies on the NUL terminator stopping us before
     * we'd ever read past the allocated buffer, since offset is always
     * small (1) and every read of '\0' is itself a valid, in-bounds
     * read that correctly signals "end of input". */
    for (size_t i = 0; i < offset; i++) {
        if (s->input[s->pos + i] == '\0') {
            return '\0';
        }
    }
    return s->input[s->pos + offset];
}

static void advance(scanner_t *s)
{
    if (s->input[s->pos] != '\0') {
        s->pos++;
        s->col++;
    }
}

static int is_operator_start(char c)
{
    return c == '|' || c == '&' || c == ';' ||
           c == '(' || c == ')' || c == '<' || c == '>' || c == '!';
}

static int is_word_boundary(char c)
{
    return c == '\0' || isspace((unsigned char)c) || is_operator_start(c);
}

/* ------------------------------------------------------------------ */
/* Operator scanning                                                    */
/* ------------------------------------------------------------------ */
static token_t lex_operator(scanner_t *s)
{
    size_t start_col = s->col;
    char c = peek(s);
    token_type_t type;
    const char *text;

    switch (c) {
        case '|':
            if (peek_at(s, 1) == '|') {
                advance(s); advance(s);
                type = TOKEN_OR_IF; text = "||";
            } else {
                advance(s);
                type = TOKEN_PIPE; text = "|";
            }
            break;
        case '&':
            if (peek_at(s, 1) == '&') {
                advance(s); advance(s);
                type = TOKEN_AND_IF; text = "&&";
            } else {
                /* Bare '&' (background execution) is intentionally not
                 * yet a supported operator — see docs/architecture.md
                 * "Future Improvements". We surface it as an error
                 * token rather than silently misinterpreting it. */
                advance(s);
                type = TOKEN_ERROR; text = "&";
            }
            break;
        case ';':
            advance(s);
            type = TOKEN_SEMI; text = ";";
            break;
        case '(':
            advance(s);
            type = TOKEN_LPAREN; text = "(";
            break;
        case ')':
            advance(s);
            type = TOKEN_RPAREN; text = ")";
            break;
        case '!':
            advance(s);
            type = TOKEN_BANG; text = "!";
            break;
        case '<':
            if (peek_at(s, 1) == '<') {
                advance(s); advance(s);
                type = TOKEN_HEREDOC; text = "<<";
            } else {
                advance(s);
                type = TOKEN_REDIR_IN; text = "<";
            }
            break;
        case '>':
            if (peek_at(s, 1) == '>') {
                advance(s); advance(s);
                type = TOKEN_REDIR_APPEND; text = ">>";
            } else {
                advance(s);
                type = TOKEN_REDIR_OUT; text = ">";
            }
            break;
        default:
            /* Unreachable: caller only invokes lex_operator() when
             * is_operator_start() has already confirmed c is one of
             * the cases above. */
            advance(s);
            type = TOKEN_ERROR; text = "?";
            break;
    }

    token_t tok;
    tok.type = type;
    tok.text = strdup(text);
    tok.quoting = QUOTE_NONE;
    tok.line = 1;
    tok.col = start_col;
    return tok;
}

/* ------------------------------------------------------------------ */
/* Word scanning (the interesting part: quote handling)                 */
/* ------------------------------------------------------------------ */

/*
 * lex_word — consume one WORD token starting at the scanner's current
 * position, dequoting as we go.
 *
 * Returns 0 on success (token written to *out), or -1 on a lexical
 * error, in which case *out_error explains why and *out is unspecified.
 */
static int lex_word(scanner_t *s, token_t *out, lexer_error_t *out_error)
{
    size_t start_col = s->col;
    strbuf_t buf;
    if (strbuf_init(&buf) != 0) {
        *out_error = LEX_ERR_OUT_OF_MEMORY;
        return -1;
    }

    int saw_single = 0;
    int saw_double = 0;
    int saw_unquoted = 0;

    while (!is_word_boundary(peek(s))) {
        char c = peek(s);

        if (c == '\'') {
            /* Single-quoted region: everything is literal until the
             * next single quote. No escape sequences exist inside
             * single quotes at all — that is the POSIX rule, and it's
             * what makes single quotes the "give me this exact text"
             * mechanism in shell. */
            saw_single = 1;
            advance(s); /* consume opening quote */
            while (peek(s) != '\'' ) {
                if (peek(s) == '\0') {
                    strbuf_free(&buf);
                    *out_error = LEX_ERR_UNTERMINATED_SINGLE_QUOTE;
                    return -1;
                }
                if (strbuf_push(&buf, peek(s)) != 0) {
                    strbuf_free(&buf);
                    *out_error = LEX_ERR_OUT_OF_MEMORY;
                    return -1;
                }
                advance(s);
            }
            advance(s); /* consume closing quote */

        } else if (c == '"') {
            /* Double-quoted region: literal, except backslash retains
             * its special meaning only before $ ` " \ or newline (the
             * POSIX rule) — before any other character the backslash
             * is kept as a literal backslash. Full parameter/command
             * substitution recognition inside double quotes belongs to
             * the expander (Milestone 3); the lexer's job here is only
             * to find the matching close-quote correctly and preserve
             * enough information for the expander to do its job. */
            saw_double = 1;
            advance(s); /* consume opening quote */
            while (peek(s) != '"') {
                if (peek(s) == '\0') {
                    strbuf_free(&buf);
                    *out_error = LEX_ERR_UNTERMINATED_DOUBLE_QUOTE;
                    return -1;
                }
                if (peek(s) == '\\' &&
                    (peek_at(s, 1) == '$' || peek_at(s, 1) == '`' ||
                     peek_at(s, 1) == '"' || peek_at(s, 1) == '\\')) {
                    advance(s); /* drop the backslash */
                    if (strbuf_push(&buf, peek(s)) != 0) {
                        strbuf_free(&buf);
                        *out_error = LEX_ERR_OUT_OF_MEMORY;
                        return -1;
                    }
                    advance(s);
                } else {
                    if (strbuf_push(&buf, peek(s)) != 0) {
                        strbuf_free(&buf);
                        *out_error = LEX_ERR_OUT_OF_MEMORY;
                        return -1;
                    }
                    advance(s);
                }
            }
            advance(s); /* consume closing quote */

        } else if (c == '\\') {
            /* Unquoted backslash: escapes the very next character,
             * stripping its special meaning (POSIX "escape character").
             * A trailing backslash with nothing after it is a line
             * continuation in full POSIX shells; NeoShell does not yet
             * support multi-line continuation (tracked in
             * docs/architecture.md Future Improvements), so we treat a
             * dangling backslash as a literal backslash rather than
             * erroring, since silently dropping user input is worse. */
            saw_unquoted = 1;
            advance(s);
            if (peek(s) == '\0') {
                if (strbuf_push(&buf, '\\') != 0) {
                    strbuf_free(&buf);
                    *out_error = LEX_ERR_OUT_OF_MEMORY;
                    return -1;
                }
            } else {
                if (strbuf_push(&buf, peek(s)) != 0) {
                    strbuf_free(&buf);
                    *out_error = LEX_ERR_OUT_OF_MEMORY;
                    return -1;
                }
                advance(s);
            }

        } else {
            saw_unquoted = 1;
            if (strbuf_push(&buf, c) != 0) {
                strbuf_free(&buf);
                *out_error = LEX_ERR_OUT_OF_MEMORY;
                return -1;
            }
            advance(s);
        }
    }

    quote_context_t quoting;
    int quote_kinds = saw_single + saw_double;
    if (quote_kinds == 0) {
        quoting = QUOTE_NONE;
    } else if (quote_kinds == 1 && saw_single && !saw_unquoted) {
        quoting = QUOTE_SINGLE;
    } else if (quote_kinds == 1 && saw_double && !saw_unquoted) {
        quoting = QUOTE_DOUBLE;
    } else {
        quoting = QUOTE_MIXED;
    }

    out->type = TOKEN_WORD;
    out->text = buf.data; /* transfer ownership of the strbuf's buffer */
    out->quoting = quoting;
    out->line = 1;
    out->col = start_col;
    return 0;
}

/* ------------------------------------------------------------------ */
/* Public entry point                                                   */
/* ------------------------------------------------------------------ */
token_list_t *lexer_tokenize(const char *input, lexer_error_t *out_error)
{
    lexer_error_t local_error = LEX_OK;
    if (out_error == NULL) {
        out_error = &local_error;
    }
    *out_error = LEX_OK;

    token_list_t *list = token_list_create();
    if (list == NULL) {
        *out_error = LEX_ERR_OUT_OF_MEMORY;
        return NULL;
    }

    scanner_t s;
    s.input = input;
    s.pos = 0;
    s.col = 1;

    while (1) {
        while (isspace((unsigned char)peek(&s))) {
            advance(&s);
        }

        if (peek(&s) == '\0') {
            break;
        }

        token_t tok;
        int rc;

        if (is_operator_start(peek(&s))) {
            tok = lex_operator(&s);
            if (tok.type == TOKEN_ERROR) {
                free(tok.text);
                token_list_destroy(list);
                *out_error = LEX_ERR_UNSUPPORTED_OPERATOR;
                return NULL;
            }
            rc = token_list_push(list, tok);
        } else {
            rc = lex_word(&s, &tok, out_error);
            if (rc != 0) {
                token_list_destroy(list);
                return NULL;
            }
            rc = token_list_push(list, tok);
        }

        if (rc != 0) {
            free(tok.text);
            token_list_destroy(list);
            *out_error = LEX_ERR_OUT_OF_MEMORY;
            return NULL;
        }
    }

    token_t eof_tok;
    eof_tok.type = TOKEN_EOF;
    eof_tok.text = NULL;
    eof_tok.quoting = QUOTE_NONE;
    eof_tok.line = 1;
    eof_tok.col = s.col;

    if (token_list_push(list, eof_tok) != 0) {
        token_list_destroy(list);
        *out_error = LEX_ERR_OUT_OF_MEMORY;
        return NULL;
    }

    return list;
}

const char *lexer_error_message(lexer_error_t error)
{
    switch (error) {
        case LEX_OK:
            return "no error";
        case LEX_ERR_UNTERMINATED_SINGLE_QUOTE:
            return "unterminated single quote";
        case LEX_ERR_UNTERMINATED_DOUBLE_QUOTE:
            return "unterminated double quote";
        case LEX_ERR_UNSUPPORTED_OPERATOR:
            return "unsupported operator (bare '&' — background jobs not yet implemented)";
        case LEX_ERR_OUT_OF_MEMORY:
            return "out of memory";
        default:
            return "unknown lexer error";
    }
}
