#!/bin/sh
# The previous Eider release, whose eiderc builds this checkout's compiler (seed/README.md, "The bootstrap").
# seed/previous.txt names it: its version, and the SHA-256 of its archive for each system.
#
#   sh scripts/previous.sh fetch [archive]   put its eiderc at target/previous/eiderc: downloaded from its GitHub release (or
#                                            taken from <archive>) and unpacked only when the SHA-256 is the one in the file.
#                                            Nothing to do when it is there already
#   sh scripts/previous.sh path              print where it is; exit 1 when it was not fetched, or is not the file's version
#   sh scripts/previous.sh pin <version>     write seed/previous.txt for a published release, from its SHA256SUMS, whose
#                                            signature is checked with packages/eider/release.pub (needs minisign)
#   sh scripts/previous.sh tree <directory>  a copy of core/, std/ and compiler/ that an older compiler accepts: without the
#                                            `eider = "X.Y"` lines, which it refuses after a minor or major bump (E0811)
set -eu
cd "$(dirname "$0")/.."
pin=seed/previous.txt; d=target/previous
releases=https://github.com/eider-lang/eider-lang/releases/download
die() { echo "previous: $1" >&2; exit 1; }
sha() { if command -v sha256sum >/dev/null 2>&1; then sha256sum "$1"; else shasum -a 256 "$1"; fi | cut -d' ' -f1; }
value() { sed -n "s/^$1 \([^ ]*\)\$/\1/p" $pin; }
exe=
case $(uname -s) in
  Linux) os=linux ;;
  Darwin) os=macos ;;
  MINGW* | MSYS* | CYGWIN*) os=windows exe=.exe ;;
  *) os=$(uname -s) ;;
esac
case $(uname -m) in arm64 | aarch64) cpu=aarch64 ;; x86_64 | amd64) cpu=x86_64 ;; *) cpu=$(uname -m) ;; esac
t=$os-$cpu
have() { [ -x "$d/eiderc$exe" ] && [ "$(cat $d/is 2>/dev/null)" = "$(value version) $(value $t)" ]; }
case ${1:-} in
fetch)
  ! have || exit 0
  v=$(value version); want=$(value $t)
  [ -n "$v" ] && [ -n "$want" ] || die "$pin has no release for $t"
  name=eider-$v-$t
  mkdir -p target; w=$(mktemp -d target/previous.XXXXXX); trap 'rm -rf "$w"' EXIT
  a=${2:-}
  [ -n "$a" ] || { a=$w/a.tar.gz; curl -fsSL --retry 5 --retry-all-errors -o "$a" "$releases/v$v/$name.tar.gz" || die "cannot download $name.tar.gz"; }
  got=$(sha "$a")
  [ "$got" = "$want" ] || die "$name.tar.gz has SHA-256 $got, not $want ($pin)"
  mkdir "$w/new"
  gzip -dc "$a" | (cd "$w/new" && tar -xf - "$name/bin/eiderc$exe")
  mv "$w/new/$name/bin/eiderc$exe" "$w/new/eiderc$exe"; rm -rf "$w/new/$name"
  echo "$v $want" > "$w/new/is"
  rm -rf $d; mv "$w/new" $d
  echo "previous: eiderc $v for $t" >&2 ;;
path) have || exit 1; echo "$(pwd)/$d/eiderc$exe" ;;
pin)
  command -v minisign >/dev/null 2>&1 || die "pin needs minisign, to check the release's signature"
  v=${2:?a version}; w=$(mktemp -d); trap 'rm -rf "$w"' EXIT
  for f in SHA256SUMS SHA256SUMS.minisig; do curl -fsSL --retry 5 --retry-all-errors -o "$w/$f" "$releases/v$v/$f" || die "cannot download $f of $v"; done
  minisign -Vqm "$w/SHA256SUMS" -p packages/eider/release.pub || die "SHA256SUMS of $v is not signed with packages/eider/release.pub"
  {
    echo "# The Eider release that builds this checkout's compiler, and the SHA-256 of its archives: scripts/previous.sh pin <version>"
    echo "version $v"
    sed -n "s/^\([0-9a-f]\{64\}\)  eider-$v-\([a-z0-9_-]*\)\.tar\.gz\$/\2 \1/p" "$w/SHA256SUMS"
  } > "$w/pin"
  for s in linux-x86_64 linux-aarch64 macos-aarch64 windows-x86_64; do grep -q "^$s [0-9a-f]*\$" "$w/pin" || die "SHA256SUMS of $v names no archive for $s"; done
  cp "$w/pin" $pin; cat $pin ;;
tree)
  o=${2:?a directory}; mkdir -p "$o"
  tar -cf - --exclude=compiler/tests core std compiler | (cd "$o" && tar -xf -)
  for p in core std compiler; do sed '/^eider = /d' $p/eider.toml > "$o/$p/eider.toml"; done
  # 0.13 and before say `pub` where 0.14 says nothing (#393). Goes away when the previous release is 0.14.
  find "$o" -name '*.ei' | while IFS= read -r f; do
    sed -E -e '/^(@\[[^]]*\] )*((private|internal) )?type /s/([{,] *)(private|internal) ([a-z_]+: )/\1\3/g' \
      -e '/^((@\[[^]]*\] )*)(fn|type|const|trait|unsafe fn|extern|gen fn|attr) /{s//\1pub \3 /;b' -e '}' \
      -e 's/^((@\[[^]]*\] )*)private (fn|type|const|trait|unsafe|extern|gen|attr) /\1\3 /' \
      -e 's/^((@\[[^]]*\] )*)internal (fn|type|const|trait|unsafe|extern|gen|attr) /\1pub(pkg) \3 /' \
      -e 's/^(    (@\[[^]]*\] )*)const /\1pub const /' -e 's/^(    (@\[[^]]*\] )*)private const /\1const /' \
      -e 's/^(    (@\[[^]]*\] )*)(private|internal) ((unsafe )?fn |[a-z_]+: )/\1\4/' \
      "$f" > "$f.old" && mv "$f.old" "$f"
  done ;;
*) sed -n '2,/^[^#]/s/^# \{0,1\}//p' "$0"; exit 2 ;;
esac
