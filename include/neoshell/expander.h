/*
 * expander.h — turns AST command words (still containing $VAR, ~, and
 * glob metacharacters) into the final argv execve() will receive.
 *
 * WHY THIS RUNS AFTER PARSING, NOT DURING LEXING:
 *   Expansion depends on *runtime* state (current environment variable
 *   values, current $?, filesystem contents for globs) that doesn't
 *   exist yet at lex/parse time — those only see the literal source
 *   text. Expansion has to be its own late stage so it always reflects
 *   the state at the moment a command actually runs, e.g. in
 *   `X=1; echo $X; X=2; echo $X`, the *same textual* AST for `echo $X`
 *   must expand differently the second time.
 *
 * QUOTING RULES APPLIED HERE (see also lexer.h's quote_context_t docs):
 *   QUOTE_SINGLE : no expansion at all — word passed through verbatim.
 *   QUOTE_NONE   : variable expansion AND wildcard expansion AND
 *                  leading '~' expansion.
 *   QUOTE_DOUBLE : variable expansion only (no wildcard, no ~).
 *   QUOTE_MIXED  : treated like QUOTE_NONE for variable expansion, as
 *                  a documented simplification (see lexer.h) — the
 *                  lexer collapsed per-character quote info into one
 *                  token-level tag, so the expander cannot tell which
 *                  sub-region was single-quoted. Wildcard expansion is
 *                  intentionally NOT applied to MIXED words, since a
 *                  user writing `'*'ext` almost certainly means the
 *                  `*` literally (it was quoted) even though we can't
 *                  prove that with the current token model.
 */

#ifndef NEOSHELL_EXPANDER_H
#define NEOSHELL_EXPANDER_H

#include "neoshell/token.h"

/*
 * expander_expand_argv — expand a command's raw argv into final argv.
 *
 * Parameters:
 *   argv     - raw words as parsed (NUL-terminated strings, argc of them)
 *   quotes   - parallel array of each word's quote_context_t
 *   argc     - number of words in argv/quotes
 *   out_argc - set to the length of the returned array (can differ
 *              from argc when globbing expands one word to many, or a
 *              variable expands to an empty string and is dropped per
 *              POSIX field-splitting-of-the-empty-result behavior for
 *              unquoted expansions)
 *
 * Returns a newly heap-allocated, NULL-terminated array of newly
 * heap-allocated strings. Caller owns the result and must free it with
 * expander_free_argv(). Returns NULL on allocation failure.
 */
char **expander_expand_argv(char **argv, quote_context_t *quotes, int argc,
                             int *out_argc);

void expander_free_argv(char **argv);

#endif /* NEOSHELL_EXPANDER_H */
