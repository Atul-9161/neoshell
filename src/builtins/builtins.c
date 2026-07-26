#define _POSIX_C_SOURCE 200809L

#include "neoshell/builtins.h"
#include "neoshell/environment.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <limits.h>

typedef int (*builtin_fn_t)(char **argv, int argc);

static int builtin_cd(char **argv, int argc)
{
    const char *target;
    if (argc < 2) {
        target = environment_get("HOME");
        if (target == NULL) {
            fprintf(stderr, "neoshell: cd: HOME not set\n");
            return 1;
        }
    } else {
        target = argv[1];
    }

    if (chdir(target) != 0) {
        fprintf(stderr, "neoshell: cd: %s: %s\n", target, strerror(errno));
        return 1;
    }

    char cwd[PATH_MAX];
    if (getcwd(cwd, sizeof(cwd)) != NULL) {
        environment_set("PWD", cwd);
    }
    return 0;
}

static int builtin_pwd(char **argv, int argc)
{
    (void)argv;
    (void)argc;
    char cwd[PATH_MAX];
    if (getcwd(cwd, sizeof(cwd)) == NULL) {
        fprintf(stderr, "neoshell: pwd: %s\n", strerror(errno));
        return 1;
    }
    printf("%s\n", cwd);
    return 0;
}

static int builtin_echo(char **argv, int argc)
{
    int start = 1;
    int newline = 1;
    if (argc >= 2 && strcmp(argv[1], "-n") == 0) {
        newline = 0;
        start = 2;
    }
    for (int i = start; i < argc; i++) {
        fputs(argv[i], stdout);
        if (i + 1 < argc) fputc(' ', stdout);
    }
    if (newline) fputc('\n', stdout);
    return 0;
}

static int builtin_export(char **argv, int argc)
{
    if (argc < 2) {
        char **env = environment_list();
        for (int i = 0; env[i] != NULL; i++) {
            printf("export %s\n", env[i]);
        }
        return 0;
    }

    int status = 0;
    for (int i = 1; i < argc; i++) {
        char *eq = strchr(argv[i], '=');
        if (eq != NULL) {
            size_t name_len = (size_t)(eq - argv[i]);
            char name[256];
            if (name_len >= sizeof(name)) name_len = sizeof(name) - 1;
            memcpy(name, argv[i], name_len);
            name[name_len] = '\0';
            if (environment_set(name, eq + 1) != 0) {
                fprintf(stderr, "neoshell: export: %s: %s\n", argv[i], strerror(errno));
                status = 1;
            }
        } else {
            if (environment_get(argv[i]) == NULL) {
                environment_set(argv[i], "");
            }
            /* else: already a variable, export is a no-op under our
             * single-tier model (see environment.h design note). */
        }
    }
    return status;
}

static int builtin_unset(char **argv, int argc)
{
    int status = 0;
    for (int i = 1; i < argc; i++) {
        if (environment_unset(argv[i]) != 0) {
            fprintf(stderr, "neoshell: unset: %s: %s\n", argv[i], strerror(errno));
            status = 1;
        }
    }
    return status;
}

static int builtin_env(char **argv, int argc)
{
    (void)argv;
    (void)argc;
    char **env = environment_list();
    for (int i = 0; env[i] != NULL; i++) {
        printf("%s\n", env[i]);
    }
    return 0;
}

static int builtin_exit(char **argv, int argc)
{
    int code = environment_get_last_status();
    if (argc >= 2) {
        code = (int)strtol(argv[1], NULL, 10) & 0xFF; /* shells mask to 8 bits */
    }
    /* Calling exit() here works correctly whether this builtin runs in
     * the shell's own top-level process (ends the shell, the intended
     * behavior for a plain `exit`) or inside a forked child evaluating
     * a subshell/pipeline branch (ends just that child with the given
     * status, which is also the correct behavior for `exit` written
     * inside `(...)`). No special-casing needed — see docs/architecture.md
     * "Milestone 4+" notes. */
    exit(code);
}

static const struct {
    const char   *name;
    builtin_fn_t  fn;
} BUILTIN_TABLE[] = {
    {"cd",     builtin_cd},
    {"pwd",    builtin_pwd},
    {"echo",   builtin_echo},
    {"export", builtin_export},
    {"unset",  builtin_unset},
    {"env",    builtin_env},
    {"exit",   builtin_exit},
};

#define BUILTIN_COUNT (int)(sizeof(BUILTIN_TABLE) / sizeof(BUILTIN_TABLE[0]))

int builtin_lookup(const char *name)
{
    for (int i = 0; i < BUILTIN_COUNT; i++) {
        if (strcmp(BUILTIN_TABLE[i].name, name) == 0) {
            return i;
        }
    }
    return -1;
}

int builtin_run(int index, char **argv, int argc)
{
    if (index < 0 || index >= BUILTIN_COUNT) {
        return 1;
    }
    return BUILTIN_TABLE[index].fn(argv, argc);
}
