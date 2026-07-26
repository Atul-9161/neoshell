# NeoShell — Architecture

This document is the running design record for NeoShell. It grows with
each milestone. It is meant to answer, at any point in the project's
history, three questions an interviewer will ask: *what did you build,
why did you build it that way, and what would you do differently at
scale?*

---

## 1. Design Philosophy

NeoShell is built around one governing rule: **each module has exactly
one reason to change.**

- The **lexer** changes only if the *character-level* rules of the
  shell language change (new operator, new quoting rule).
- The **parser** (Milestone 2) changes only if the *grammar* changes.
- The **executor** (Milestone 4+) changes only if *how commands run*
  changes.

This is not decoration — it is what makes the project Valgrind-clean
and testable in isolation. A module that mixes concerns (e.g. a lexer
that also does variable expansion) can't be unit tested without
standing up the rest of the shell, and bugs in one concern hide bugs in
the other.

## 2. Grammar

NeoShell parses (target grammar for Milestone 2; the lexer built in
Milestone 1 produces exactly the terminal tokens this grammar needs):

```
command_list   → and_or (';' and_or)* [';']
and_or         → pipeline (('&&' | '||') pipeline)*
pipeline       → ['!'] simple_command ('|' simple_command)*
simple_command → prefix* word* redirection*
              | '(' command_list ')'
redirection    → ('<' | '>' | '>>' | '<<') word
```

### Why AST over a flat command table

A command-table design ("scan for `|`, split; scan for `>`, grab next
token as filename") works for the trivial case but has no principled
way to represent operator precedence or nesting. `&&` and `||` must
short-circuit correctly relative to `|`, and `(...)` must nest
arbitrarily. Encoding that in a family of `if` statements over a flat
token array produces exactly the kind of combinatorial special-casing
this project's requirements explicitly rule out.

An AST encodes precedence and nesting **structurally** — in the shape
of the tree — rather than **procedurally** in the order of parsing
logic. Execution becomes a straightforward tree walk: each node type
has exactly one evaluation rule, independent of what's elsewhere in the
tree. This is also how production shells (bash, dash) are structured
internally, so it's the answer an interviewer will recognize as
correct.

## 3. Module Boundaries

| Module         | Input                  | Output                | Knows about          |
|-----------------|------------------------|------------------------|-----------------------|
| `lexer`         | raw input line (`char*`) | `token_list_t`         | characters, quoting   |
| `parser`        | `token_list_t`          | `ast_node_t*`           | grammar               |
| `expander`      | `ast_node_t*` (words)   | expanded words          | env vars, wildcards   |
| `executor`      | `ast_node_t*`           | exit status             | tree-walk orchestration |
| `pipeline`      | N commands              | wired fds              | `pipe()`, fd plumbing |
| `redirection`   | one command's redirs    | fds set up for `dup2()` | `open()`, `dup2()`    |
| `process`       | argv, envp              | child result            | `fork()`, `execve()`, `waitpid()` |
| `builtins`      | argv                    | exit status              | shell-internal state (cwd, env) |
| `environment`   | —                       | var storage              | `getenv`/`setenv` semantics |
| `signals`       | —                       | handler state             | `sigaction()`          |
| `terminal`      | —                       | one input line           | Readline                |

No module reaches "sideways" past this table — e.g. `pipeline` never
calls into `builtins` directly; only `executor` orchestrates across
modules. This is what keeps the dependency graph a DAG instead of a
tangle.

## 4. Memory Ownership Conventions (project-wide rule)

NeoShell follows one ownership rule everywhere: **whoever allocates,
frees, unless ownership is explicitly transferred in a function's
documentation comment.** Every public function's header comment states
which parameters it takes ownership of (if any) and what the caller
must free. See `token.h` / `token.c` for the reference example: a
`token_t`'s `text` field is heap-owned by the token once pushed into a
`token_list_t`, and `token_list_destroy()` is the single place that
walks and frees it — there is exactly one code path that owns
"how do all tokens in a stream get freed."

## 5. Milestone 1 — Lexer

### What it does
Converts one raw input line into a `token_list_t`: a flat, ordered,
random-access array of tokens terminated by `TOKEN_EOF`.

### Algorithm
Single left-to-right scan, O(n) in input length, no backtracking. At
each position the scanner is either skipping whitespace, scanning an
operator (with lookahead of exactly 1 character to distinguish `|` from
`||`, `<` from `<<`, `>` from `>>`, `&&` from bare `&`), or scanning a
word. Word-scanning is where quoting is handled — see `lexer.c`'s
`lex_word()` for the character-by-character quoting rules, which are
also inline-documented at each branch (single-quote literal rule,
double-quote targeted-escape rule, unquoted backslash rule).

### Known limitation (intentional, documented, tracked)
Quoting is tracked **per token**, not per character. A token gets one
`quote_context_t` — `NONE`, `SINGLE`, `DOUBLE`, or `MIXED` — describing
the *dominant* quoting style used to build it. This is sufficient for
Milestone 1 because the lexer's only quoting-related job is to find
matching quotes correctly and produce the right dequoted text. It
becomes a real design decision at the **expander** stage (Milestone 3),
where true POSIX behavior requires per-character (or per-segment)
quote tracking: a word like `"$X"'$Y'` must expand `$X` but must NOT
expand `$Y`, and `MIXED` alone can't disambiguate which part is which.
The plan (to be implemented, not yet built) is for the lexer to hand
the expander a segmented representation for `MIXED` words rather than
a single flat string. This tradeoff — simple token model now, richer
segment model when the module that actually needs it is built — is a
deliberate "build for the module that needs the complexity, not
preemptively" choice, and is exactly the kind of tradeoff worth
raising in an interview.

### Error handling
Lexical errors (unterminated quotes, unsupported operators) are
reported via an explicit `lexer_error_t` out-parameter rather than a
global `errno`-style flag, magic return sentinel, or `abort()`. This
means a REPL loop built on top of this lexer can catch a bad line,
print a diagnostic, and keep running — a hard requirement for any
interactive shell (a syntax error must never crash the shell or corrupt
its state).

### Testing
`tests/unit/test_lexer.c` — 12 test cases / 64 individual assertions,
covering: empty input, whitespace-only input, plain words, every
operator (including 2-character operators and operators with no
surrounding whitespace, e.g. `cat<file.txt`), single-quote literalness,
double-quote targeted escaping, mixed quoting within one word,
unterminated single/double quotes, backslash escaping outside quotes,
and the deliberately-rejected bare `&`.

**Verified memory-safe** with two independent tools:
```
make valgrind   # 0 errors, 0 leaks, 61 allocs / 61 frees matched exactly
make asan       # AddressSanitizer + UndefinedBehaviorSanitizer, clean
```

### Interview questions this module should prepare you for
1. *Why not use flex/lex to generate the scanner?* — shell quoting is
   stateful/context-sensitive in a way that fights a regex-per-token
   model; see §"Why a hand-written scanner" in `lexer.c`.
2. *Walk me through how `cat<file.txt` tokenizes with no spaces.* —
   `is_word_boundary()` treats any operator-start character as ending a
   word immediately, so the word-scan for `cat` stops the instant it
   sees `<`, regardless of whitespace.
3. *What's the time complexity of tokenizing an n-character line, and
   why?* — O(n): one scan, each character visited a constant number of
   times (once to classify, once to copy if part of a word); no
   character is ever re-scanned in a different state.
4. *Why does a `token_t` own its `text` buffer instead of pointing into
   the original input string?* — the original input line may be freed
   or reused by Readline's line buffer after the read; tokens must
   outlive that buffer, so their text must be independently owned
   heap memory, not a borrowed pointer into it.
5. *What happens on an unterminated quote — does the shell crash?* —
   no: `lexer_tokenize` returns `NULL` with a specific `lexer_error_t`,
   the partially-built `token_list_t` is destroyed internally (no
   leak — verified under Valgrind), and the caller (a future REPL loop)
   reports the error and re-prompts.

---

## 6. Milestone 2 — Parser & AST

### What it does
`src/parser/parser.c` implements the grammar in §2 as one recursive-descent
function per production (`parse_command_list`, `parse_and_or`,
`parse_pipeline`, `parse_simple_command`), building the `ast_node_t`
tree defined in `src/ast/ast.c`.

### Precedence, made structural
`a | b && c` parses as `AND(PIPE(a,b), c)` — pipelines bind tighter
than `&&`/`||` because `parse_and_or` calls `parse_pipeline` as its
sub-unit, not the reverse. `a | b | c` parses left-associatively as
`PIPE(PIPE(a,b), c)`, verified explicitly in
`test_pipe_is_left_associative`. Neither fact is encoded anywhere as
an `if` statement — it falls directly out of which function calls
which.

### Testing
`tests/unit/test_parser.c` — 13 cases / 40 assertions covering every
grammar production, left-associativity, precedence between pipe and
and/or, trailing semicolons, subshells, redirection attachment, `!`
negation, and four distinct error paths (empty command, missing
redirection target, unclosed paren, stray close paren, empty parens).

### Bug found and fixed during integration (worth knowing for interviews)
The lexer's Milestone 1 test suite covered every operator *except*
`!` — `is_operator_start()` never listed `!`, so `! false` silently
lexed as a WORD token `"!"` instead of `TOKEN_BANG`, and the parser
then had no way to build an `AST_NEGATE` node. This only surfaced once
`test_negation` exercised the parser against real lexer output rather
than hand-built tokens — a concrete demonstration of why the parser
test suite lexes real input instead of constructing `token_list_t`
values by hand (see `test_parser.c`'s top comment).

## 7. Milestone 3 — Expander

### What it does
`src/expander/expander.c` turns each command word into its final,
execve()-ready string(s), applying (in POSIX order) `~` expansion,
then `$VAR`/`${VAR}`/`$?`/`$$` expansion, then wildcard (`glob(3)`)
expansion — gated by each word's `quote_context_t` per the rules
documented in `expander.h`.

### Why this is a separate stage from parsing
Expansion depends on values that don't exist until the moment a
command actually runs (current environment, current `$?`, current
filesystem state for globs). The same AST node executed twice (e.g. in
a loop, once loops exist) must be able to expand differently each
time — that's only possible if expansion is a distinct, late stage
rather than something baked into the tree at parse time.

## 8. Milestone 4 — Process, Redirection, Builtins, Signals, Executor

### Executor: how the AST actually runs
`executor.c`'s `exec_node()` tree-walk is the direct payoff of the
Milestone-1 AST decision: each `ast_type_t` gets exactly one `case`,
each with one clear rule —
`AST_AND`/`AST_OR` short-circuit by checking the left side's exit
status before recursing right; `AST_SEQ` always runs both;
`AST_PIPE` forks two children connected by `pipe()`+`dup2()` and
recurses `exec_node()` on each side *inside* the fork (so a 3-stage
pipeline like `PIPE(PIPE(a,b),c)` correctly nests — the left fork's
own `exec_node()` call forks two more children for `a` and `b`);
`AST_SUBSHELL` forks once and recurses; `AST_NEGATE` inverts 0 status
to 1 and any nonzero to 0.

### A documented performance tradeoff: nested forking in pipelines
Because pipeline evaluation calls `exec_node()` recursively inside an
already-forked child, an external command inside a pipeline is forked
*twice* — once by the pipe machinery, once again inside
`exec_command()`'s own fork+execve path. This is correct (verified by
the pipeline integration tests) but not maximally efficient. A
follow-up optimization — recognized explicitly rather than hidden —
would special-case "this pipeline branch is a single external command"
to `execve()` directly in the already-forked child instead of forking
again. Tracked in Future Improvements.

### Builtins run in-process; a real bug this caused, and its fix
`cd`, `export`, `exit`, etc. must run in the shell's *own* process —
forking would make their effects (working directory, environment,
termination) invisible to the parent. `executor.c` saves fds 0/1/2,
applies any redirections, runs the builtin, then restores the fds.

**Bug found via the integration test suite, not by inspection:**
`echo redirected > file.txt` was silently writing to the terminal
instead of the file, with the file left empty. Root cause: C's stdio
buffers `printf`/`fputs` output; restoring the original stdout fd
*before* that buffer is flushed means the buffered bytes get flushed
to whatever fd 1 points to *after* restoration — the shell's own
terminal — not the file. Fix: `fflush(NULL)` right after the builtin
runs and *before* `redirection_restore_std_fds()`. This is exactly the
kind of bug an integration test catches that a unit test can't, since
it only manifests through the *interaction* of two features (a
buffered-I/O builtin plus fd restoration) that are each individually
correct in isolation.

### A Valgrind finding worth being able to explain in an interview
Running the full shell binary under Valgrind with a script that ends
in the `exit` builtin shows:
```
still reachable: 249 bytes in 6 blocks
```
with `definitely lost: 0 bytes` and `indirectly lost: 0 bytes`. This
is not a leak. `builtin_exit()` calls libc's `exit()` directly from
deep inside the call stack (`main → executor_run → exec_node →
exec_command → builtin_run → builtin_exit`), which terminates the
process immediately — it never unwinds back up to `main()`'s
`ast_destroy(ast)` call for the *currently executing* command. The
memory is reclaimed by the OS the instant the process exits; nothing
is actually lost, which is precisely the distinction Valgrind's
"still reachable" category exists to capture (as opposed to
"definitely lost," which means the pointer itself is gone and the
memory is unrecoverable *even by the OS reaping the whole process*).
Confirmed experimentally: the same script without a trailing `exit`
(relying on EOF instead) shows `0 bytes in 0 blocks` at exit. This was
a deliberate choice, not an oversight — see `builtins.c`'s
`builtin_exit()` comment for why calling `exit()` directly is also
what makes `exit` inside `(...)` subshells correctly terminate only
the subshell.

### Signals
`signals.c` installs a `SIGINT` handler for the interactive shell that
prints a newline and redraws the prompt via Readline's `rl_on_new_line`/
`rl_replace_line`/`rl_redisplay` — the standard pattern for
Readline-based REPLs, with the async-signal-safety caveat documented
directly in the source (see "Future Improvements": the fully rigorous
self-pipe-trick alternative). `SIGQUIT`/`SIGTSTP` are ignored at the
shell's own top level (matching every interactive shell's default) and
reset to `SIG_DFL` in every forked child via `signals_reset_default()`
before that child execs or runs a builtin — so `cat` blocked in a pipe
still dies correctly on Ctrl+C, and Ctrl+\ can still core-dump a
runaway child, without either signal ever touching the shell itself.

## 9. Full-Project Testing Summary

```
make test        # 68 lexer assertions + 40 parser assertions +
                  # 24 black-box integration tests against the real
                  # compiled ./build/neoshell binary — ALL PASS
make valgrind     # lexer + parser unit tests: 0 errors, 0 leaks
make valgrind-shell   # full shell binary exercising builtins, pipes,
                  # subshells, variables, redirection: 0 errors,
                  # 0 bytes definitely/indirectly/possibly lost
make asan         # AddressSanitizer + UBSan on lexer/parser: clean
```

Integration tests (`tests/integration/run_tests.sh`) are true
black-box tests: they pipe real shell scripts into the compiled
binary's stdin and assert on real stdout/exit-status, exactly as a
user or CI system would invoke it — not a mock, not a unit-level
simulation of "what the shell would do."

## 10. Folder Structure

```
neoshell/
├── Makefile
├── include/neoshell/
│   ├── ast.h  builtins.h  environment.h  executor.h  expander.h
│   ├── lexer.h  parser.h  process.h  redirection.h  signals.h
│   ├── terminal.h  token.h
├── src/
│   ├── ast/  builtins/  environment/  executor/  expander/
│   ├── lexer/  parser/  process/  redirection/  signals/  terminal/
│   └── main.c
├── tests/
│   ├── unit/  test_lexer.c  test_parser.c
│   └── integration/  run_tests.sh
└── docs/
    └── architecture.md
```

## 11. Future Improvements (updated, tracked, not yet built)

- Segmented per-region quote tracking for `MIXED`-quoted words (noted
  since Milestone 1).
- Multi-line input / line continuation; heredocs currently only work
  in interactive mode (read via successive `terminal_read_line` calls),
  not when NeoShell is fed a non-interactive script — a heredoc in
  piped/redirected input will read from the same stdin stream that's
  also feeding subsequent commands, which is a real, documented
  limitation of the current single-pass REPL loop.
- Background execution (`&`) / job control — currently an explicit
  lexer error rather than silently mishandled or ignored.
- Two-tier shell-local vs. exported variables (currently collapsed —
  see `environment.h`).
- Avoid the double-fork inside pipeline branches that are a single
  external command (see §10).
- Async-signal-safe `SIGINT` handling via the self-pipe trick, removing
  the current (documented, industry-common) reliance on calling
  Readline functions from within a signal handler.
- `set -o pipefail` and `set -e` style options.
- Command substitution (`` `cmd` `` / `$(cmd)`) and arithmetic
  expansion (`$((expr))`) — not yet implemented at all.

