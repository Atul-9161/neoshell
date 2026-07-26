#!/usr/bin/env bash
# tests/integration/run_tests.sh — black-box tests against the actual
# compiled `neoshell` binary. Unlike the unit tests (which test one
# module in isolation), these verify the whole pipeline end-to-end:
# real input goes in via stdin, real output/exit-status comes out.
#
# Usage: bash tests/integration/run_tests.sh ./build/neoshell

set -u
NEOSHELL="${1:-./build/neoshell}"
PASS=0
FAIL=0

# assert_output CMD_SCRIPT EXPECTED_STDOUT
assert_output() {
    local desc="$1" input="$2" expected="$3"
    local actual
    actual="$(printf '%s\n' "$input" | "$NEOSHELL" 2>/dev/null)"
    if [ "$actual" = "$expected" ]; then
        PASS=$((PASS+1))
    else
        FAIL=$((FAIL+1))
        echo "FAIL: $desc"
        echo "  input:    $input"
        echo "  expected: $expected"
        echo "  actual:   $actual"
    fi
}

# assert_exit_status CMD_SCRIPT EXPECTED_EXIT
assert_exit_status() {
    local desc="$1" input="$2" expected="$3"
    local actual
    printf '%s\n' "$input" | "$NEOSHELL" >/dev/null 2>&1
    actual=$?
    if [ "$actual" = "$expected" ]; then
        PASS=$((PASS+1))
    else
        FAIL=$((FAIL+1))
        echo "FAIL: $desc"
        echo "  input:    $input"
        echo "  expected exit: $expected, actual: $actual"
    fi
}

echo "== Basic execution =="
assert_output "echo builtin" "echo hello" "hello"
assert_output "external command via PATH" "echo -n; /bin/echo hi" "hi"
assert_output "pwd builtin" "pwd" "$(pwd)"

echo "== Variables =="
assert_output "export + expand" "export FOO=bar; echo \$FOO" "bar"
assert_output "quoted single suppresses expansion" "export FOO=bar; echo '\$FOO'" '$FOO'
assert_output "double quotes still expand" "export FOO=bar; echo \"\$FOO baz\"" "bar baz"
assert_output "unset removes var" "export FOO=bar; unset FOO; echo [\$FOO]" "[]"

echo "== Pipelines =="
assert_output "two-stage pipe" "printf 'a\nb\nc\n' | wc -l" "3"
assert_output "three-stage pipe" "printf 'a\nb\nc\n' | grep b | wc -l" "1"

echo "== Logical operators =="
assert_output "&& runs on success" "true && echo yes" "yes"
assert_output "&& skips on failure" "false && echo yes" ""
assert_output "|| runs on failure" "false || echo yes" "yes"
assert_exit_status "exit status propagates" "false" 1
assert_exit_status "true propagates" "true" 0

echo "== Sequencing =="
assert_output "semicolon runs both regardless of status" "false; echo after" "after"

echo "== Redirection =="
TMPFILE="$(mktemp)"
printf '%s\n' "echo redirected > $TMPFILE" | "$NEOSHELL" >/dev/null 2>&1
if [ "$(cat "$TMPFILE")" = "redirected" ]; then
    PASS=$((PASS+1))
else
    FAIL=$((FAIL+1))
    echo "FAIL: output redirection wrote wrong content: $(cat "$TMPFILE")"
fi
printf '%s\n' "echo more >> $TMPFILE" | "$NEOSHELL" >/dev/null 2>&1
if [ "$(cat "$TMPFILE")" = "$(printf 'redirected\nmore')" ]; then
    PASS=$((PASS+1))
else
    FAIL=$((FAIL+1))
    echo "FAIL: append redirection produced wrong content: $(cat "$TMPFILE")"
fi
rm -f "$TMPFILE"

echo "== Subshells =="
assert_output "subshell cd does not affect parent" "(cd /tmp); pwd" "$(pwd)"
assert_output "subshell exit status propagates" "(exit 3) || echo caught" "caught"

echo "== Builtins =="
assert_output "cd + pwd" "cd /tmp; pwd" "/tmp"
assert_output "echo -n suppresses newline" "echo -n a; echo b" "ab"

echo "== Error handling does not crash the shell =="
assert_output "syntax error then next command still runs" "|
echo survived" "survived"
assert_output "unterminated quote then next command still runs" "echo 'oops
echo survived" "survived"
assert_output "command not found then next command still runs" "this_command_does_not_exist_xyz; echo survived" "survived"

echo ""
echo "$PASS passed, $FAIL failed"
[ "$FAIL" -eq 0 ]
