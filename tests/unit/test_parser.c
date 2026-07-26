/*
 * test_parser.c — unit tests for src/parser/parser.c + src/ast/ast.c
 *
 * Strategy: lex a line for real (reusing the already-verified lexer),
 * then feed the resulting tokens to the parser and assert on the
 * resulting AST's shape. This tests the parser against real token
 * streams rather than hand-built ones, which is both less code and
 * closer to how the parser is actually used.
 */

#include "neoshell/ast.h"
#include "neoshell/lexer.h"
#include "neoshell/parser.h"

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

/* Helper: lex + parse one line, asserting the lex succeeded (lexer
 * correctness is test_lexer.c's job, not this file's). */
static ast_node_t *parse_line(const char *line, parser_error_t *err)
{
    lexer_error_t lex_err;
    token_list_t *tokens = lexer_tokenize(line, &lex_err);
    if (tokens == NULL) {
        printf("  (setup) lexer failed unexpectedly on: %s\n", line);
        return NULL;
    }
    size_t col;
    ast_node_t *ast = parser_parse(tokens, err, &col);
    token_list_destroy(tokens);
    return ast;
}

static void test_single_command(void)
{
    parser_error_t err;
    ast_node_t *ast = parse_line("echo hello world", &err);
    CHECK(ast != NULL, "simple command should parse");
    CHECK(err == PARSE_OK, "no error expected");
    if (ast != NULL) {
        CHECK(ast->type == AST_COMMAND, "root should be AST_COMMAND");
        CHECK(ast->as.command.argc == 3, "expected 3 argv entries");
        CHECK(strcmp(ast->as.command.argv[0], "echo") == 0, "argv[0] should be 'echo'");
    }
    ast_destroy(ast);
}

static void test_pipe_is_left_associative(void)
{
    parser_error_t err;
    ast_node_t *ast = parse_line("a | b | c", &err);
    CHECK(ast != NULL, "pipeline should parse");
    if (ast != NULL) {
        CHECK(ast->type == AST_PIPE, "root should be AST_PIPE");
        /* Left-associative: (a|b)|c means the OUTER node's left child
         * is itself a PIPE node, and its right child is plain 'c'. */
        CHECK(ast->as.binary.left->type == AST_PIPE,
              "outer pipe's left child should itself be a PIPE (left-associative)");
        CHECK(ast->as.binary.right->type == AST_COMMAND,
              "outer pipe's right child should be the final command 'c'");
    }
    ast_destroy(ast);
}

static void test_and_or_precedence_over_pipe(void)
{
    parser_error_t err;
    /* a | b && c  should parse as  (a|b) && c  — pipeline binds
     * tighter than &&/||, matching POSIX precedence. */
    ast_node_t *ast = parse_line("a | b && c", &err);
    CHECK(ast != NULL, "should parse");
    if (ast != NULL) {
        CHECK(ast->type == AST_AND, "root should be AST_AND");
        CHECK(ast->as.binary.left->type == AST_PIPE,
              "left side of && should be the pipeline 'a|b'");
    }
    ast_destroy(ast);
}

static void test_semicolon_sequencing(void)
{
    parser_error_t err;
    ast_node_t *ast = parse_line("a ; b ; c", &err);
    CHECK(ast != NULL, "should parse");
    if (ast != NULL) {
        CHECK(ast->type == AST_SEQ, "root should be AST_SEQ");
    }
    ast_destroy(ast);
}

static void test_trailing_semicolon_is_valid(void)
{
    parser_error_t err;
    ast_node_t *ast = parse_line("echo hi;", &err);
    CHECK(ast != NULL, "trailing semicolon should be valid");
    CHECK(err == PARSE_OK, "no error expected");
    ast_destroy(ast);
}

static void test_subshell(void)
{
    parser_error_t err;
    ast_node_t *ast = parse_line("(echo hi)", &err);
    CHECK(ast != NULL, "subshell should parse");
    if (ast != NULL) {
        CHECK(ast->type == AST_SUBSHELL, "root should be AST_SUBSHELL");
        CHECK(ast->as.unary.child->type == AST_COMMAND,
              "subshell body should be the inner command");
    }
    ast_destroy(ast);
}

static void test_redirection_attached_to_command(void)
{
    parser_error_t err;
    ast_node_t *ast = parse_line("cat < in.txt > out.txt", &err);
    CHECK(ast != NULL, "command with redirections should parse");
    if (ast != NULL) {
        CHECK(ast->type == AST_COMMAND, "root should be AST_COMMAND");
        CHECK(ast->as.command.argc == 1, "only 'cat' should be in argv, not the redirection targets");
        redirection_t *r = ast->as.command.redirs;
        CHECK(r != NULL, "should have a first redirection");
        if (r != NULL) {
            CHECK(r->type == REDIR_IN, "first redirection should be REDIR_IN");
            CHECK(strcmp(r->target, "in.txt") == 0, "first redirection target should be 'in.txt'");
            CHECK(r->next != NULL, "should have a second redirection");
            if (r->next != NULL) {
                CHECK(r->next->type == REDIR_OUT, "second redirection should be REDIR_OUT");
                CHECK(strcmp(r->next->target, "out.txt") == 0, "second redirection target should be 'out.txt'");
            }
        }
    }
    ast_destroy(ast);
}

static void test_negation(void)
{
    parser_error_t err;
    ast_node_t *ast = parse_line("! false", &err);
    CHECK(ast != NULL, "negated pipeline should parse");
    if (ast != NULL) {
        CHECK(ast->type == AST_NEGATE, "root should be AST_NEGATE");
    }
    ast_destroy(ast);
}

static void test_error_pipe_with_nothing_after(void)
{
    parser_error_t err;
    ast_node_t *ast = parse_line("echo hi |", &err);
    CHECK(ast == NULL, "trailing pipe with nothing after should fail to parse");
    CHECK(err == PARSE_ERR_EMPTY_COMMAND, "error should be EMPTY_COMMAND");
}

static void test_error_redirection_with_no_target(void)
{
    parser_error_t err;
    ast_node_t *ast = parse_line("echo hi >", &err);
    CHECK(ast == NULL, "redirection with no target should fail to parse");
    CHECK(err == PARSE_ERR_EXPECTED_WORD, "error should be EXPECTED_WORD");
}

static void test_error_unclosed_paren(void)
{
    parser_error_t err;
    ast_node_t *ast = parse_line("(echo hi", &err);
    CHECK(ast == NULL, "unclosed paren should fail to parse");
    CHECK(err == PARSE_ERR_UNCLOSED_PAREN, "error should be UNCLOSED_PAREN");
}

static void test_error_stray_close_paren(void)
{
    parser_error_t err;
    ast_node_t *ast = parse_line("echo hi)", &err);
    CHECK(ast == NULL, "stray close paren should fail to parse");
    CHECK(err == PARSE_ERR_UNEXPECTED_TOKEN, "error should be UNEXPECTED_TOKEN");
}

static void test_error_empty_parens(void)
{
    parser_error_t err;
    ast_node_t *ast = parse_line("()", &err);
    CHECK(ast == NULL, "empty parentheses should fail to parse");
    CHECK(err == PARSE_ERR_EMPTY_COMMAND, "error should be EMPTY_COMMAND");
}

int main(void)
{
    RUN_TEST(test_single_command);
    RUN_TEST(test_pipe_is_left_associative);
    RUN_TEST(test_and_or_precedence_over_pipe);
    RUN_TEST(test_semicolon_sequencing);
    RUN_TEST(test_trailing_semicolon_is_valid);
    RUN_TEST(test_subshell);
    RUN_TEST(test_redirection_attached_to_command);
    RUN_TEST(test_negation);
    RUN_TEST(test_error_pipe_with_nothing_after);
    RUN_TEST(test_error_redirection_with_no_target);
    RUN_TEST(test_error_unclosed_paren);
    RUN_TEST(test_error_stray_close_paren);
    RUN_TEST(test_error_empty_parens);

    printf("\n%d/%d checks passed\n", g_tests_run - g_tests_failed, g_tests_run);
    return g_tests_failed == 0 ? 0 : 1;
}
