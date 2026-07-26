#define _POSIX_C_SOURCE 200809L

#include "neoshell/redirection.h"
#include "neoshell/terminal.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int apply_one(const redirection_t *r)
{
    switch (r->type) {
        case REDIR_IN: {
            int fd = open(r->target, O_RDONLY);
            if (fd < 0) {
                fprintf(stderr, "neoshell: %s: %s\n", r->target, strerror(errno));
                return -1;
            }
            if (dup2(fd, STDIN_FILENO) < 0) {
                close(fd);
                return -1;
            }
            close(fd);
            return 0;
        }
        case REDIR_OUT: {
            int fd = open(r->target, O_WRONLY | O_CREAT | O_TRUNC, 0644);
            if (fd < 0) {
                fprintf(stderr, "neoshell: %s: %s\n", r->target, strerror(errno));
                return -1;
            }
            if (dup2(fd, STDOUT_FILENO) < 0) {
                close(fd);
                return -1;
            }
            close(fd);
            return 0;
        }
        case REDIR_APPEND: {
            int fd = open(r->target, O_WRONLY | O_CREAT | O_APPEND, 0644);
            if (fd < 0) {
                fprintf(stderr, "neoshell: %s: %s\n", r->target, strerror(errno));
                return -1;
            }
            if (dup2(fd, STDOUT_FILENO) < 0) {
                close(fd);
                return -1;
            }
            close(fd);
            return 0;
        }
        case REDIR_HEREDOC: {
            /* Buffer the heredoc body in an unlinked temp file rather
             * than a pipe: a pipe has a limited kernel buffer (often
             * 64KB), and writing a large heredoc body before anything
             * reads it back could deadlock. A temp file has no such
             * limit and is the approach real shells' heredoc
             * implementations use. Unlinking immediately after
             * mkstemp means the file's storage is automatically
             * reclaimed by the kernel the moment the last fd to it
             * closes — no cleanup call needed, no leaked temp files
             * even if the shell crashes mid-command. */
            char template[] = "/tmp/neoshell_heredoc_XXXXXX";
            int fd = mkstemp(template);
            if (fd < 0) {
                fprintf(stderr, "neoshell: heredoc: cannot create temp file\n");
                return -1;
            }
            unlink(template);

            while (1) {
                char *line = terminal_read_line("> ");
                if (line == NULL) {
                    /* Ctrl+D ends the heredoc early, same as bash. */
                    break;
                }
                if (strcmp(line, r->target) == 0) {
                    free(line);
                    break;
                }
                size_t len = strlen(line);
                ssize_t w1 = write(fd, line, len);
                ssize_t w2 = write(fd, "\n", 1);
                free(line);
                if (w1 < 0 || w2 < 0) {
                    close(fd);
                    return -1;
                }
            }

            if (lseek(fd, 0, SEEK_SET) < 0) {
                close(fd);
                return -1;
            }
            if (dup2(fd, STDIN_FILENO) < 0) {
                close(fd);
                return -1;
            }
            close(fd);
            return 0;
        }
    }
    return -1; /* unreachable */
}

int redirection_apply_all(const redirection_t *redirs)
{
    for (const redirection_t *r = redirs; r != NULL; r = r->next) {
        if (apply_one(r) != 0) {
            return -1;
        }
    }
    return 0;
}

void redirection_save_std_fds(int saved[3])
{
    saved[0] = dup(STDIN_FILENO);
    saved[1] = dup(STDOUT_FILENO);
    saved[2] = dup(STDERR_FILENO);
}

void redirection_restore_std_fds(const int saved[3])
{
    if (saved[0] >= 0) { dup2(saved[0], STDIN_FILENO);  close(saved[0]); }
    if (saved[1] >= 0) { dup2(saved[1], STDOUT_FILENO); close(saved[1]); }
    if (saved[2] >= 0) { dup2(saved[2], STDERR_FILENO); close(saved[2]); }
}
