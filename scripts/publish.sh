#!/bin/sh
# Signs and publishes a release that a run of release.yml made (docs/site/tooling/releases.md, "Publishing").
#
#   sh scripts/publish.sh <version> <directory> [--dry-run]
#
# The directory is that run's artifact `release-assets`: assets/ and notes.md, from scripts/ship.sh. The workflow "Publish release"
# (.github/workflows/publish.yml) runs this, from a checkout of the commit that was built:
# 1. Checks the commit: VERSION says <version>, it is on origin/main or on the branch of an older series that gets a fix
#    (scripts/series.sh), and no other commit has the tag.
# 2. Checks the files: every line of SHA256SUMS matches its file, there is no file that it does not list (but itself and
#    QUALIFICATION.txt) and no signature yet, and RELEASE.toml is for this commit.
# 3. Checks that the secret key ($EIDER_RELEASE_KEY, a file) is the key of packages/eider/release.pub, then signs SHA256SUMS and
#    QUALIFICATION.txt with minisign in the legacy format that `eider` and install.sh read (`Ed`: Ed25519 over the file; the trusted
#    comment is `timestamp:<unix time>	file:<name>	release:eider <version>`), and verifies both with release.pub.
# 4. Installs the release with its own eider into a scratch EIDER_HOME (which checks the signature the way a user's eider does),
#    and runs a program with it when clang is there.
# 5. Unless --dry-run: tags v<version> (annotated), pushes the tag, and creates the GitHub release with every file. One of an older
#    series is not GitHub's "latest", so installers, `eider self update` and the website stay on the newest.
# Needs minisign 0.11 or newer, gh (GH_TOKEN with contents: write), sha256sum, git. EIDER_PUBLISH_REPO names another repository.
cd "$(dirname "$0")/.." || exit 1
die() { echo "publish: $*" >&2; exit 1; }
want= from= dry=
for a in "$@"; do
  case $a in
    --dry-run) dry=1 ;;
    -*) die "unknown option $a (--dry-run)" ;;
    *) if [ -z "$want" ]; then want=${a#v}; elif [ -z "$from" ]; then from=$a; else die "one version and one directory"; fi ;;
  esac
done
[ -n "$from" ] || { echo "usage: sh scripts/publish.sh <version> <directory> [--dry-run]" >&2; exit 2; }
case $want in *[!0-9.]*|"") die "\`$want\` is not a version (like 0.9.0)" ;; esac
[ -f "$from/notes.md" ] && [ -f "$from/assets/SHA256SUMS" ] || die "$from has no notes.md and assets/SHA256SUMS (the artifact release-assets of a run of release.yml)"
REPO=${EIDER_PUBLISH_REPO:-eider-lang/eider-lang}
key=${EIDER_RELEASE_KEY:-}
[ -n "$key" ] && [ -f "$key" ] || die "EIDER_RELEASE_KEY must name the secret key file"
command -v minisign >/dev/null || die "needs minisign"
pub=packages/eider/release.pub
line=$(sed -n 2p "$pub")
id=$(sed -n '1s/.*minisign public key //p' "$pub")
[ -n "$line" ] && [ -n "$id" ] || die "$pub is not a minisign public key file"

# ---- 1. the commit
V=$(tr -d ' \n' < VERSION)
[ "$V" = "$want" ] || die "VERSION in this checkout is $V, not $want"
head=$(git rev-parse HEAD)
kind=$(sh scripts/series.sh . "$head" "$V") || exit 1
[ "$kind" = older ] || git merge-base --is-ancestor "$head" origin/main || die "$head is not a commit of origin/main"
[ -z "$(git tag -l "v$V")" ] || [ "$(git rev-parse "v$V^{commit}")" = "$head" ] || die "v$V is the tag of another commit"

# ---- 2. the files
W=$(mktemp -d)
trap 'rm -rf "$W"' EXIT
A=$W/assets/v$V
mkdir -p "$W/assets" && cp -r "$from/assets" "$A" || die "cannot copy $from/assets"
ls "$A" | grep -q '\.minisig$' && die "the files have a signature already: $(ls "$A" | grep '\.minisig$' | tr '\n' ' ')"
(cd "$A" && sha256sum --check --strict --quiet SHA256SUMS) || die "a file does not match SHA256SUMS"
for f in $(ls "$A"); do
  case $f in SHA256SUMS|QUALIFICATION.txt) continue ;; esac
  grep -q "  $f\$" "$A/SHA256SUMS" || die "the release has a file SHA256SUMS does not list: $f"
done
grep -q "^commit = \"$head\"" "$A/RELEASE.toml" || die "RELEASE.toml is not for the commit $head"
grep -q "^release_key = \"$id\"" "$A/RELEASE.toml" || die "RELEASE.toml names another release key than $pub ($id)"
echo "publish: v$V: $(grep -c . "$A/SHA256SUMS") files match SHA256SUMS; commit $head"

# ---- 3. the key, the signatures
minisign -R -s "$key" -p "$W/key.pub" < /dev/null > /dev/null 2>&1 || die "cannot read the secret key (it must be an unencrypted minisign key)"
[ "$(sed -n 2p "$W/key.pub")" = "$line" ] || die "the secret key is not the key of $pub ($id)"
tab=$(printf '\t')
sign() { # sign <file name in $A>
  minisign -S -l -s "$key" -m "$A/$1" -x "$A/$1.minisig" \
    -t "timestamp:$(date +%s)${tab}file:$1${tab}release:eider $V" \
    -c "signature from the Eider release key $id" < /dev/null > /dev/null || die "signing $1 failed"
  minisign -V -q -p "$pub" -m "$A/$1" -x "$A/$1.minisig" || die "the signature of $1 does not verify with $pub"
  # legacy `Ed` (Ed25519 over the file), not the prehashed `ED` that eider and install.sh refuse
  case $(sed -n 2p "$A/$1.minisig") in RW*) ;; *) die "minisign wrote a prehashed signature for $1: it needs -l (minisign 0.11 or newer)" ;; esac
  echo "publish: signed $1 ($1.minisig, key $id)"
}
sign SHA256SUMS
sign QUALIFICATION.txt

# ---- 4. install the release with its own eider
arch=$(uname -m); case $arch in amd64) arch=x86_64 ;; arm64) arch=aarch64 ;; esac
eider=$A/eider-$V-linux-$arch
if [ -f "$eider" ]; then
  chmod +x "$eider"
  EIDER_HOME=$W/home EIDER_RELEASES=file://$W/assets "$eider" toolchain install "$V" || die "the release's eider could not install the signed release"
  echo "publish: the release's own eider checked the signature and installed $V"
  if command -v clang >/dev/null; then
    printf 'fn main() uses io {\n    print("published")\n}\n' > "$W/p.ei"
    got=$(cd "$W" && env -u EIDER_TOOLCHAIN -u EIDER_ROOT EIDER_HOME=$W/home EIDER_CACHE=off "$eider" run p.ei 2>&1) || true
    [ "$got" = published ] || die "the installed release did not run a program: $got"
    echo "publish: the installed release ran a program"
  fi
else
  die "the release has no eider for linux-$arch: the signature cannot be checked the way a user's eider checks it"
fi

# ---- 5. tag, publish
if [ -n "$dry" ]; then echo "publish: dry run: v$V ($kind series) is not tagged and not published"; exit 0; fi
# what an earlier run left: a published release stays as it is, and a draft of this workflow is an upload that stopped half way
case $(gh release view "v$V" --repo "$REPO" --json isDraft,author --jq '"\(.isDraft) \(.author.login)"' 2>/dev/null) in
  "") ;;
  "false "*) echo "publish: v$V is out already"; exit 0 ;;
  "true github-actions[bot]" | "true github-actions")
    echo "publish: removing the unfinished draft of v$V"
    gh release delete "v$V" --repo "$REPO" --yes || die "could not delete the unfinished draft of v$V" ;;
  *) die "somebody made a draft of v$V by hand: publish or delete it first" ;;
esac
[ -n "$(git tag -l "v$V")" ] || git tag -a "v$V" "$head" -m "Eider $V" || die "git tag failed"
git push -q origin "v$V" || die "git push origin v$V failed"
# (gh uploads the files to a draft, and publishes that when all are there)
latest=; [ "$kind" = older ] && latest=--latest=false
gh release create "v$V" --repo "$REPO" $latest --verify-tag --title "Eider $V" --notes-file "$from/notes.md" "$A"/* || die "gh release create failed: the tag v$V is there; run this again"
echo "publish: released v$V on $REPO ($(ls "$A" | grep -c .) files), signed with $id"
