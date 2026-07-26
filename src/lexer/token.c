/*
 * token.c — token_list_t implementation.
 *
 * MEMORY OWNERSHIP:
 *   token_list_create() returns a list the caller owns.
 *   token_list_push() copies the token_t *struct* into the array (cheap:
 *     it's just a type tag, a pointer, an enum, and two size_t's) but
 *     the *pointed-to* text buffer is NOT copied — ownership of `text`
 *     transfers to the list. Do not free token.text after pushing it;
 *     the list will free it in token_list_destroy().
 *   token_list_destroy() frees every token's text, then the array, then
 *     the list struct itself. Safe to call with list == NULL.
 */

#include "neoshell/token.h"

#include <stdlib.h>
#include <string.h>

#define TOKEN_LIST_INITIAL_CAPACITY 16

token_list_t *token_list_create(void)
{
    token_list_t *list = malloc(sizeof(token_list_t));
    if (list == NULL) {
        return NULL;
    }

    list->items = malloc(sizeof(token_t) * TOKEN_LIST_INITIAL_CAPACITY);
    if (list->items == NULL) {
        free(list);
        return NULL;
    }

    list->count = 0;
    list->capacity = TOKEN_LIST_INITIAL_CAPACITY;
    return list;
}

void token_destroy(token_t *token)
{
    if (token == NULL) {
        return;
    }
    free(token->text);
    token->text = NULL;
}

void token_list_destroy(token_list_t *list)
{
    if (list == NULL) {
        return;
    }

    for (size_t i = 0; i < list->count; i++) {
        token_destroy(&list->items[i]);
    }

    free(list->items);
    free(list);
}

int token_list_push(token_list_t *list, token_t token)
{
    if (list == NULL) {
        return -1;
    }

    if (list->count == list->capacity) {
        size_t new_capacity = list->capacity * 2;
        token_t *grown = realloc(list->items, sizeof(token_t) * new_capacity);
        if (grown == NULL) {
            /* realloc failure: original block is still valid and owned
             * by `list`, so we simply report failure without leaking. */
            return -1;
        }
        list->items = grown;
        list->capacity = new_capacity;
    }

    list->items[list->count] = token;
    list->count++;
    return 0;
}

const char *token_type_name(token_type_t type)
{
    switch (type) {
        case TOKEN_WORD:         return "WORD";
        case TOKEN_PIPE:         return "PIPE";
        case TOKEN_AND_IF:       return "AND_IF";
        case TOKEN_OR_IF:        return "OR_IF";
        case TOKEN_SEMI:         return "SEMI";
        case TOKEN_LPAREN:       return "LPAREN";
        case TOKEN_RPAREN:       return "RPAREN";
        case TOKEN_BANG:         return "BANG";
        case TOKEN_REDIR_IN:     return "REDIR_IN";
        case TOKEN_REDIR_OUT:    return "REDIR_OUT";
        case TOKEN_REDIR_APPEND: return "REDIR_APPEND";
        case TOKEN_HEREDOC:      return "HEREDOC";
        case TOKEN_EOF:          return "EOF";
        case TOKEN_ERROR:        return "ERROR";
        default:                 return "UNKNOWN";
    }
}
