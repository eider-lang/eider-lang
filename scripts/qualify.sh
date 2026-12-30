#!/bin/sh
# Qualification: proofs and memory safety, run apart from a release (docs/site/tooling/releases.md,
# "Release tests and qualification").
#
#   scripts/qualify.sh                  all of it
#   scripts/qualify.sh part <unit>...   only these, for a machine that does a share of the work (.github/workflows/linux.yml): legs of
#                                       verify.sh, `selfhost`, `clang-<N>`. What passes leaves its record in target/green; with the
#                                       records of every share there, scripts/qualify.sh has little left to run. Exit 1 when
#                                       something failed or was skipped
#
# Runs verify.sh in its qualify scope, selfhost.sh (with its leak check) and the full clang matrix,
# then writes target/qualification/<commit>.txt: the state tested (commits and toolchain,
# scripts/verify-stamp.sh), every ok/FAIL/skip line, and the result:
#   qualified     everything ran and passed
#   incomplete    nothing failed, but something was skipped (exit 2)
#   failed        something failed (exit 1)
# What already passed with the same inputs is not run again (scripts/green.sh): its ok lines are in the
# record with a `reused` line that says where they come from. VERIFY_ALL=1 runs everything.
# The tree must be clean.
cd "$(dirname "$0")/.." || exit 1
export VERIFY_SCOPE=qualify EIDER_SANITIZERS=1
# ---- the units that are not legs of verify.sh; each prints its ok or FAIL line
selfhost() { # log
  key=$(sh scripts/green.sh key selfhost)
  sh scripts/green.sh show "$key" > "$1" && return 0
  if sh scripts/selfhost.sh > "$1" 2>&1 && grep -q SELF-HOSTED "$1"; then
    echo "ok   selfhost (SELF-HOSTED)" | tee -a "$1" | sh scripts/green.sh write "$key" selfhost
  else echo "FAIL selfhost" >> "$1"; return 1; fi
}
if [ "$1" = part ]; then
  shift; legs= versions= self= bad=0
  for u in "$@"; do case $u in selfhost) self=1 ;; clang-*) versions="$versions ${u#clang-}" ;; *) legs="$legs $u" ;; esac; done
  mkdir -p target/part; rm -f target/part/*
  # the legs first: selfhost and clang-22 reuse what `compiler` tested
  if [ -n "$legs" ]; then
    VERIFY_ONLY=${legs# } sh scripts/verify.sh > target/part/verify.log 2>&1 || bad=1
    tail -1 target/part/verify.log | grep -qx "ALL GREEN" || bad=1
    cat target/part/verify.log
  fi
  if [ -n "$self" ]; then selfhost target/part/selfhost.log || bad=1; cat target/part/selfhost.log; fi
  # shellcheck disable=SC2086
  if [ -n "$versions" ]; then
    sh scripts/clang-matrix.sh $versions > target/part/matrix.log 2>&1 || bad=1
    ! grep -q '^skip' target/part/matrix.log || bad=1
    cat target/part/matrix.log
  fi
  [ $bad = 0 ] && echo "qualify: passed: $*" || echo "qualify: NOT passed: $*"
  exit $bad
fi
[ $# = 0 ] || { sed -n '2,/^[^#]/s/^# \{0,1\}//p' "$0"; exit 2; }
state=$(sh scripts/verify-stamp.sh key) || { echo "qualify: the tree is not clean: commit or remove first" >&2; exit 1; }
commit=$(git rev-parse HEAD)
out=target/qualification
mkdir -p $out
rc=0
echo "qualify: sh scripts/verify.sh (qualify scope)"
sh scripts/verify.sh > $out/verify.log 2>&1 || rc=1
tail -1 $out/verify.log | grep -q "^ALL GREEN" || rc=1
echo "qualify: sh scripts/selfhost.sh"
selfhost $out/selfhost.log || rc=1
echo "qualify: sh scripts/clang-matrix.sh"
sh scripts/clang-matrix.sh > $out/matrix.log 2>&1
mrc=$?
[ $mrc = 0 ] || [ $mrc = 2 ] || rc=1
results=$(cat $out/verify.log $out/matrix.log | grep -E "^(ok|FAIL|skip|reused)"; grep -E "^(ok   selfhost|FAIL|reused)" $out/selfhost.log)
if [ $rc != 0 ] || echo "$results" | grep -q "^FAIL"; then result=failed; rc=1
elif echo "$results" | grep -q "^skip"; then result=incomplete; rc=2
else result=qualified
fi
{ echo "result: $result"; echo; echo "$state"; echo; echo "$results"; } > $out/$commit.txt
echo "qualify: $result ($out/$commit.txt)"
exit $rc
