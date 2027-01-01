#!/bin/sh
# What to run before a push to a release branch: the quick checks that find most mistakes, in about a minute. A push starts every test on
# every system (docs/site/tooling/releases.md), and a mistake found there costs all of that again.
#
#   sh scripts/before-push.sh
#
# The versions, the imports, the list of system calls, the compiler's lint of itself, and the parts of its tests that compare messages and
# listings with what is recorded (BLESS=1 sh scripts/test-compiler.sh --only "ide packages" records the listings again).
cd "$(dirname "$0")/.." || exit 1
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
scripts/ei --version > "$T/build" 2>&1 || { echo "FAIL build"; tail -20 "$T/build"; exit 1; }   # builds target/eiderc when a source changed
step() { n=$1; shift; { "$@" > "$T/$n" 2>&1 && echo "ok   $n" || { echo "FAIL $n: $*"; grep -A6 '^FAIL\|^error' "$T/$n" | head -30; touch "$T/bad"; }; } & }
step versions sh scripts/version.sh check
step imports sh scripts/check-imports.sh
step calls sh scripts/runtime-calls.sh
step lint scripts/ei lint compiler/main.ei
step messages sh scripts/test-compiler.sh --only "front check multi compile-fail compile-fail-checks ide packages"
wait
[ ! -e "$T/bad" ]
