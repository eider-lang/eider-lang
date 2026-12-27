#!/bin/sh
# One part of the tests on a system that scripts/verify.sh does not know yet (macOS, .github/workflows/macos.yml).
# Goes on after a failure, so that a run shows all there is, and stops a test that hangs.
#   scripts/check-platform.sh std|objc|build
# Needs `timeout` (macOS has none: scripts/timeout.pl under that name in PATH).
cd "$(dirname "$0")/.." || exit 1
root=$(pwd)
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
fail=0
case $1 in
  --one) # a test of tests/std, as tests/std/run.sh does it
    f=$2 in=${2%.ei}.in
    [ -f "$in" ] || in=/dev/null
    if [ "$(uname)" != Linux ]; then
      why=
      case ${f##*/} in
        child_spawn.ei|proc_spec.ei) why='reads /proc' ;;
        namespace.ei|netlink.ei) why='an interface of Linux' ;;
        tasks.ei) why='4,000 tasks at once, which are threads here, and too many (#179)' ;;
      esac
      [ -n "$why" ] && { echo "skip $f: $why"; exit 0; }
    fi
    got=$(TMPDIR=/tmp EIDER_STD_TEST=set timeout 180 scripts/ei run "$f" < "$in" 2>&1; echo "exit $?")
    if [ "$got" = "$(cat "${f%.ei}.out")" ]; then echo "ok   $f"
    else { echo "FAIL $f"; printf '%s\n' "$got" | diff "${f%.ei}.out" - | cut -c1-300 | head -25; }; fi
    exit 0 ;;
  std)
    scripts/ei --help > /dev/null 2>&1
    printf '%s\n' tests/std/*.ei | xargs -P 2 -I{} sh -c 'o=$(sh scripts/check-platform.sh --one "$1"); printf "%s\n" "$o"' sh {} | tee "$T/out"
    grep -q '^FAIL' "$T/out" && fail=1
    echo "$(grep -c '^ok' "$T/out") passed, $(grep -c '^skip' "$T/out") skipped, $(grep -c '^FAIL' "$T/out") failed:"; grep -E '^(FAIL|skip)' "$T/out" ;;
  build) # an optimized program
    printf 'fn main() uses io { print("built") }\n' > "$T/p.ei"
    scripts/ei build "$T/p.ei" -o "$T/p" && [ "$("$T/p")" = built ] && echo "ok   build" || { echo "FAIL build"; fail=1; } ;;
  objc) # a library with tasks, in a program whose main is Objective-C (eider-alloy#4)
    cat > "$T/app.ei" <<'I'
export fn app_run(n: i64) -> i64 uses threads {
    let c: Chan[i64] = Chan.new()
    let t = spawn(|| -> () { for i in 0..n { c.send(i) } })
    let mut sum: i64 = 0
    for i in 0..n { sum = sum + c.recv().unwrap_or(0) }
    sum
}
I
    cat > "$T/main.m" <<'I'
#import <Foundation/Foundation.h>
#include "app.h"
int main(void) { @autoreleasepool { NSLog(@"sum %lld main %d", (long long)eider_app_run(1000), [NSThread isMainThread]); return eider_app_run(1000) == 499500 ? 0 : 1; } }
I
    if scripts/ei build --lib "$T/app.ei" -o "$T/app" && clang -fobjc-arc -I"$T" -o "$T/prog" "$T/main.m" "$T/libapp.a" -framework Foundation -lm && timeout 30 "$T/prog"
    then echo "ok   objc"; else echo "FAIL objc"; cat "$T/app.h"; fail=1; fi ;;
  *) echo "usage: check-platform.sh std|build|objc" >&2; exit 2 ;;
esac
exit $fail
