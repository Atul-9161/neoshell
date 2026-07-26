#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE

#include "neoshell/environment.h"

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <limits.h>

extern char **environ;

static int g_last_status = 0;

void environment_init(void)
{
    char cwd[PATH_MAX];
    if (getcwd(cwd, sizeof(cwd)) != NULL) {
        setenv("PWD", cwd, 1);
    }
    if (environment_get("SHELL") == NULL) {
        setenv("SHELL", "neoshell", 1);
    }
}

const char *environment_get(const char *name)
{
    return getenv(name);
}

int environment_set(const char *name, const char *value)
{
    return setenv(name, value, 1);
}

int environment_unset(const char *name)
{
    return unsetenv(name);
}

char **environment_list(void)
{
    return environ;
}

int environment_get_last_status(void)
{
    return g_last_status;
}

void environment_set_last_status(int status)
{
    g_last_status = status;
}
