#!/bin/sh
# Self-hosting (docs/compiler.md, "Bootstrap chain"; seed/README.md).
#
#   scripts/selfhost.sh --from-seed  the seed still builds this compiler/, and nothing depends on which compiler
#                                    was there first: stage0 from the seed with only a C compiler,
#                                    then with clang 17+ stage1 and stage2, and the same from the
#                                    previous release's eiderc (scripts/previous.sh); all of them
#                                    emit the same LLVM IR for compiler/, so what verify.sh tests is
#                                    this compiler too. stage1 and stage2 build byte-identical seeds, and
#                                    stage2 frees everything it allocates while compiling compiler/
#                                    (-DEI_RT_COUNT_ALLOCS; not with EIDER_SANITIZERS=0). The seed may be of an
#                                    earlier source. When this passes it need not be made again.
#                                    The default; its last line is SELF-HOSTED
#   scripts/selfhost.sh --seed       writes stage2's seed to seed/eiderc.wasm (and the clang that built it to
#                                    seed/eiderc.wasm.clang), after the same checks of stage1 and stage2. It starts from the
#                                    previous release's eiderc when that is fetched: the old seed may not build the sources
#
# stage0 is the seed: cc seed/wasm2c.c, wasm2c seed/eiderc.wasm -> C, cc that C with
# core/eider_core.c (only a C compiler). stage1 is compiler/ built natively by stage0, stage2
# compiler/ built by stage1. An older compiler gets the sources without their `eider =` lines
# (scripts/previous.sh tree), so a minor bump needs nothing special (they need clang 17+: the floor stays 17; the two latest
# are tested, scripts/clang-matrix.sh). The seed is `build --wasm-core
# compiler/main.ei`. Outputs go to target/selfhost/; each step prints its time.
cd "$(dirname "$0")/.." || exit 1
root=$(pwd)
out=target/selfhost
mkdir -p "$out"
EIDER_ROOT=$root; export EIDER_ROOT
EIDER_CACHE=off; export EIDER_CACHE
CC=${CC:-cc}
LCC=${EIDER_LLVM_CC:-clang}
src=compiler/main.ei

now() { date +%s; }
t0=0
step() { printf '%-48s' "$1"; t0=$(now); }
ok() { echo "ok ($(( $(now) - t0 )) s)"; }
die() { echo "FAIL"; [ -n "$2" ] && sed 's/^/    /' "$2" | head -40; echo "selfhost: $1"; exit 1; }
has_clang() {
  major=$("$LCC" --version 2>/dev/null | sed -n 's/.*version \([0-9][0-9]*\)\..*/\1/p' | head -1)
  [ -n "$major" ] && [ "$major" -ge 17 ]
}
clang_id() { "$LCC" --version 2>/dev/null | head -1; }

stage0() {
  [ -f seed/eiderc.wasm ] || { echo "selfhost: no seed/eiderc.wasm (run scripts/selfhost.sh --seed first)"; exit 1; }
  step "stage0: cc seed/wasm2c.c"
  "$CC" -std=c11 -O2 -pedantic -Wall -Wextra -Werror -o "$out/wasm2c" seed/wasm2c.c 2>"$out/cc.log" || die "cc failed on seed/wasm2c.c" "$out/cc.log"
  ok
  step "stage0: wasm2c seed/eiderc.wasm"
  "$out/wasm2c" seed/eiderc.wasm -o "$out/stage0.c" 2>"$out/err.log" || die "wasm2c failed" "$out/err.log"
  ok
  step "stage0: cc the C with core/eider_core.c"
  "$CC" -std=c11 -O1 -w -pthread -o "$out/stage0" "$out/stage0.c" core/eider_core.c 2>"$out/cc.log" || die "cc failed on the seed's C" "$out/cc.log"
  ok
  step "stage0 checks compiler/"
  rm -rf "$out/tree"; sh scripts/previous.sh tree "$out/tree"
  older "$out/stage0" check "$out/tree/$src" >"$out/check.log" 2>&1 || too_old "stage0 could not check compiler/" "$out/check.log"
  ok
}

# too_old <message> <log>: stage0 failed on the sources. When the previous release builds them, the seed is what is behind
# (scripts/release-env/hm-guest.sh reads this line); else the sources are wrong
too_old() {
  [ -z "$P" ] || { wait; [ "$(cat "$P/result" 2>/dev/null)" != built ] || echo "
selfhost: the seed cannot build these sources and the previous release can: scripts/selfhost.sh --seed makes a new one"; }
  die "$1" "$2"
}
# older <compiler> <arguments>: an older compiler, on the copy of the sources that it accepts ($out/tree)
older() { EIDER_ROOT="$root/$out/tree" "$@"; }
# compiler/ built natively by the older compiler $1, into $2
first() { older "$1" build "$out/tree/$src" -o "$2" >"$out/err.log" 2>&1 || die "$1 could not build compiler/" "$out/err.log"; }
# a stage: compiler/ built natively by the compiler $1, into $2
native() {
  "$1" build "$src" -o "$2" >"$out/err.log" 2>&1 || die "$1 could not build compiler/" "$out/err.log"
}

# compiler/'s LLVM IR from the compiler $1, into $2
ir() { "$1" emit-llvm "$src" >"$2" 2>"$out/err.log" || die "$1 emit-llvm failed" "$out/err.log"; }

# stage1 and stage2 build the same seed, and stage2 leaks nothing
seeds_and_leaks() {
printf 'int x;\n' > "$out/w.c"
if ! command -v wasm-ld >/dev/null || ! "${WASM_CC:-clang}" --target=wasm32 -c -o "$out/w.o" "$out/w.c" 2>/dev/null; then
  [ "$1" != --seed ] || die "a seed needs clang with the wasm32 target and wasm-ld"
  skipped=1; echo "skip: the seeds of stage1 and stage2 are not compared: needs clang with the wasm32 target and wasm-ld"
else
step "the seed: stage1 and stage2 build the same"
"$out/stage1" build --wasm-core "$src" -o "$out/stage1.wasm" >"$out/err.log" 2>&1 || die "stage1 build --wasm-core failed" "$out/err.log"
"$out/stage2" build --wasm-core "$src" -o "$out/stage2.wasm" >"$out/err.log" 2>&1 || die "stage2 build --wasm-core failed" "$out/err.log"
cmp -s "$out/stage1.wasm" "$out/stage2.wasm" || die "stage1 and stage2 build different seeds"
ok
fi
if [ "${EIDER_SANITIZERS:-1}" != 0 ]; then   # the leak check is qualification's
step "stage2 leaks nothing (compiler/)"
# the runtime's allocation counter (core/RUNTIME.md, ei_check_leaks)
EIDER_CFLAGS=-DEI_RT_COUNT_ALLOCS "$out/stage1" build "$src" -o "$out/stage2-count" >"$out/err.log" 2>&1 || die "could not build the counting stage2" "$out/err.log"
"$out/stage2-count" emit-llvm "$src" > "$out/count.ll" 2>"$out/count.log" || die "the counting stage2 could not compile compiler/" "$out/count.log"
cmp -s "$out/count.ll" "$out/stage2.ll" || die "the counting stage2 emits different LLVM IR"
grep -qx 'eider: outstanding allocations: 0' "$out/count.log" || die "allocations left over" "$out/count.log"
ok
fi
}

P= skipped=
if [ "${1:---from-seed}" = "--from-seed" ]; then
  # the bootstrap job of a release and the leg `seed` of verify.sh both ask for this: once for the same inputs (scripts/green.sh)
  key=$(sh scripts/green.sh key from-seed)
  if sh scripts/green.sh show "$key"; then echo "SELF-HOSTED"; exit 0; fi
  # the previous release's half, beside the seed's: neither needs the other
  P=$out/previous; rm -rf "$P"; mkdir -p "$P"
  if ! has_clang; then echo "skip: no clang 17+ ($LCC): stage0 can't build compiler/, so what it builds is not checked"; stage0; exit 0; fi
  (
    sh scripts/previous.sh fetch 2>"$P/err.log" || { echo absent > "$P/result"; exit; }
    sh scripts/previous.sh tree "$P/tree" &&
      EIDER_ROOT="$root/$P/tree" "$(sh scripts/previous.sh path)" build "$P/tree/$src" -o "$P/eiderc" >"$P/err.log" 2>&1 &&
      "$P/eiderc" emit-llvm "$src" >"$P/eiderc.ll" 2>"$P/err.log" && echo built > "$P/result"
  ) &
  stage0
  step "stage1: stage0 builds compiler/"
  older "$out/stage0" build "$out/tree/$src" -o "$out/stage1" >"$out/err.log" 2>&1 || too_old "stage0 could not build compiler/" "$out/err.log"
  ok
  step "stage2: stage1 builds compiler/"
  native "$out/stage1" "$out/stage2"
  ok
  step "fixed point: stage1.ll == stage2.ll"
  ir "$out/stage1" "$out/stage1.ll"; ir "$out/stage2" "$out/stage2.ll"
  cmp -s "$out/stage1.ll" "$out/stage2.ll" || die "the compiler built through the seed and the one it builds emit different LLVM IR"
  ok
  step "from release $(sed -n 's/^version //p' seed/previous.txt): the same compiler"
  wait
  case $(cat "$P/result" 2>/dev/null) in
    built) cmp -s "$P/eiderc.ll" "$out/stage2.ll" || die "the compilers built from the previous release and through the seed emit different LLVM IR"; ok ;;
    absent) echo "not checked"; echo "skip: the previous release's eiderc is not here, so its compiler is not compared with the seed's: $(tail -1 "$P/err.log")" ;;
    *) die "the previous release could not build compiler/" "$P/err.log" ;;
  esac
  seeds_and_leaks
  [ "$(cat "$P/result")" != built ] || [ -n "$skipped" ] || echo "ok   from-seed: the seed and the previous release give the same compiler" | tee /dev/stderr | sh scripts/green.sh write "$key" from-seed
  echo "SELF-HOSTED"
  exit 0
fi

has_clang || die "stage1 needs clang 17 or newer ($LCC; set EIDER_LLVM_CC)"
[ "$1" = --seed ] || { sed -n '2,/^$/s/^# \{0,1\}//p' "$0" | head -24; exit 2; }
from=$out/stage0 name=stage0; prev=$(sh scripts/previous.sh path)
if [ -n "$prev" ]; then
  from=$prev name="the previous release"
  rm -rf "$out/tree"; sh scripts/previous.sh tree "$out/tree"
else stage0; fi
step "stage1: $name builds compiler/"
first "$from" "$out/stage1"
ok
step "stage2: stage1 builds compiler/"
native "$out/stage1" "$out/stage2"
ok
step "fixed point: stage1.ll == stage2.ll"
ir "$out/stage1" "$out/stage1.ll"; ir "$out/stage2" "$out/stage2.ll"
cmp -s "$out/stage1.ll" "$out/stage2.ll" || { diff "$out/stage1.ll" "$out/stage2.ll" > "$out/fixed-point.diff"; die "stage1 and stage2 emit different LLVM IR" "$out/fixed-point.diff"; }
ok
seeds_and_leaks --seed
  cp "$out/stage2.wasm" seed/eiderc.wasm
  clang_id > seed/eiderc.wasm.clang
  echo "wrote seed/eiderc.wasm ($(wc -c < seed/eiderc.wasm) bytes, built by $(clang_id))"
echo "SELF-HOSTED"
