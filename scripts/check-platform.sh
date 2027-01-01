#!/bin/sh
# Qualification on macOS and Windows (docs/site/tooling/releases.md, "Qualification on macOS and Windows"): the suites
# of scripts/verify.sh and scripts/qualify.sh that make sense there, run by .github/workflows/release.yml.
#
#   scripts/check-platform.sh <group> [<directory>]   safety | core | programs | compiler (on Windows compiler-1 to -4): run it; the record goes into <directory>
#                                                     (default target/platform) as <target>.<group>.txt, all output as .log;
#                                                     on macOS the group is named with the system's version: macos-aarch64.15-safety.txt
#   scripts/check-platform.sh part <part>             one part of a group, its output as it comes
#   scripts/check-platform.sh accept <directory> <target>...   every group of each target has a record for this commit that
#                                                     says qualified; prints the records (scripts/ship.sh)
#
# A record is `result: qualified` or `result: failed`, the commit, the system and its tools, and every ok, FAIL and skip line.
# Every FAIL and every skip must be in scripts/platform-known.txt, with its reason, so what is new stands out and a check that
# silently did not run (a sanitizer, say) is not a pass. A group goes on after a failure: one run shows all there is.
# A part that passed on this system with the same inputs is not run again (scripts/green.sh; VERIFY_ALL=1 runs it): its lines are in the
# record with a `reused` line. The known failures and skips count as passed there too, and their list is an input like any other file.
cd "$(dirname "$0")/.." || exit 1
root=$(pwd)
# the groups a target must have records of. The compiler's tests take 24 minutes on GitHub's Windows machines, so there they are four
# groups: three with the parts named here, and the last with every other part of scripts/test-compiler.sh, so none can be forgotten
# a release needs macOS 15. 27 is tested too (.github/workflows/macos-27.yml), but holds up no release: GitHub has few machines with it
macos_versions="15"
groups_of() {
  case $1 in
    windows-*) echo "safety core programs compiler-1 compiler-2 compiler-3 compiler-4" ;;
    macos-*) for v in $macos_versions; do for g in safety core programs compiler; do echo "$v-$g"; done; done ;;
    *) echo "safety core programs compiler" ;;
  esac
}
C1="run" C2="check export multi profile" C3="manifest cache usage"
parts_of() {
  case $1 in
    safety) echo "compile-fail safety" ;;   # memory safety, with the sanitizers there are
    core) echo "core core-again" ;;        # the C code under it, the same way
    programs) echo "build std export objc$([ $os = linux ] || echo " install")" ;;   # (Linux: scripts/release-env/job.sh, `package`)
    compiler) echo "compiler pkg" ;;
    compiler-2) echo "compiler-2 pkg" ;;   # the shortest of the four
    compiler-[134]) echo "$1" ;;
    *) return 1 ;;
  esac
}
case $(uname -s) in
  Darwin) os=macos ;;
  MINGW* | MSYS*) os=windows; root=$(cygpath -m "$root") ;;
  *) os=linux ;;
esac
case $(uname -m) in arm64 | aarch64) arch=aarch64 ;; *) arch=x86_64 ;; esac
target=$os-$arch
clean() { tr -d '\r' | sed "s|$root/||g"; }

if [ "$1" = accept ]; then
  dir=$2; shift 2; bad=0; commit=$(git rev-parse HEAD)
  for t in "$@"; do for g in $(groups_of "$t"); do
    f=$dir/$t.$g.txt
    if [ ! -f "$f" ]; then echo "no qualification record $t.$g.txt in $dir" >&2; bad=1; continue; fi
    [ "$(sed -n 1p "$f")" = "result: qualified" ] || { echo "$t.$g.txt says \`$(sed -n 1p "$f")\`:" >&2; grep '^NEW' "$f" >&2; bad=1; continue; }
    [ "$(sed -n 's/^eider-lang //p' "$f")" = "$commit" ] || { echo "$t.$g.txt is for another commit" >&2; bad=1; continue; }
    [ "$(sed -n 's/^group //p' "$f")" = "$t $g" ] || { echo "$t.$g.txt is of another group" >&2; bad=1; continue; }
    echo; sed 1d "$f"
  done; done
  exit $bad
fi

T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
# macOS has no timeout(1), nproc(1) or sha256sum(1), and the suites use them
mkdir "$T/bin"
command -v timeout > /dev/null 2>&1 || { cp scripts/timeout.pl "$T/bin/timeout"; chmod +x "$T/bin/timeout"; }
command -v nproc > /dev/null 2>&1 || { printf '#!/bin/sh\nsysctl -n hw.ncpu\n' > "$T/bin/nproc"; chmod +x "$T/bin/nproc"; }
command -v sha256sum > /dev/null 2>&1 || { printf '#!/bin/sh\nexec shasum -a 256 "$@"\n' > "$T/bin/sha256sum"; chmod +x "$T/bin/sha256sum"; }
PATH=$PATH:$T/bin; export PATH
if [ $os = windows ]; then CC=${CC:-clang}; MSYS=winsymlinks:nativestrict; export CC MSYS; fi   # (`ln -s` makes links there, not copies)

if [ "$1" = --one ]; then # a test of tests/std, as tests/std/run.sh does it
  f=$2 in=${2%.ei}.in
  [ -f "$in" ] || in=/dev/null
  if [ $os != linux ]; then
    why=
    case ${f##*/} in
      child_spawn.ei|proc_spec.ei) [ $os != windows ] || why='a test with a shell, groups and sessions' ;;
      namespace.ei|netlink.ei) why='an interface of Linux' ;;
      term.ei) [ $os != windows ] || why='a test with a shell and stty' ;;
      net_fds.ei) [ $os != windows ] || why='Windows does not pass open files over a socket' ;;
      tasks.ei) why='4,000 tasks at once, which are threads here, and too many (#179)' ;;
    esac
    [ -n "$why" ] && { echo "skip $f: $why"; exit 0; }
  fi
  got=$(EIDER_STD_TEST=set timeout 180 scripts/ei run "$f" < "$in" 2>&1; echo "exit $?")
  got=$(printf '%s\n' "$got" | tr -d '\r')
  # X.windows.out: what is right there where the system differs (core/ABI.md, "Windows")
  want=${f%.ei}.out; [ -f "${f%.ei}.$os.out" ] && want=${f%.ei}.$os.out
  if [ "$got" = "$(cat "$want")" ]; then echo "ok   $f"
  else { echo "FAIL $f"; printf '%s\n' "$got" | diff "$want" - | cut -c1-300 | head -25; }; fi
  exit 0
fi

part() {
  case $1 in
    compile-fail) # one line per suite: its count, or what failed
      out=$(scripts/ei test --compile-fail tests/checks 2>&1); rc=$?
      last=$(printf '%s\n' "$out" | grep ' passed, ' | tail -1 | tr -d '\r')
      if [ $rc = 0 ] && printf '%s' "$last" | grep -q ' 0 failed'; then echo "ok   compile-fail: $last"
      else echo "FAIL compile-fail: $last"; printf '%s\n' "$out" | grep -v '^  ok' | head -30; return 1; fi ;;
    safety) sh tests/safety/run.sh ;;
    core) sh tests/core/run.sh ;;
    core-again) # the core's system calls, 30 times: races between threads and signals
      ${CC:-cc} -O2 -o "$T/os_test" tests/core/os_test.c core/eider_core.c -pthread || { echo "FAIL core os, 30 times: build"; return 1; }
      bad=0; for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25 26 27 28 29 30; do
        "$T/os_test" > "$T/os.log" 2>&1 || { bad=$((bad + 1)); [ $bad -gt 2 ] || tail -5 "$T/os.log" | sed "s/^/  /"; }; done
      if [ $bad = 0 ]; then echo "ok   core os, 30 times"; else echo "FAIL core os, 30 times: $bad failed"; return 1; fi ;;
    build) # an optimized program
      printf 'fn main() uses io { print("built") }\n' > "$T/p.ei"
      if scripts/ei build "$T/p.ei" -o "$T/p" && [ "$("$T/p" | tr -d '\r')" = built ]; then echo "ok   build"; else echo "FAIL build"; return 1; fi ;;
    std)
      scripts/ei --help > /dev/null 2>&1
      printf '%s\n' tests/std/*.ei | xargs -P 2 -I{} sh -c 'o=$(sh scripts/check-platform.sh --one "$1"); printf "%s\n" "$o"' sh {} | tee "$T/std"
      ! grep -q '^FAIL' "$T/std" ;;
    export) sh tests/export/run.sh && echo "ok   export" || { echo "FAIL export"; return 1; } ;;
    objc) # a library with tasks, in a program whose main is Objective-C (eider-alloy#4)
      [ $os = macos ] || return 0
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
      then echo "ok   objc"; else echo "FAIL objc"; cat "$T/app.h"; return 1; fi ;;
    install) # the release's package, made here and installed as a user does it. It stays in target/release/native for the release
      sh scripts/release-native.sh || { echo "FAIL install: the package"; return 1; }
      sh scripts/test-install.sh target/release/native ;;
    compiler) TC_NO_STD=1 sh scripts/test-compiler.sh --times ;;   # tests/run too; tests/std is the part std
    compiler-1) TC_NO_STD=1 sh scripts/test-compiler.sh --times --only "$C1" ;;
    compiler-2) TC_NO_STD=1 sh scripts/test-compiler.sh --times --only "$C2" ;;
    compiler-3) TC_NO_STD=1 sh scripts/test-compiler.sh --times --only "$C3" ;;
    compiler-4) TC_NO_STD=1 sh scripts/test-compiler.sh --times --except "$C1 $C2 $C3" ;;
    pkg) sh tests/pkg/run.sh ;;
    *) echo "FAIL no part $1"; return 2 ;;
  esac
}

if [ "$1" = part ]; then part "$2"; exit; fi
parts=$(parts_of "$1") || { sed -n '2,/^[^#]/s/^# \{0,1\}//p' "$0"; exit 2; }
group=$1 dir=${2:-target/platform}
[ $os = macos ] && group=$(sw_vers -productVersion | cut -d. -f1)-$group
mkdir -p "$dir"
rec=$dir/$target.$group.txt; rm -f "$rec" "$dir/$target.$group.log"
[ -z "$(git status --porcelain)" ] || { echo "the tree is not clean: a record is for a commit" >&2; exit 1; }
commit=$(git rev-parse HEAD)
: > "$T/lines"; : > "$T/new"
for p in $parts; do
  echo "== $p"
  s=$(date +%s)
  k=$(sh scripts/green.sh key "platform-$p")
  # (`install` always runs: the release needs its package, and not only the record that it passed)
  if [ "$p" != install ] && sh scripts/green.sh show "$k" > "$T/out"; then echo 0 > "$T/rc"; cat "$T/out"; rm -f "$T/key.$p"
  else echo "$k" > "$T/key.$p"; { part "$p" 2>&1; echo $? > "$T/rc"; } | clean | tee "$T/out"; fi
  { echo "== $p"; cat "$T/out"; } >> "$dir/$target.$group.log"
  rc=$(cat "$T/rc"); n=$(grep -c '^ok ' "$T/out"); f=$(grep -c '^FAIL' "$T/out")
  grep -E '^(ok|FAIL|skip) ' "$T/out" > "$T/lines.$p"
  echo "part $p: $n ok, $f failed, $(grep -c '^skip ' "$T/out") skipped, exit $rc, $(($(date +%s) - s)) s" | tee -a "$T/parts"
  # a suite that ends early or says nothing has not passed
  [ "$rc" != 0 ] && [ "$f" = 0 ] && echo "FAIL $p: exit $rc without a failing check" >> "$T/lines.$p"
  [ "$n" = 0 ] && [ "$p" != objc ] && echo "FAIL $p: no check passed" >> "$T/lines.$p"
  cat "$T/lines.$p" >> "$T/lines"
  grep '^reused ' "$T/out" >> "$T/reused"
done
# what is not in the list of known differences
grep -E '^(FAIL|skip) ' "$T/lines" > "$T/differ"
while IFS= read -r line; do
  known=
  while IFS='|' read -r sys text why; do
    case $sys in '' | '#'*) continue ;; esac
    # shellcheck disable=SC2254
    case $target in $sys) ;; *) continue ;; esac
    # shellcheck disable=SC2254
    case $line in $text*) known=$why; break ;; esac
  done < scripts/platform-known.txt
  case $line in
    'FAIL safety'* | 'FAIL compile-fail'* | 'FAIL crossing'*) known= ;;   # memory safety: never waived
    FAIL*) case $known in *'#'[0-9]*) ;; *) known= ;; esac ;;             # any other failure needs its issue
  esac
  if [ -n "$known" ]; then echo "known: $line   ($known)"; else echo "NEW   $line" | tee -a "$T/new"; fi
done < "$T/differ" > "$T/judged"
result=qualified; [ -s "$T/new" ] && result=failed
for p in $parts; do
  [ -f "$T/key.$p" ] && [ "$p" != install ] || continue
  sed 's/^NEW   //' "$T/new" | grep -qxFf - "$T/lines.$p" || GREEN_JUDGED=1 sh scripts/green.sh write "$(cat "$T/key.$p")" "platform-$p" < "$T/lines.$p"
done
[ "$(git rev-parse HEAD)" = "$commit" ] || result=failed
{
  echo "result: $result"; echo
  echo "group $target $group"
  echo "eider-lang $commit"
  echo "system $(uname -srm)"
  echo "cc $(${CC:-cc} --version 2>/dev/null | head -1 | tr -d '\r')"
  echo "clang $(${EIDER_LLVM_CC:-clang} --version 2>/dev/null | head -1 | tr -d '\r')"
  cat "$T/parts"; echo
  cat "$T/judged"; grep '^ok ' "$T/lines"; cat "$T/reused" 2>/dev/null
} > "$rec"
echo; echo "== $target $group: $result"; cat "$T/parts" "$T/judged"
[ $result = qualified ]
