#!/bin/sh
# Install a release's files on this machine as a user does, into a scratch EIDER_HOME: install.sh (on Windows install.ps1), `eider toolchain install`, a
# program built and run, `eider self update`; and see changed files refused. The files are signed with a key made here.
# All of it from a directory, and the downloads also from a stand-in for GitHub's API (tests/eider/fake_github.py; needs python3).
#   sh scripts/test-install.sh <directory with eider-<version>-<target>.tar.gz and eider-<version>-<target>>
cd "$(dirname "$0")/.." || exit 1
die() { echo "FAIL install: $*" >&2; exit 1; }
[ -d "${1:-}" ] || { echo "usage: sh scripts/test-install.sh <directory>" >&2; exit 2; }
V=$(tr -d ' \r\n' < VERSION)
sums() { if command -v sha256sum > /dev/null; then sha256sum "$@"; else shasum -a 256 "$@"; fi; }
sh scripts/eider --build-only || die "target/eider-sign does not build"
T=$(mktemp -d); srv=; trap '[ -z "$srv" ] || kill $srv 2>/dev/null; rm -rf "$T"' EXIT
x=
case $(uname -s) in MINGW*|MSYS*) x=.exe T=$(cygpath -ml "$T") ;; esac
R=$T/releases/v$V
mkdir -p "$R"
cp "$1/eider-$V-"* "$R/"
tab=$(printf '\t')
seal() { (cd "$R" && sums eider-*) > "$T/s" && mv "$T/s" "$R/SHA256SUMS" && "target/eider-sign$x" sign "$T/key" "$R/SHA256SUMS" "timestamp:1${tab}file:SHA256SUMS${tab}release:eider $V" > /dev/null || die "signing"; }
"target/eider-sign$x" keygen "$T/key" "$T/key.pub" > /dev/null || die "keygen"
seal
unset EIDER_TOOLCHAIN EIDER_ROOT EIDER_AUTO_INSTALL
url=file://$T/releases   # (on Windows $T is C:/...)
export EIDER_HOME="$T/home" EIDER_RELEASES="$url" EIDER_RELEASE_PUBKEY="$T/key.pub" EIDER_CACHE=off
# installer [--toolchain] [--version V]: the one for this system, with nobody there to answer
installer() {
  if [ -z "$x" ]; then sh install.sh "$@" < /dev/null; return; fi
  for a in "$@"; do shift; case $a in --toolchain) a=-Toolchain ;; --version) a=-Version ;; esac; set -- "$@" "$a"; done
  powershell -NoProfile -NonInteractive -ExecutionPolicy Bypass -File install.ps1 "$@" < /dev/null
}
has() { case $2 in *"$3"*) echo "ok   install: $1" ;; *) die "$1: no \`$3\` in: $2" ;; esac; }

# On Windows as a user has it: without the LLVM-MinGW that the tests use, so that eider gets its own (#371)
if [ -n "$x" ]; then
  P=; IFS=:; for d in $PATH; do [ -x "$d/clang.exe" ] && ! "$d/clang.exe" --version | grep -q windows-msvc || P=$P:$d; done; unset IFS
  PATH=${P#:}; unset CC
fi
out=$(installer --toolchain 2>&1) || die "the installer: $out"
has "the installer" "$out" "signature checked with"
echo "     $(echo "$out" | grep 'signature checked with')"
has "the toolchain" "$out" "installed eider $V in"
E=$EIDER_HOME/bin/eider$x
printf 'fn main() uses io {\n    print("installed")\n}\n' > "$T/p.ei"
if [ -n "$x" ]; then
  has "the clang on Windows" "$out" "llvm-mingw/bin/clang.exe (checksum verified)"
  has "the clang is there already" "$("$E" toolchain clang 2>&1)" "programs are built with $EIDER_HOME/llvm-mingw"
fi
has "a program" "$(cd "$T" && "$E" run p.ei 2>&1)" installed
has "a new project" "$(cd "$T" && "$E" new hello --template cli 2>&1 && cd hello && "$E" test 2>&1 || echo "exit $?")" "ok"
has "upgrade" "$("$E" upgrade 2>&1)" "$V is the newest release"
has "self update" "$("$E" self update --force 2>&1)" "to $V (checksum and signature verified)"
has "and it still runs" "$("$E" --version 2>&1)" "eider $V"
[ -z "$x" ] || export EIDER_LLVM_CC="$EIDER_HOME/llvm-mingw/bin/clang.exe"   # (one download is enough: the next ones have another EIDER_HOME)
has "eider in a toolchain that mise unpacked" "$(cd "$T" && mkdir -p mise && cp -R "$EIDER_HOME/toolchains/$V" mise/eider && EIDER_HOME=$T/none mise/eider/bin/eider$x run p.ei 2>&1)" installed
has "upgrade there names mise" "$(EIDER_HOME=$T/none "$T/mise/eider/bin/eider$x" upgrade 2>&1)" "mise upgrade"
has "self update, again" "$("$E" self update --force 2>&1)" "to $V (checksum and signature verified)"

# from GitHub, as users do: install.sh and eider read the API's answer with this system's own tools
py=; for p in python3 python; do "$p" -I -c 'import http.server' 2> /dev/null && { py=$p; break; }; done
if [ -n "$py" ]; then
  "$py" -I tests/eider/fake_github.py "$T/releases" eider-lang/eider-lang no-token "$T/port" public & srv=$!
  i=0; while [ ! -f "$T/port" ] && [ $i -lt 300 ]; do sleep 0.1; i=$((i + 1)); done
  [ -f "$T/port" ] || die "the stand-in for GitHub did not start"
  gh_env() { (unset GITHUB_TOKEN; export GH_TOKEN=no-token EIDER_HOME="$T/gh" EIDER_RELEASES=github:eider-lang/eider-lang EIDER_GITHUB_API="http://127.0.0.1:$(cat "$T/port")"; "$@") 2>&1; }
  out=$(gh_env installer --toolchain) || die "the installer from GitHub: $out"
  has "the installer from GitHub" "$out" "signature checked with"
  has "the toolchain from GitHub" "$out" "installed eider $V in"
  has "the installer from GitHub, a version by name" "$(gh_env installer --version "$V")" "signature checked with"
  has "self update from GitHub" "$(gh_env "$T/gh/bin/eider$x" self update --force)" "to $V (checksum and signature verified)"
  kill $srv 2> /dev/null; wait $srv 2> /dev/null; srv=
elif [ -n "${CI:-}" ]; then die "no python3 for the stand-in for GitHub"
else echo "skip install: from GitHub (no python3)"; fi

# changed files
echo x >> "$R/SHA256SUMS"
out=$(EIDER_HOME=$T/h2 installer 2>&1) && die "the installer took a changed SHA256SUMS"
has "the installer refuses a changed SHA256SUMS" "$out" "refusing"
seal
for f in "$R"/eider-*; do printf x >> "$f"; done
out=$(EIDER_HOME=$T/h2 installer 2>&1) && die "the installer took a changed eider"
has "the installer refuses a changed eider" "$out" "refusing"
out=$("$E" toolchain install "$V" --force 2>&1) && die "eider took a changed archive"
has "eider refuses a changed archive" "$out" "SHA-256"
[ ! -e "$T/h2/bin/eider$x" ] || die "a refused eider was installed"
