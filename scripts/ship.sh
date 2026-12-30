#!/bin/sh
# Makes a release's files, and publishes nothing (docs/site/tooling/releases.md). GitHub runs it: release.yml, the job `files`.
#
#   sh scripts/ship.sh <version> [--native=<directory>]
#
# 1. Qualification (scripts/qualify.sh: proofs and memory safety). A record for this very state (target/qualification/<commit>.txt:
#    the commit, the siblings, the toolchain) that says `result: qualified` is accepted as it is; otherwise qualify.sh runs, which
#    repeats nothing that passed on the same inputs. `failed` or `incomplete` stops here, with the lines that failed or were skipped.
# 2. scripts/release.sh: the release tests, then every file, to target/release/assets/v<version>, with the qualification record as
#    QUALIFICATION.txt, once the packages were installed here as a user does it (scripts/test-install.sh); and the release's notes, target/release/notes-<version>.md, from CHANGELOG.md.
# --native=<directory>: the macOS and Windows packages with their systems' records (no spaces in it).
# scripts/publish.sh signs and publishes what this made.
cd "$(dirname "$0")/.." || exit 1
die() { echo "ship: $*" >&2; exit 1; }
want= native=
for a in "$@"; do
  case $a in
    --native=?*) native=${a#*=} ;;
    -*) die "unknown option $a (--native=<directory>)" ;;
    *) [ -z "$want" ] || die "one version only"; want=$a ;;
  esac
done
[ -n "$want" ] || { echo "usage: sh scripts/ship.sh <version> [--native=<directory>]" >&2; exit 2; }
V=$(tr -d ' \n' < VERSION)
[ "$want" = "$V" ] || die "VERSION is $V, not $want (scripts/version.sh bump, then commit)"
[ -z "$(git status --porcelain)" ] || { git status --short | head -10 >&2; die "the tree is not clean: commit or remove these first"; }
commit=$(git rev-parse HEAD)
[ -z "$(git tag -l "v$V")" ] || [ "$(git rev-parse "v$V^{commit}")" = "$commit" ] || die "v$V is released already, from another commit (scripts/version.sh bump patch)"
grep -q "^## $V\$" CHANGELOG.md || die "CHANGELOG.md has no \`## $V\` section"
# the key that eider and the install scripts accept is the one the release is signed with (scripts/publish.sh)
line=$(sed -n 2p packages/eider/release.pub)
grep -q "PUBLIC_KEY: str = \"$line\"" packages/eider/release_key.ei && grep -q "^EIDER_PUBKEY=$line\$" install.sh && grep -q "^\\\$EiderPubkey = '$line'\$" install.ps1 ||
  die "packages/eider/release.pub is not the key in release_key.ei, install.sh and install.ps1 (sh scripts/release-key.sh --embed, then commit)"

rec=target/qualification/$commit.txt
# the state a record must be for: what qualify.sh writes under its result line
state=$(VERIFY_SCOPE=qualify EIDER_SANITIZERS=1 sh scripts/verify-stamp.sh key) || die "the tree is not clean"
why=
if [ ! -f "$rec" ]; then why="no record for this commit ($rec)"
elif [ "$(sed -n 1p "$rec")" != "result: qualified" ]; then why="the record says \`$(sed -n 1p "$rec")\`"
elif [ "$(awk 'NR > 2 && $0 == "" { exit } NR > 2' "$rec")" != "$state" ]; then why="the record is for another state (the siblings or the toolchain changed)"
fi
if [ -z "$why" ]; then
  echo "ship: qualification reused: $rec says qualified for this commit, the siblings and the toolchain"
else
  echo "ship: qualification not reused: $why"
  echo "ship: sh scripts/qualify.sh"
  sh scripts/qualify.sh
  rc=$?
  if [ $rc != 0 ]; then
    [ -f "$rec" ] && grep -E "^(FAIL|skip)" "$rec" | sed 's/^/ship:   /' >&2
    [ $rc = 2 ] && die "qualification is incomplete: the checks above were skipped (install what they need: scripts/release-env/)"
    die "qualification failed (the lines above; logs in target/qualification/)"
  fi
fi
# the macOS and Windows packages come with the qualification records of their systems, which join this one
if [ -n "$native" ]; then
  all=target/qualification/$commit.all.txt
  targets=$(for f in "$native"/*.toml; do basename "$f" .toml; done)
  # shellcheck disable=SC2086
  { cat "$rec" && sh scripts/check-platform.sh accept "$native" $targets; } > "$all" || die "the macOS and Windows packages are not qualified (above)"
  echo "ship: qualified on $(echo $targets) too"
  rec=$all
fi
EIDER_QUALIFICATION=$(pwd -P)/$rec
export EIDER_QUALIFICATION
sh scripts/release.sh ${native:+"--native=$native"} || die "scripts/release.sh failed"

A=target/release/assets/v$V
[ -f "$A/SHA256SUMS" ] || die "release.sh wrote no $A/SHA256SUMS"
grep -q "^verified = true" "$A/RELEASE.toml" && grep -q '^qualification = "qualified"' "$A/RELEASE.toml" || die "RELEASE.toml does not say verified and qualified"
# the Linux packages, installed as a user does it; the other systems did that with theirs (scripts/check-platform.sh, `install`)
sh scripts/test-install.sh "$A" > target/release/install.log 2>&1 || { cat target/release/install.log >&2; die "the packages do not install"; }
grep '^skip' target/release/install.log >&2 && die "a check of the installer was skipped"
{ cat "$rec"; echo; echo "installed on $(uname -srm)"; grep '^ok' target/release/install.log; } > "$A/QUALIFICATION.txt" || exit 1
notes=target/release/notes-$V.md
{ awk -v v="## $V" '$0 == v { on = 1; next } on && /^## / { exit } on' CHANGELOG.md
  echo; echo "**Qualified.** Besides its unit and functional tests, this commit passed qualification (proofs and memory-safety testing, \`scripts/qualify.sh\`): the record is QUALIFICATION.txt, signed with the release key (QUALIFICATION.txt.minisig)."
  echo; echo "Install: \`sh install.sh --toolchain\` on Linux and macOS, \`powershell -ExecutionPolicy Bypass -File install.ps1 -Toolchain\` on Windows. SHA256SUMS is signed with the Eider release key $(sed -n '1s/.*minisign public key //p' packages/eider/release.pub) (minisign; packages/eider/release.pub)."
} > "$notes"
echo "ship: v$V is made and tested: $A ($(ls "$A" | grep -c .) files), $notes"
