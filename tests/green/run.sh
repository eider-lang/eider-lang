#!/bin/sh
# scripts/green.sh in a small repository of its own: a record is used for the same inputs only. Every
# line of docs/site/tooling/releases.md's "What a test run repeats" that says what must run is a check here.
cd "$(dirname "$0")/../.." || exit 1
root=$(pwd -P)
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
for v in $(env | sed -n 's/^\(EIDER_[A-Z0-9_]*\|VERIFY_[A-Z0-9_]*\|SAN\|SEED\|CC\|CXX\|WASM_CC\|GREEN_[A-Z]*\)=.*/\1/p'); do unset "$v"; done
r=$T/eider-lang
mkdir -p "$r/scripts" "$r/std" "$r/core" "$r/compiler" "$r/docs" "$r/seed" "$r/tests/std" "$r/tests/core" "$r/tests/cbmc" "$r/tests/run" "$r/tests/pkg" "$T/eider-http/scripts" "$T/eider-logging" "$T/eider-toml"
cp "$root/scripts/green.sh" "$root/scripts/check-tools.sh" "$r/scripts/"
for f in VERSION README.md seed/a.c docs/a.md install.sh std/a.ei core/a.c compiler/main.ei tests/std/a.ei tests/core/a.c tests/core/a.ei tests/cbmc/a.c scripts/side-by-side.sh scripts/check-platform.sh tests/run/a.ei tests/pkg/a.sh scripts/verify.sh scripts/ship.sh; do echo one >"$r/$f"; done
echo target/ >"$r/.gitignore"
for d in eider-http eider-logging eider-toml; do echo one >"$T/$d/a.ei"; (cd "$T/$d" && git init -q); done
mkdir -p "$T/eider-toml/scripts"
echo 'DEPS="logging"' >"$T/eider-http/scripts/env.sh"; echo 'DEPS=""' >"$T/eider-toml/scripts/env.sh"
cd "$r" && git init -q && git add -A && git -c user.name=t -c user.email=t@t commit -qm one
n=0; fail=0
ok() { n=$((n + 1)); }
no() { echo "FAIL green: $1"; fail=1; }
g() { sh scripts/green.sh "$@"; }
pass() { echo "ok   $1 fine" | g write "$(g key "$1")" "$1"; }
runs() { if g show "$(g key "$1")" >"$T/out"; then no "$2: $1 was reused"; else ok; fi; }
kept() { if g show "$(g key "$1")" >"$T/out" && grep -q "^ok   $1 fine" "$T/out" && grep -q "^reused $1: " "$T/out"; then ok; else no "$2: $1 was not reused"; fi; }
all="compiler driver safety sanfuzz seed docs misc std core clang pkg eider crypto memsafe tool-http tool-toml clang-20-quick seed-translator"

# each <what> <units that must run | all | none>: checks every unit, four at a time
cat >"$T/one" <<'EOF'
if sh scripts/green.sh show "$(sh scripts/green.sh key "$1")" >"$2/$1" && grep -q "^ok   $1 fine" "$2/$1" && grep -q "^reused $1: " "$2/$1"; then echo kept; else echo runs; fi >"$2/$1.is"
EOF
each() {
  rm -rf "$T/each"; mkdir "$T/each"
  printf '%s\n' $all | xargs -P 4 -I{} sh "$T/one" {} "$T/each"
  for u in $all; do
    case " $2 " in *" $u "*|" all ") want=runs ;; *) want=kept ;; esac
    is=$(cat "$T/each/$u.is"); if [ "$is" = $want ]; then ok; else no "$1: $u should be $want, is $is"; fi
  done
}
each "with no record" all
for u in $all; do echo "$u"; done | xargs -P 4 -I{} sh -c 'echo "ok   {} fine" | sh scripts/green.sh write "$(sh scripts/green.sh key {})" {}'
each "nothing changed" none
# change <file> <the units that must run>: exactly those, and all are kept when the file is as it was
change() {
  f=$1; old=$(cat "$f"); echo two >>"$f"
  each "changed $f" "$2"
  printf '%s\n' "$old" >"$f"
}
change docs/a.md "docs misc"
change README.md "docs misc"
change scripts/ship.sh "docs misc"
change scripts/check-platform.sh "docs misc"
noncore=$(echo $all | sed "s/ memsafe / /")
noncore=$(echo $noncore | sed "s/ seed-translator//")
change std/a.ei "$noncore"
change core/a.c all
change compiler/main.ei "$noncore"
change VERSION "$noncore memsafe"   # (what is no version number any more counts for all)
change scripts/verify.sh "$noncore memsafe"
change seed/a.c "$noncore seed-translator"
readers="compiler driver safety sanfuzz seed docs misc"
change tests/std/a.ei "$readers std"
change tests/core/a.ei "$readers core"
change tests/core/a.c "core docs misc"
change tests/cbmc/a.c "memsafe docs misc"
change scripts/side-by-side.sh "core memsafe docs misc"
change tests/pkg/a.sh "$readers pkg"
change tests/run/a.ei "$readers clang clang-20-quick"
change install.sh "$readers eider"
change ../eider-http/a.ei "tool-http"
change ../eider-logging/a.ei "tool-http"
change ../eider-toml/a.ei "tool-toml"
# a file nobody listed, not committed: an input of every unit
echo x >new.txt; each "a new file" "$noncore memsafe"; rm new.txt
each "as at the start" none
# the checker's files and the IR of the programs (scripts/ir-key.sh, which here says what target/ir has)
mkdir -p target; echo one >target/ir; for f in check llvm; do echo one >compiler/$f.ei; done
echo '[ -f target/ir ] && cat target/ir' >scripts/ir-key.sh
for u in $all; do pass "$u"; done
checked=$(echo " $noncore " | sed 's/ std / /; s/ core / /; s/ clang / /; s/ crypto / /')
change compiler/check.ei "$checked"        # the same programs
change compiler/llvm.ei "$noncore"         # not a file of the checker
echo two >target/ir; change compiler/check.ei "$noncore"   # other programs
rm target/ir; change compiler/check.ei "$noncore"          # nobody knows
echo one >target/ir; each "the same programs again" none
rm compiler/check.ei compiler/llvm.ei scripts/ir-key.sh target/ir
each "without them" none
# another release number: only what prints or compares it runs again, but a new MAJOR.MINOR runs everything. So with the seed that a release commits
number() {
  echo "$1" >VERSION; mkdir -p packages/pkg packages/doc
  for d in core std compiler packages/pkg packages/doc; do printf '[package]\nversion = "%s"\neider = "%s"\n' "$1" "${1%.*}" >$d/eider.toml; done
  printf 'pub const VERSION: str = "%s"\npub const PATCH: u64 = %s\npub const SERIES: str = "%s"\n' "$1" "${1##*.}" "${1%.*}" >core/version.ei
}
number 0.12.9; for f in eiderc.wasm eiderc.wasm.clang previous.txt; do echo one >seed/$f; done
for u in $all; do pass "$u"; done
prints="compiler driver seed docs misc pkg eider"
number 0.12.10; each "another PATCH" "$prints"
for f in eiderc.wasm eiderc.wasm.clang previous.txt; do echo two >seed/$f; done; each "a release's seed too" "$prints seed-translator"
for f in eiderc.wasm eiderc.wasm.clang previous.txt; do echo one >seed/$f; done; number 0.13.0; each "another MINOR" all
number 0.12.9; each "the number as it was" none
change core/version.ei all   # something else in such a file
sed -i 's/^version = .*/version = "0.12.8"/' core/eider.toml; each "a number that is not VERSION's" all
rm -r packages VERSION core/version.ei core/eider.toml std/eider.toml compiler/eider.toml seed/eiderc.wasm seed/eiderc.wasm.clang seed/previous.txt; echo one >VERSION
# a file that goes
mv std/a.ei "$T/a.ei"; runs std "a file removed"; mv "$T/a.ei" std/a.ei
# settings and tools
EIDER_CFLAGS=-O3 runs std "EIDER_CFLAGS"
CC=false runs std "another C compiler"
VERIFY_ALL=1 runs std "VERIFY_ALL=1"
EIDER_CACHE=/x VERIFY_JOBS=3 kept std "a job count and a cache directory"
# with the sanitizers counts without them, not the other way round
EIDER_SANITIZERS=0 kept core "a sanitizer run for a plain one"
rm -rf target/green
export EIDER_SANITIZERS=0; pass core; kept core "a plain run for a plain one"; unset EIDER_SANITIZERS
runs core "a plain run for a sanitizer run"
# the full matrix counts for the quick one, not the other way round
pass clang-20; k=$(g key clang-20-quick); if g show "$k" | grep -q "^reused clang-20: "; then ok; else no "the full matrix for the quick one"; fi
rm -rf target/green; pass clang-20-quick; runs clang-20 "the quick matrix for the full one"
# what is not recorded: a failure, a skip, nothing, inputs that changed during the run
for l in "FAIL std x" "skip std: no clang" "     skip thread sanitizer" "nothing"; do
  { [ "$l" = nothing ] || echo "ok   std fine"; echo "$l"; } | g write "$(g key std)" std; runs std "after \`$l\`"
done
k=$(g key std); echo two >>std/a.ei; echo "ok   std fine" | g write "$k" std 2>/dev/null; runs std "changed while it ran"; echo one >std/a.ei; runs std "changed while it ran, and back"
# a caller that took the known failures and skips itself (scripts/check-platform.sh)
printf 'ok   std fine\nskip std: known\n' | GREEN_JUDGED=1 g write "$(g key std)" std; kept std "a skip that the caller knows"; rm -rf target/green
# the crypto backends by name count like the built ones, so that a machine asks before it builds them
mkdir -p target/crypto/awslc target/crypto/libressl target/crypto/fetch; pass crypto
rm -r target/crypto; runs crypto "without the backends"; GREEN_BACKENDS="awslc libressl" kept crypto "the backends named"; GREEN_BACKENDS=awslc runs crypto "one backend fewer"
# a record that is used is new again: job.sh drops the ones that nobody asked for in a month
f=target/green/$(g key std).ok; pass std; touch -t 202001010000 "$f"; kept std "an old record"; if [ -n "$(find "$f" -mtime -1)" ]; then ok; else no "a used record keeps its old time"; fi
# a record that is empty or cut (the machine stopped while it was written)
for c in ': >' 'sed -i \$d'; do pass std; f=target/green/$(g key std).ok; eval "$c \"\$f\""; runs std "a record after \`$c\`"; done
# the last job of a release asks for the records with this set (scripts/release-env/job.sh, `files`), the jobs that made them had it not
pass std; if [ "$(g key std)" = "$(GREEN_RECORDED=1 g key std)" ]; then ok; else no "GREEN_RECORDED changes a key"; fi
# the reason
pass std; echo two >>tests/std/a.ei
case $(g why std) in *"changed since its last green run: tests/std/a.ei") ok ;; *) no "why std: $(g why std)" ;; esac

# scripts/series.sh: which commits may be released when two series get releases. `origin` is a repository here, `c` its clone
o=$T/origin; c=$T/clone; mkdir "$o"; cd "$o" && git init -q -b main
at() { echo "$1" >VERSION; echo "$1 $2" >>log; git add -A; git -c user.name=t -c user.email=t@t commit -qm "$1 $2"; }
series() { # <branch or tag> <version> <what it says>
  rm -rf "$c"; git clone -q "$o" "$c"; r=$(git -C "$c" rev-parse -q --verify "origin/$1" || git -C "$c" rev-parse "$1^{commit}")
  got=$(sh "$root/scripts/series.sh" "$c" "$r" "$2" 2>&1) || got="refused: $got"
  case $got in $3) ok ;; *) no "series $1 $2: $got, not $3" ;; esac
}
merge() { git checkout -q "$1" && { git -c user.name=t -c user.email=t@t merge -q --no-edit -X ours "$2" >/dev/null || no "merge"; }; }
at 0.12.9 release; git tag v0.12.9; git branch 0.12; git checkout -q -b 0.13; at 0.13.0 release; git tag v0.13.0; git checkout -q main; git merge -q --ff-only 0.13
series 0.13 0.13.1 current
series v0.12.9 0.12.9 older
# a fix for 0.12: nothing of 0.13 is released without it, nor is it released before 0.13 has it
git checkout -q 0.12; at 0.12.10 fix
series 0.12 0.12.10 "refused: *v0.13.0, lacks *"
series 0.13 0.13.1 "refused: *the branch 0.12 has commits that this one lacks*0.12.10 fix*"
merge 0.13 0.12; at 0.13.1 release
series 0.13 0.13.1 current
series 0.12 0.12.10 "refused: *v0.13.0, lacks *"
git tag v0.13.1; git checkout -q main; git merge -q --ff-only 0.13
series 0.12 0.12.10 older
# a commit on no branch of its series, a series without a branch, and the first release of the next one
git checkout -q -b aside v0.12.9; at 0.12.11 aside
series aside 0.12.11 "refused: *is not on the branch 0.12*"
series v0.12.9 0.11.9 "refused: *there is no branch 0.11*"
git checkout -q -b 0.14 0.13; at 0.14.0 release
series 0.14 0.14.0 current

[ $fail = 0 ] && echo "ok   green: $n checks: a record is reused for the same inputs only, and a change runs what it can affect"
exit $fail
