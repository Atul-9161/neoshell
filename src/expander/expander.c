#define _POSIX_C_SOURCE 200809L

#include "neoshell/expander.h"
#include "neoshell/environment.h"

#include <ctype.h>
#include <glob.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* ------------------------------------------------------------------ */
/* Stage 1: leading '~' expansion (QUOTE_NONE only, caller enforces)   */
/* ------------------------------------------------------------------ */
static char *expand_tilde(const char *word)
{
    if (word[0] == '~' && (word[1] == '\0' || word[1] == '/')) {
        const char *home = environment_get("HOME");
        if (home == NULL) {
            return strdup(word);
        }
        size_t home_len = strlen(home);
        size_t rest_len = strlen(word + 1);
        char *out = malloc(home_len + rest_len + 1);
        if (out == NULL) {
            return NULL;
        }
        memcpy(out, home, home_len);
        memcpy(out + home_len, word + 1, rest_len + 1); /* includes NUL */
        return out;
    }
    return strdup(word);
}

/* ------------------------------------------------------------------ */
/* Stage 2: $VAR / ${VAR} / $? / $$ expansion                          */
/* ------------------------------------------------------------------ */
static char *expand_variables(const char *word)
{
    size_t cap = strlen(word) + 16;
    size_t len = 0;
    char *out = malloc(cap);
    if (out == NULL) {
        return NULL;
    }

    for (size_t i = 0; word[i] != '\0'; ) {
        if (word[i] != '$' || word[i + 1] == '\0') {
            if (len + 2 > cap) {
                cap *= 2;
                char *grown = realloc(out, cap);
                if (grown == NULL) { free(out); return NULL; }
                out = grown;
            }
            out[len++] = word[i++];
            continue;
        }

        /* word[i] == '$' and there is at least one more character */
        i++; /* consume '$' */
        char name[256];
        const char *value;
        char numbuf[32];

        if (word[i] == '?') {
            snprintf(numbuf, sizeof(numbuf), "%d", environment_get_last_status());
            value = numbuf;
            i++;
        } else if (word[i] == '$') {
            snprintf(numbuf, sizeof(numbuf), "%d", (int)getpid());
            value = numbuf;
            i++;
        } else if (word[i] == '{') {
            i++;
            size_t start = i;
            while (word[i] != '\0' && word[i] != '}') {
                i++;
            }
            size_t namelen = i - start;
            if (namelen >= sizeof(name)) namelen = sizeof(name) - 1;
            memcpy(name, word + start, namelen);
            name[namelen] = '\0';
            if (word[i] == '}') i++;
            value = environment_get(name);
            if (value == NULL) value = "";
        } else if (isalpha((unsigned char)word[i]) || word[i] == '_') {
            size_t start = i;
            while (isalnum((unsigned char)word[i]) || word[i] == '_') {
                i++;
            }
            size_t namelen = i - start;
            if (namelen >= sizeof(name)) namelen = sizeof(name) - 1;
            memcpy(name, word + start, namelen);
            name[namelen] = '\0';
            value = environment_get(name);
            if (value == NULL) value = "";
        } else {
            /* '$' not followed by a valid variable-name start (e.g.
             * "$5", "$ ", "$@" — none of which NeoShell implements
             * yet, tracked in Future Improvements) is passed through
             * literally, matching the principle of "don't silently
             * eat characters the user typed." */
            if (len + 2 > cap) {
                cap *= 2;
                char *grown = realloc(out, cap);
                if (grown == NULL) { free(out); return NULL; }
                out = grown;
            }
            out[len++] = '$';
            continue;
        }

        size_t vlen = strlen(value);
        while (len + vlen + 1 > cap) {
            cap *= 2;
            char *grown = realloc(out, cap);
            if (grown == NULL) { free(out); return NULL; }
            out = grown;
        }
        memcpy(out + len, value, vlen);
        len += vlen;
    }

    out[len] = '\0';
    return out;
}

/* ------------------------------------------------------------------ */
/* Stage 3: wildcard (glob) expansion — QUOTE_NONE only                */
/* ------------------------------------------------------------------ */
static int has_glob_chars(const char *s)
{
    return strpbrk(s, "*?[") != NULL;
}

static int push_word(char ***out, size_t *count, size_t *cap, char *word)
{
    if (*count >= *cap) {
        size_t new_cap = (*cap) * 2;
        char **grown = realloc(*out, sizeof(char *) * (new_cap + 1));
        if (grown == NULL) {
            return -1;
        }
        *out = grown;
        *cap = new_cap;
    }
    (*out)[(*count)++] = word;
    return 0;
}

char **expander_expand_argv(char **argv, quote_context_t *quotes, int argc,
                             int *out_argc)
{
    size_t cap = (size_t)argc + 8;
    char **out = malloc(sizeof(char *) * (cap + 1));
    if (out == NULL) {
        return NULL;
    }
    size_t count = 0;

    for (int i = 0; i < argc; i++) {
        quote_context_t q = quotes[i];
        char *after_tilde = (q == QUOTE_SINGLE) ? strdup(argv[i]) : expand_tilde(argv[i]);
        if (after_tilde == NULL) goto fail;

        char *after_vars;
        if (q == QUOTE_SINGLE) {
            after_vars = after_tilde;
        } else {
            after_vars = expand_variables(after_tilde);
            free(after_tilde);
            if (after_vars == NULL) goto fail;
        }

        if (q == QUOTE_NONE && has_glob_chars(after_vars)) {
            glob_t g;
            int rc = glob(after_vars, GLOB_NOCHECK, NULL, &g);
            if (rc == 0) {
                for (size_t k = 0; k < g.gl_pathc; k++) {
                    char *dup = strdup(g.gl_pathv[k]);
                    if (dup == NULL || push_word(&out, &count, &cap, dup) != 0) {
                        free(dup);
                        globfree(&g);
                        free(after_vars);
                        goto fail;
                    }
                }
                globfree(&g);
                free(after_vars);
            } else {
                /* GLOB_NOSPACE or similar low-level failure: fall back
                 * to treating the word literally rather than aborting
                 * the whole command. */
                if (push_word(&out, &count, &cap, after_vars) != 0) goto fail;
            }
        } else {
            if (push_word(&out, &count, &cap, after_vars) != 0) goto fail;
        }
    }

    out[count] = NULL;
    *out_argc = (int)count;
    return out;

fail:
    for (size_t j = 0; j < count; j++) {
        free(out[j]);
    }
    free(out);
    return NULL;
}

void expander_free_argv(char **argv)
{
    if (argv == NULL) {
        return;
    }
    for (int i = 0; argv[i] != NULL; i++) {
        free(argv[i]);
    }
    free(argv);
}
