# NeoShell

A POSIX-inspired Unix shell written from scratch in C, built around an
AST-based recursive-descent parser rather than a flat command table.

```
neoshell:~$ export NAME=world
neoshell:~$ echo "hello $NAME" | tr a-z A-Z
HELLO WORLD
neoshell:~$ (cd /tmp && pwd) ; pwd
/tmp
/home/you
neoshell:~$ false || echo "recovered, exit status was $?"
recovered, exit status was 1
```

## Why this project exists

Most shells are toy state machines that special-case `|`, `>`, `&&` as
they're encountered in a flat token array. NeoShell instead builds a
real Abstract Syntax Tree — the same architectural choice production
shells like bash and dash make — so operator precedence and nesting
(`&&`/`||`/`|`/`(...)`) live in *tree structure*, not in a pile of
`if` statements. See [`docs/architecture.md`](docs/architecture.md)
for the full design rationale, module-by-module engineering notes, and
a documented account of every real bug found (and fixed) during
integration testing.

## Features

- Interactive prompt with history and line editing (GNU Readline)
- Full pipelines (`cmd1 | cmd2 | cmd3 | ...`, arbitrary length)
- Logical operators `&&` / `||` with correct short-circuit evaluation
- Command sequencing (`;`)
- Subshells (`(...)`) with correctly isolated `cd`/`exit`/environment
- Pipeline negation (`! cmd`)
- I/O redirection: `<`, `>`, `>>`, and interactive heredocs (`<<`)
- Variable expansion (`$VAR`, `${VAR}`, `$?`, `$$`), tilde expansion
  (`~`), and wildcard/glob expansion (`*`, `?`, `[...]`)
- Correct single-quote (fully literal) vs. double-quote (expansion
  allowed) semantics, including mixed quoting within one word
- Builtins: `cd`, `pwd`, `echo`, `export`, `unset`, `env`, `exit`
- PATH resolution for external commands, with proper `127`/`126`
  shell exit-code conventions
- Signal handling: Ctrl+C aborts the current line without killing the
  shell; Ctrl+\ and Ctrl+Z are safely ignored at the shell's own top
  level; children get normal default signal behavior
- Graceful recovery from syntax errors — a bad line never crashes the
  shell or corrupts its state

## Build & Run

Requires `gcc`, `make`, and `libreadline-dev` (or your distro's
equivalent).

```bash
sudo apt install build-essential libreadline-dev   # Debian/Ubuntu

make            # builds ./build/neoshell
make run        # builds and starts it
```

## Testing

```bash
make test            # 68 lexer + 40 parser unit assertions,
                      # plus 24 black-box integration tests run
                      # against the real compiled binary

make valgrind         # lexer + parser unit tests under Valgrind
make valgrind-shell    # the full shell binary, exercising builtins,
                      # pipes, subshells, variables, redirection
make asan             # AddressSanitizer + UndefinedBehaviorSanitizer
```

All of the above pass clean as of the current commit — 0 warnings
under `-Wall -Wextra -Wpedantic -Werror`, 0 Valgrind errors, 0 bytes
definitely/indirectly/possibly lost. (One category of Valgrind's
output — "still reachable" bytes when a script ends in the `exit`
builtin — is explained in detail in
[`docs/architecture.md` §8](docs/architecture.md), including why it is
not a leak and how that was verified experimentally.)

## Architecture

```
lexer  →  parser  →  AST  →  expander (per-command, at run time)  →  executor
                                                                        │
                                                     ┌──────────────────┼─────────────────┐
                                                 builtins           process           redirection
                                                (in-process)   (fork + execve)     (dup2 wiring)
```

Full grammar, module boundary table, memory-ownership conventions, and
a milestone-by-milestone engineering log (including real bugs found
via testing and how they were diagnosed and fixed) are in
[`docs/architecture.md`](docs/architecture.md).

## Known Limitations

Documented explicitly rather than silently — see
[`docs/architecture.md` §11](docs/architecture.md) for the full list:
no job control / background execution (`&`), no command substitution
or arithmetic expansion yet, heredocs only work with interactive
stdin, no shell-local-vs-exported variable distinction, and pipeline
branches that are a single external command are forked twice (a
documented, correctness-preserving but not maximally efficient
tradeoff).

## Project Structure

```
neoshell/
├── include/neoshell/   # public headers, one per module
├── src/
│   ├── lexer/          # raw input → tokens
│   ├── parser/         # tokens → AST (recursive descent)
│   ├── ast/             # AST node definitions + ownership
│   ├── expander/        # $VAR, ~, glob expansion at execution time
│   ├── executor/         # AST tree-walk: forks, pipes, orchestration
│   ├── process/          # PATH resolution, execve
│   ├── redirection/      # <, >, >>, << via dup2
│   ├── builtins/         # cd, pwd, echo, export, unset, env, exit
│   ├── environment/      # variable storage
│   ├── signals/          # SIGINT/SIGQUIT/SIGTSTP disposition
│   ├── terminal/         # Readline integration
│   └── main.c
├── tests/
│   ├── unit/             # test_lexer.c, test_parser.c
│   └── integration/      # run_tests.sh — black-box tests on the real binary
└── docs/
    └── architecture.md
```

## License

MIT
