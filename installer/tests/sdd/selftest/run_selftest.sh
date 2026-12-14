#!/usr/bin/env bash
# Proves the SDD harness can fail on broken specs, crashes, hangs, and unused facts.
# Usage: run_selftest.sh <sdd runner>
set -uo pipefail

runner="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"
work="$(mktemp -d)"
trap 'rm -rf "${work:?}"' EXIT
cd "$work"
failures=0

scenario() {
    printf 'Scenario: under verification\nSpec: self-check\nCard: %s\n%b\n' "$2" "$3" > "$1"
}

check() {
    local what="$1" expected="$2" text="$3"
    shift 3
    local output status
    output="$("$runner" "$@" 2>&1)"
    status=$?
    if [ "$status" != "$expected" ] || ! grep -qF -- "$text" <<<"$output"; then
        echo "not ok - $what: exit $status, expected $expected and [$text], got:"
        sed 's/^/    /' <<<"$output"
        failures=$((failures + 1))
    else
        echo "ok - $what"
    fi
}

scenario right.facts selftest_reports 'Is Input = x\nExpect Value = x'
check "a true expectation passes" 0 "1 passed, 0 failed" right.facts

scenario wrong.facts selftest_reports 'Is Input = x\nExpect Value = y'
check "a false expectation fails" 1 "expected [y], got [x]" wrong.facts

scenario abort.facts selftest_crash 'Expect Value = reached'
check "an abort fails even after passing checks" 1 "CRASHED" abort.facts

scenario segv.facts selftest_segfault 'Expect Value = reached'
check "a segfault fails, and the run continues" 1 "CRASHED" segv.facts right.facts
check "the run continues past a crash" 1 "1 passed, 1 failed" segv.facts right.facts

scenario hang.facts selftest_hang 'Timeout: 1\nExpect Value = reached'
check "a hang fails" 1 "HUNG" hang.facts

scenario throw.facts selftest_throw 'Expect Value = reached'
check "an exception fails" 1 "threw an exception: deliberate" throw.facts

scenario exit.facts selftest_exit 'Expect Value = reached'
check "exiting early fails, even with status 0" 1 "stopped early" exit.facts

scenario unused.facts selftest_reports 'Is Input = x\nIs Ignored = z\nExpect Value = x'
check "a fact the card never reads fails" 1 "fact never used: Ignored" unused.facts

scenario unevaluated.facts selftest_reports 'Is Input = x\nExpect Value = x\nExpect Other = y'
check "an expectation never evaluated fails" 1 "expectation never evaluated: Other" unevaluated.facts

scenario nothing.facts selftest_nothing 'Expect Value = x'
check "a card that does nothing fails" 1 "expectation never evaluated: Value" nothing.facts

scenario missing_fact.facts selftest_reports 'Expect Value ='
check "asking for an absent fact fails" 1 "does not give: Input" missing_fact.facts

scenario stray.facts selftest_stray_file 'Is Marker = a\nExpect Value = yes\nExpect Isolated = a'
scenario stray2.facts selftest_stray_file 'Is Marker = b\nExpect Value = yes\nExpect Isolated = b'
check "scenarios do not share a directory" 0 "2 passed, 0 failed" stray.facts stray2.facts
[ ! -e left_behind.txt ] && echo "ok - nothing is left where the suite was run" || { echo "not ok - files left behind"; failures=$((failures + 1)); }

check "a missing facts file cannot pass" 2 "could not open" no_such.facts
: > empty.facts
check "an empty facts file cannot pass" 2 "no scenarios" empty.facts
printf 'Scenario: x\nSpec: s\nCard: selftest_reports\nIs Input = x\nExpct Value = x\n' > typo.facts
check "a misspelt line cannot be ignored" 2 "not understood" typo.facts
printf 'Scenario: x\nSpec: s\nCard: no_such_card\nExpect Value = x\n' > card.facts
check "an unknown card cannot pass" 2 "no card named" card.facts
printf 'Scenario: x\nSpec: s\nCard: selftest_reports\nIs Input = x\n' > none.facts
check "a scenario that expects nothing cannot pass" 2 "expects nothing" none.facts
printf 'Scenario: x\nCard: selftest_reports\nIs Input = x\nExpect Value = x\n' > nospec.facts
check "a scenario with no source cannot pass" 2 "cites no spec" nospec.facts
printf 'Scenario: x\nSpec: s\nCard: selftest_reports\nIs Input = x\nExpect Value = x\nExpect Value = y\n' > repeat.facts
check "a repeated key cannot hide one" 2 "repeated key" repeat.facts
check "no arguments cannot pass" 2 "Usage"

if [ "$failures" != 0 ]; then
    echo "The SDD harness is not trustworthy: $failures self-test check(s) failed." >&2
    exit 1
fi
echo "The SDD harness can fail: all self-test checks behaved."
