/*
 * environment.h — shell variable / environment management.
 *
 * DESIGN NOTE (documented simplification): POSIX shells distinguish
 * between a *shell variable* (local to the shell, not passed to
 * children) and an *exported* variable (also placed in the process
 * environment for execve()). NeoShell collapses this distinction:
 * every `export NAME=VALUE` goes straight into the process
 * environment via setenv(3), and there is currently no shell-local-
 * only variable tier. This is a deliberate scope cut for the current
 * milestone, tracked in docs/architecture.md "Future Improvements" —
 * implementing the two-tier model would mean environment.c owns its
 * own name->value table instead of delegating to libc's environ, and
 * only copies the exported subset into envp at execve() time.
 */

#ifndef NEOSHELL_ENVIRONMENT_H
#define NEOSHELL_ENVIRONMENT_H

/* environment_init — call once at shell startup. Ensures PWD is set
 * and consistent with the actual current working directory. */
void environment_init(void);

/* Thin, documented wrappers over libc's environment functions so every
 * other module goes through one place rather than calling
 * setenv/getenv directly — this is the seam where the two-tier model
 * described above would be inserted later without touching callers. */
const char *environment_get(const char *name);
int         environment_set(const char *name, const char *value);
int         environment_unset(const char *name);

/*
 * environment_list — returns the current process environment
 * (equivalent to `environ`), for the `env` builtin. Caller does NOT
 * own the returned array or its strings — this is a read-only view,
 * valid until the next environment_set/unset call.
 */
char **environment_list(void);

/* Exit status of the most recently completed command ($? expansion). */
int  environment_get_last_status(void);
void environment_set_last_status(int status);

#endif /* NEOSHELL_ENVIRONMENT_H */
