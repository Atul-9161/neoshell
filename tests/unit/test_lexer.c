/*
 * test_lexer.c — unit tests for src/lexer/{lexer,token}.c
 *
 * Minimal, dependency-free test harness (no external framework) so the
 * whole project builds with nothing beyond gcc + libc + readline later.
 * Each TEST_CASE is a small, isolated assertion group; failures report
 * the specific expectation that broke rather than aborting the whole
 * suite, so one regression doesn't hide the others.
 */

#include "neoshell/lexer.h"
#include "neoshell/token.h"

#include <stdio.h>
#include <string.h>

static int g_tests_run = 0;
static int g_tests_failed = 0;

#define CHECK(cond, msg)                                              \
    do {                                                              \
        g_tests_run++;                                                \
        if (!(cond)) {                                                \
            g_tests_failed++;                                         \
            printf("  FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__);  \
        }                                                              \
    } while (0)

#define RUN_TEST(fn)                     \
    do {                                  \
        printf("Running %s...\n", #fn);  \
        fn();                             \
    } while (0)

static void test_empty_input(void)
{
    lexer_error_t err;
    token_list_t *list = lexer_tokenize("", &err);
    CHECK(list != NULL, "empty input should not error");
    CHECK(err == LEX_OK, "empty input error code should be LEX_OK");
    CHECK(list->count == 1, "empty input should produce exactly one token (EOF)");
    CHECK(list->items[0].type == TOKEN_EOF, "sole token of empty input should be EOF");
    token_list_destroy(list);
}

static void test_whitespace_only_input(void)
{
    lexer_error_t err;
    token_list_t *list = lexer_tokenize("   \t  \t ", &err);
    CHECK(list != NULL, "whitespace-only input should not error");
    CHECK(list->count == 1, "whitespace-only input should collapse to just EOF");
    CHECK(list->items[0].type == TOKEN_EOF, "sole token should be EOF");
    token_list_destroy(list);
}

static void test_simple_words(void)
{
    lexer_error_t err;
    token_list_t *list = lexer_tokenize("echo hello world", &err);
    CHECK(list != NULL, "simple word sequence should lex successfully");
    CHECK(err == LEX_OK, "no error expected");
    CHECK(list->count == 4, "expected 3 words + EOF");
    CHECK(list->items[0].type == TOKEN_WORD && strcmp(list->items[0].text, "echo") == 0,
          "token 0 should be WORD 'echo'");
    CHECK(list->items[1].type == TOKEN_WORD && strcmp(list->items[1].text, "hello") == 0,
          "token 1 should be WORD 'hello'");
    CHECK(list->items[2].type == TOKEN_WORD && strcmp(list->items[2].text, "world") == 0,
          "token 2 should be WORD 'world'");
    CHECK(list->items[3].type == TOKEN_EOF, "final token should be EOF");
    CHECK(list->items[0].quoting == QUOTE_NONE, "unquoted word should have QUOTE_NONE");
    token_list_destroy(list);
}

static void test_operators(void)
{
    lexer_error_t err;
    token_list_t *list = lexer_tokenize("a | b && c || d ; ( e ) < f > g >> h << i",
                                          &err);
    CHECK(list != NULL, "operator-heavy line should lex successfully");
    CHECK(err == LEX_OK, "no error expected");

    token_type_t expected[] = {
        TOKEN_WORD, TOKEN_PIPE, TOKEN_WORD, TOKEN_AND_IF, TOKEN_WORD,
        TOKEN_OR_IF, TOKEN_WORD, TOKEN_SEMI, TOKEN_LPAREN, TOKEN_WORD,
        TOKEN_RPAREN, TOKEN_REDIR_IN, TOKEN_WORD, TOKEN_REDIR_OUT,
        TOKEN_WORD, TOKEN_REDIR_APPEND, TOKEN_WORD, TOKEN_HEREDOC,
        TOKEN_WORD, TOKEN_EOF
    };
    size_t expected_count = sizeof(expected) / sizeof(expected[0]);

    CHECK(list->count == expected_count, "token count should match expected operator sequence");
    if (list->count == expected_count) {
        for (size_t i = 0; i < expected_count; i++) {
            CHECK(list->items[i].type == expected[i], "operator token type mismatch at index");
        }
    }
    token_list_destroy(list);
}

static void test_single_quotes_are_fully_literal(void)
{
    lexer_error_t err;
    /* Inside single quotes, $ and \ and " all lose their special
     * meaning entirely — this is the defining property of single
     * quotes vs double quotes. */
    token_list_t *list = lexer_tokenize("'$HOME \\ \" literal'", &err);
    CHECK(list != NULL, "single-quoted word should lex successfully");
    CHECK(list->count == 2, "expected one WORD + EOF");
    CHECK(strcmp(list->items[0].text, "$HOME \\ \" literal") == 0,
          "single-quoted content should be preserved exactly, unescaped");
    CHECK(list->items[0].quoting == QUOTE_SINGLE, "should be classified QUOTE_SINGLE");
    token_list_destroy(list);
}

static void test_double_quotes_allow_targeted_escapes(void)
{
    lexer_error_t err;
    token_list_t *list = lexer_tokenize("\"say \\\"hi\\\" to \\$USER\"", &err);
    CHECK(list != NULL, "double-quoted word with escapes should lex successfully");
    CHECK(list->count == 2, "expected one WORD + EOF");
    CHECK(strcmp(list->items[0].text, "say \"hi\" to $USER") == 0,
          "double-quote escapes for \\\" and \\$ should be applied");
    CHECK(list->items[0].quoting == QUOTE_DOUBLE, "should be classified QUOTE_DOUBLE");
    token_list_destroy(list);
}

static void test_mixed_quoting_in_one_word(void)
{
    lexer_error_t err;
    token_list_t *list = lexer_tokenize("hello'world'\"!\"", &err);
    CHECK(list != NULL, "mixed-quote word should lex successfully");
    CHECK(list->count == 2, "expected one WORD + EOF");
    CHECK(strcmp(list->items[0].text, "helloworld!") == 0,
          "adjacent quoted/unquoted segments should concatenate with quotes stripped");
    CHECK(list->items[0].quoting == QUOTE_MIXED,
          "word combining quoted and unquoted regions should be QUOTE_MIXED");
    token_list_destroy(list);
}

static void test_unterminated_single_quote_errors(void)
{
    lexer_error_t err;
    token_list_t *list = lexer_tokenize("echo 'unterminated", &err);
    CHECK(list == NULL, "unterminated single quote should fail to lex");
    CHECK(err == LEX_ERR_UNTERMINATED_SINGLE_QUOTE,
          "error code should identify unterminated single quote");
}

static void test_unterminated_double_quote_errors(void)
{
    lexer_error_t err;
    token_list_t *list = lexer_tokenize("echo \"unterminated", &err);
    CHECK(list == NULL, "unterminated double quote should fail to lex");
    CHECK(err == LEX_ERR_UNTERMINATED_DOUBLE_QUOTE,
          "error code should identify unterminated double quote");
}

static void test_backslash_escapes_outside_quotes(void)
{
    lexer_error_t err;
    token_list_t *list = lexer_tokenize("hello\\ world", &err);
    CHECK(list != NULL, "escaped space should lex successfully");
    CHECK(list->count == 2, "escaped space should keep 'hello world' as ONE word");
    CHECK(strcmp(list->items[0].text, "hello world") == 0,
          "backslash-space should produce a literal space within one word");
    token_list_destroy(list);
}

static void test_bare_ampersand_reports_unsupported(void)
{
    lexer_error_t err;
    token_list_t *list = lexer_tokenize("cmd &", &err);
    CHECK(list == NULL, "bare & should be rejected in Milestone 1");
    CHECK(err == LEX_ERR_UNSUPPORTED_OPERATOR,
          "error code should identify unsupported operator");
}

static void test_redirection_adjacent_to_word_no_space(void)
{
    lexer_error_t err;
    /* "cat<file.txt" — no spaces around the operator. Real shells must
     * handle this; a lexer that requires whitespace around operators
     * is not POSIX-correct. */
    token_list_t *list = lexer_tokenize("cat<file.txt", &err);
    CHECK(list != NULL, "operator with no surrounding whitespace should lex");
    CHECK(list->count == 4, "expected WORD, REDIR_IN, WORD, EOF");
    if (list->count == 4) {
        CHECK(list->items[0].type == TOKEN_WORD && strcmp(list->items[0].text, "cat") == 0,
              "first token should be WORD 'cat'");
        CHECK(list->items[1].type == TOKEN_REDIR_IN, "second token should be REDIR_IN");
        CHECK(list->items[2].type == TOKEN_WORD && strcmp(list->items[2].text, "file.txt") == 0,
              "third token should be WORD 'file.txt'");
    }
    token_list_destroy(list);
}

static void test_bang_operator(void)
{
    lexer_error_t err;
    token_list_t *list = lexer_tokenize("! false", &err);
    CHECK(list != NULL, "'!' should lex successfully");
    CHECK(list->count == 3, "expected BANG, WORD, EOF");
    if (list->count == 3) {
        CHECK(list->items[0].type == TOKEN_BANG, "first token should be TOKEN_BANG");
        CHECK(list->items[1].type == TOKEN_WORD && strcmp(list->items[1].text, "false") == 0,
              "second token should be WORD 'false'");
    }
    token_list_destroy(list);
}

int main(void)
{
    RUN_TEST(test_empty_input);
    RUN_TEST(test_whitespace_only_input);
    RUN_TEST(test_simple_words);
    RUN_TEST(test_operators);
    RUN_TEST(test_bang_operator);
    RUN_TEST(test_single_quotes_are_fully_literal);
    RUN_TEST(test_double_quotes_allow_targeted_escapes);
    RUN_TEST(test_mixed_quoting_in_one_word);
    RUN_TEST(test_unterminated_single_quote_errors);
    RUN_TEST(test_unterminated_double_quote_errors);
    RUN_TEST(test_backslash_escapes_outside_quotes);
    RUN_TEST(test_bare_ampersand_reports_unsupported);
    RUN_TEST(test_redirection_adjacent_to_word_no_space);

    printf("\n%d/%d checks passed\n", g_tests_run - g_tests_failed, g_tests_run);
    return g_tests_failed == 0 ? 0 : 1;
}
