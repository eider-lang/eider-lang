#!/bin/sh
# Programs that live on what the checker allows, built with the sanitizers and the C core's invariant checks: a report on one is a
# soundness bug (docs/design/memory-safety.md, "what is checked").
#   1. the copy-elision programs (tests/safety/run/s9_*, compiler/tests/ir/lend.ei) under ASan, UBSan and TSan, each by itself;
#   2. generated programs of tests/safety/diff/gen4.ei and gen5.ei (values read in place, operands that free what is accessed)
#      under ASan+UBSan: seeds 1 to N, 16 functions each. Small ones: the sanitizers' build time grows faster than the program.
# They run side by side and share an object cache, so the C core is built once per set of flags.
# Usage: sh tests/safety/san/generated.sh [eiderc] [N]   (default: target/eiderc-next, 200; $TEST_JOBS at once, default the CPUs)
cd "$(dirname "$0")/../../.." || exit 1
if [ "$1" = --one ]; then # what, sanitizer or generator, file or seed: one line when it fails
  if [ "$2" = elide ]; then
    f=$4 o=$T/$3-$(basename "$4" .ei)
    flags="-Werror -O2 -fsanitize=$3 -DEI_RT_CHECK_INVARIANTS"; [ "$3" = undefined ] && flags="$flags -fsanitize-undefined-trap-on-error"
    ASAN_OPTIONS=detect_leaks=0 EIDER_CFLAGS=$flags "$E" run "$f" > "$o" 2>&1; rc=$?
    if [ -f "${f%.ei}.out" ]; then cmp -s "$o" "${f%.ei}.out" && exit 0
    elif [ $rc = 0 ] && ! grep -q "Sanitizer\|runtime error:" "$o"; then exit 0; fi
    echo "FAIL generated: $f under $3: $(head -5 "$o" | tr '\n' ' ' | cut -c1-400)"
  else
    p=$T/$3-$4; mkdir -p "$p"; "$T/$3" "$4" 16 > "$p/p.ei"
    EIDER_CFLAGS="-O2 -fsanitize=address,undefined -fno-sanitize-recover=undefined -DEI_RT_CHECK_INVARIANTS" "$E" run "$p/p.ei" > "$p/o" 2>&1
    if grep -qx done "$p/o"; then rm -rf "$p"; exit 0; fi
    mkdir -p target/verify; cp "$p/p.ei" "target/verify/generated_$3_$4.ei"
    echo "FAIL generated: $3 seed $4 (kept target/verify/generated_$3_$4.ei): $(tail -3 "$p/o" | tr '\n' ' ' | cut -c1-400)"
  fi
  exit 0
fi
E=${1:-target/eiderc-next} N=${2:-200}
case $E in /*) ;; *) E=$(pwd)/$E ;; esac
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
export E T EIDER_CACHE="$T/cache"
for g in gen4 gen5; do "$E" build tests/safety/diff/$g.ei -o "$T/$g" > "$T/log" 2>&1 || { echo "FAIL generated: cannot build $g.ei"; head -5 "$T/log"; exit 1; }; done
{
  for f in tests/safety/run/s9_*.ei compiler/tests/ir/lend.ei; do for s in address undefined thread; do echo "elide $s $f"; done; done
  i=1; while [ $i -le "$N" ]; do echo "gen gen4 $i"; echo "gen gen5 $i"; i=$((i + 1)); done
} > "$T/queue"
xargs -P "${TEST_JOBS:-$(nproc 2>/dev/null || echo 4)}" -L1 sh tests/safety/san/generated.sh --one < "$T/queue" > "$T/bad" 2>&1; rc=$?
cat "$T/bad"
[ $rc = 0 ] && [ ! -s "$T/bad" ] || exit 1
echo "ok   generated programs under the sanitizers: $(grep -c '^elide' "$T/queue") copy-elision runs, $(grep -c '^gen' "$T/queue") programs, no report"
