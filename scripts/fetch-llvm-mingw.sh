#!/bin/sh
# LLVM-MinGW, the C compiler Eider uses on Windows, at the release this checkout is tested with: downloaded from its GitHub
# releases, checked against the pinned SHA-256 and unpacked into <directory>.
#   sh scripts/fetch-llvm-mingw.sh <directory>        (then put <directory>/bin on PATH)
set -eu
pinned() { sed -n "s/^const $1: str = \"\(.*\)\"\$/\1/p" "$(dirname "$0")/../packages/eider/clang.ei"; }   # (also what `eider` installs)
release=$(pinned MINGW) sha256=$(pinned MINGW_SHA256)
name=llvm-mingw-$release-ucrt-x86_64
[ $# = 1 ] || { sed -n '2,4s/^# \{0,1\}//p' "$0"; exit 2; }
[ ! -e "$1" ] || { echo "fetch-llvm-mingw: $1 exists" >&2; exit 1; }
w=$(mktemp -d); trap 'rm -rf "$w"' EXIT
curl -fsSL --retry 5 --retry-all-errors -o "$w/m.zip" "https://github.com/mstorsjo/llvm-mingw/releases/download/$release/$name.zip"
got=$(sha256sum "$w/m.zip" | cut -d' ' -f1)
[ "$got" = $sha256 ] || { echo "fetch-llvm-mingw: $name.zip has SHA-256 $got, not $sha256" >&2; exit 1; }
"$SYSTEMROOT/System32/tar.exe" -xf "$(cygpath -w "$w/m.zip")" -C "$(cygpath -w "$w")"   # Git's tar reads no zip
mkdir -p "$(dirname "$1")"
mv "$w/$name" "$1"
"$1/bin/clang" --version | head -1
