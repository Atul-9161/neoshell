#define _POSIX_C_SOURCE 200809L

#include "neoshell/process.h"
#include "neoshell/environment.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

char *process_resolve_path(const char *cmd)
{
    if (strchr(cmd, '/') != NULL) {
        /* POSIX: a command name containing '/' is used directly,
         * never searched for in PATH. We still return a copy so the
         * caller's ownership/free contract is uniform regardless of
         * which branch was taken. */
        return strdup(cmd);
    }

    const char *path_env = environment_get("PATH");
    if (path_env == NULL || path_env[0] == '\0') {
        path_env = "/usr/local/bin:/usr/bin:/bin"; /* sane fallback */
    }

    char *path_copy = strdup(path_env);
    if (path_copy == NULL) {
        return NULL;
    }

    char *saveptr = NULL;
    char *dir = strtok_r(path_copy, ":", &saveptr);
    while (dir != NULL) {
        size_t needed = strlen(dir) + 1 + strlen(cmd) + 1;
        char *candidate = malloc(needed);
        if (candidate == NULL) {
            free(path_copy);
            return NULL;
        }
        snprintf(candidate, needed, "%s/%s", dir, cmd);

        struct stat st;
        if (stat(candidate, &st) == 0 && S_ISREG(st.st_mode) &&
            access(candidate, X_OK) == 0) {
            free(path_copy);
            return candidate;
        }

        free(candidate);
        dir = strtok_r(NULL, ":", &saveptr);
    }

    free(path_copy);
    return NULL;
}

void process_exec_or_exit(char **argv)
{
    if (argv == NULL || argv[0] == NULL) {
        _exit(0); /* nothing to run — e.g. a bare redirection command */
    }

    char *resolved = process_resolve_path(argv[0]);
    if (resolved == NULL) {
        fprintf(stderr, "neoshell: %s: command not found\n", argv[0]);
        _exit(127);
    }

    extern char **environ;
    execve(resolved, argv, environ);

    /* execve only returns on failure. */
    int err = errno;
    if (err == EACCES) {
        fprintf(stderr, "neoshell: %s: permission denied\n", argv[0]);
    } else if (err == ENOEXEC) {
        fprintf(stderr, "neoshell: %s: exec format error\n", argv[0]);
    } else {
        fprintf(stderr, "neoshell: %s: %s\n", argv[0], strerror(err));
    }
    free(resolved);
    _exit(126);
}
