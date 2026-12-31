#!/bin/sh
# One hash of all that the compiler makes of this checkout's programs: the LLVM IR and every message, for each program of tests/, examples/
# and packages/. (Not for the compiler and what is made of its modules: their source is what changed.) When it is the same as before, a change of the checker changed no program, and what only runs
# programs need not run again (scripts/green.sh, `by_ir`).
#
#   sh scripts/ir-key.sh            prints the hash; nothing, and exit 1, when it can't be made
#
# It is kept in target/ir-key for the same compiler sources and programs.
cd "$(dirname "$0")/.." || exit 1
scripts/ei --version > /dev/null 2>&1 || exit 1   # builds target/eiderc when a source is newer
c=target/eiderc; [ -f $c ] || c=target/eiderc.exe; [ -f $c ] || exit 1
# the libraries that some of the programs import: without them those programs are only an error message, here and not on another machine
sh scripts/vendor.sh fetch > /dev/null 2>&1 || exit 1
T=$(mktemp -d) || exit 1; trap 'rm -rf "$T"' EXIT
git ls-files -co --exclude-standard | grep -E '^(tests/(run|std|core|crypto|export)|examples|packages)/.*[.]ei$' > "$T/all"
# (a file with no `main`, test or exported function is only imported by others)
grep -E '^(tests/(run|std|core|crypto|export)|examples)/[^/]*[.]ei$|^packages/[^/]*/main[.]ei$' "$T/all" | sort | while IFS= read -r f; do
  # (nor for what says the toolchain's version: it is new with each release, and the compiler's and the tools' own tests run those)
  case $f in packages/*) all=$(dirname "$f")/*.ei ;; *) all=$f ;; esac
  grep -q '^import core[.]version' $all || grep -q '^import eiderc' "$(dirname "$f")"/*.ei || ! grep -q 'fn main(\|^test \|^export fn ' "$f" || echo "$f"
done > "$T/programs"
[ "$(wc -l < "$T/programs")" -gt 100 ] || exit 1
is=$({ git hash-object $c; git ls-files -co --exclude-standard core std vendor.lock | sort | while IFS= read -r f; do [ ! -f "$f" ] || echo "$f"; done | git hash-object --stdin-paths; git hash-object --stdin-paths < "$T/all"; cat "$T/all"; } | git hash-object --stdin)
[ "$(sed -n 1p target/ir-key 2>/dev/null)" != "$is" ] || { sed -n 2p target/ir-key; exit 0; }
cat > "$T/one" <<'I'
c=$1 f=$2 n=$(echo "$2" | tr / _) d=$(dirname "$0")
emit() { "$c" emit-llvm "$f" "$@" 2>&1 || : > "$d/failed"; }
mkdir -p "$d/out"
{ ! grep -q 'fn main(' "$f" || emit; ! grep -q '^test ' "$f" || emit --test; ! grep -q '^export fn ' "$f" || emit --lib; } | tr -d '\r' | git hash-object --stdin > "$d/out/$n"
I
EIDER_KEPT=0; export EIDER_KEPT
xargs -P "$(nproc 2>/dev/null || echo 4)" -n 1 sh "$T/one" "$PWD/$c" < "$T/programs" || exit 1
[ ! -e "$T/failed" ] || exit 1   # a program that doesn't compile says nothing of what it would do
[ "$(ls "$T/out" | wc -l)" = "$(wc -l < "$T/programs")" ] || exit 1
k=$(cd "$T/out" && for f in *; do echo "$f $(cat "$f")"; done | git hash-object --stdin)
{ echo "$is"; echo "$k"; } > target/ir-key.$$ && mv target/ir-key.$$ target/ir-key
echo "$k"
