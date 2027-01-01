#!/bin/sh
# Runs every tests/std/*.ei through scripts/ei (C core linked) and compares stdout+stderr
# and the exit code with the .out file (last line `exit N`). stdin is the .in file next to
# the test when there is one, else /dev/null.
# fs_tasks.ei runs again with EIDER_IO_URING=off and with EIDER_TASKS=threads.
# Then the runtime-layer tests that use threads (atomics, channels, tasks, the event loop)
# are built once under ThreadSanitizer and run $EIDER_TSAN_RUNS times each
# (default 3), when the C compiler can build and run a TSan program (else `skip`). Not
# stack_overflow.ei: under TSan a thread can run out of stack inside the sanitizer's own
# code, which then dies of SIGSEGV before our handler runs (tests/core checks the handler
# under TSan, in C).
# The tests run at the same time, at most $STD_JOBS at once (default: half the CPUs, at least 2);
# the lines are in the order of the tests.
# --extras: without the first, plain run of every test, which scripts/test-compiler.sh does too (verify.sh's compiler leg)
cd "$(dirname "$0")/../.." || exit 1
# compare <test> <what else its line says> <name of the kept output> <got>. A failing test keeps its
# whole output in target/std-fail/<name>.got (and the expected in .want), so a flake under load is
# diagnosable afterwards; the diff is printed in full.
compare() {
  exp=${1%.ei}.out
  if [ "$4" = "$(cat "$exp")" ]; then echo "ok   $1$2"; return 0; fi
  echo "FAIL $1$2"; printf '%s\n' "$4" | diff "$exp" -
  printf '%s\n' "$4" > "target/std-fail/$3.got"; cp "$exp" "target/std-fail/$3.want"
  echo "  output kept in target/std-fail/$3.got"
}
# --one <scratch directory> <file> <ways>: one test, each way after the other (they write the same files): plain, tsan,
# or with a setting
if [ "$1" = --one ]; then
  T=$2 f=$3; n=$(basename "${f%.ei}"); shift 3
  in="${f%.ei}.in"
  [ -f "$in" ] || in=/dev/null
  EIDER_STD_TEST=set; export EIDER_STD_TEST
  for how in "$@"; do
    case $how in
      plain) compare "$f" "" "$n" "$(scripts/ei run "$f" <"$in" 2>&1; echo "exit $?")" ;;
      tsan)
        if ! EIDER_CACHE=off EIDER_CFLAGS="-fsanitize=thread -g" scripts/ei build "$f" -o "$T/$n" >"$T/$n.log" 2>&1; then
          echo "FAIL $f (tsan): build"; cat "$T/$n.log"; continue
        fi
        i=1
        while [ $i -le "${EIDER_TSAN_RUNS:-3}" ]; do
          compare "$f" " (tsan, run $i)" "$n.tsan" "$(TSAN_OPTIONS="halt_on_error=1 exitcode=66" "$T/$n" </dev/null 2>&1; echo "exit $?")"
          i=$((i + 1))
        done ;;
      *) compare "$f" " ($how)" "$n.$how" "$(env "$how" scripts/ei run "$f" </dev/null 2>&1; echo "exit $?")" ;;
    esac
  done >"$T/$n.out"
  exit 0
fi
mkdir -p target/tmp target/std-fail
fail=0
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
# (the probe uses longjmp, which traps rely on: a TSan that cannot follow it is skipped)
printf '#include <setjmp.h>\nstatic jmp_buf j;\nstatic void jump(void) { longjmp(j, 1); }\nint main(void) { if (setjmp(j) == 0) jump(); return 0; }\n' > "$T/probe.c"
threads="atomic sync chan chan_wake task task_trap pool_drop lock_trap rwlock event service tasks cancel_fd fs_tasks"
if [ "${EIDER_SANITIZERS:-1}" = 0 ]; then
  threads=
elif ${CC:-cc} -fsanitize=thread -o "$T/probe" "$T/probe.c" 2>/dev/null && "$T/probe" >/dev/null 2>&1; then
  :
else
  echo "skip tsan runs of the runtime tests: ${CC:-cc} cannot build a -fsanitize=thread program"
  threads=
fi
for f in tests/std/*.ei; do
  n=$(basename "${f%.ei}") how=
  [ "$1" = --extras ] || how=plain
  # file I/O from tasks (#41) without io_uring, and on threads: the same output
  [ $n = fs_tasks ] && how="$how EIDER_IO_URING=off EIDER_TASKS=threads"
  case " $threads " in *" $n "*) how="$how tsan" ;; esac
  [ -z "$how" ] || echo "$f $how"
done >"$T/queue"
# (scripts/ei builds the compiler on first use: once, before they start)
scripts/ei --help >/dev/null 2>&1
J=${STD_JOBS:-$(n=$(($(nproc 2>/dev/null || echo 4) / 2)); [ "$n" -lt 2 ] && n=2; echo "$n")}
xargs -P "$J" -L1 sh tests/std/run.sh --one "$T" <"$T/queue"
while read -r f how; do
  o=$T/$(basename "${f%.ei}").out
  # a test that left no line did not finish
  [ -s "$o" ] || echo "FAIL $f ($how) gave no result" >"$o"
  cat "$o"
  ! grep -q "^FAIL" "$o" || fail=1
done <"$T/queue"

# a linker that leaves out libraries nothing needs, which is what Ubuntu's gcc asks for: libm stays (every result was NaN, #383).
# In an optimized program without `%` on floats: `%`, also in code that is never called, needs libm by itself
printf 'import std.math\nfn main() uses io {\n    let mut x = 0.0\n    for i in 0..1 { x = (i + 7) as f64 / 2.0 }\n    print(x.floor())\n}\n' > target/tmp/floor.ei
got=$(EIDER_CFLAGS="$EIDER_CFLAGS -Wl,--as-needed" scripts/ei build target/tmp/floor.ei -o target/tmp/floor 2>&1 | grep -v "^built"; target/tmp/floor 2>&1)
if [ "$got" = 3.0 ]; then echo "ok   libm (--as-needed)"; else echo "FAIL libm (--as-needed): $got"; fail=1; fi
exit $fail
