#!/bin/sh
# install.sh: install `eider`, the Eider command, on Linux and macOS, into ~/.eider/bin (docs/site/tooling/eider.md).
# On Windows: install.ps1, in PowerShell.
#
#   sh install.sh [--version <version>] [--toolchain | --toolchain-version <version>] [--modify-path] [--deps]
#
# First it looks for what Eider needs: clang from LLVM 17 or newer and a C library to link with, to build programs; git, to
# fetch packages; curl and something that checks signatures. What is missing it installs with the system's package manager
# (--deps), or offers to when a person is there to answer, or else says what to install.
#
# Then it downloads `eider-<version>-<target>` (x86_64 and aarch64; a Mac needs Apple silicon, 0.11.5 is the last version for Intel) from the latest release of eider-lang/eider-lang (or
# --version's), with SHA256SUMS and SHA256SUMS.minisig, and checks before installing:
#   1. SHA256SUMS.minisig is a minisign signature (legacy `Ed`: Ed25519 over the file) of
#      SHA256SUMS by the release key below, including its global signature over the trusted
#      comment, and the trusted comment names this release (`release:eider <version>`);
#   2. the binary's SHA-256 is the one SHA256SUMS lists.
# The signature is checked with OpenSSL 3 (`openssl pkeyutl -rawin`), else with minisign, else on macOS
# with the system's CryptoKit through `swift` (it comes with clang in Apple's command line tools).
# Anything that doesn't match stops the script, and nothing is installed.
#
#   --version V      a release other than the latest
#   --toolchain      then run `eider toolchain install` (the latest toolchain, as default)
#   --toolchain-version V   then run `eider toolchain install V` (V: MAJOR.MINOR.PATCH, or a
#                    MAJOR.MINOR series for its newest patch), to start on a toolchain other than
#                    the latest: the one a project's eider.toml `eider = "MAJOR.MINOR"` asks for
#   --modify-path    append the PATH line to ~/.profile (and ~/.bashrc, ~/.zshrc when they
#                    exist); without it the script only prints the line
#   --deps           install what is missing without asking; it is the only thing here that uses sudo
#
# No GitHub token is needed: the repository is public. One is used when there is one (GH_TOKEN,
# else GITHUB_TOKEN, else `gh auth token`): GitHub allows a machine without a token 60 requests
# an hour, and a private repository (EIDER_RELEASES) needs one. EIDER_HOME (default ~/.eider) is where eider goes;
# EIDER_RELEASES=file:///<dir> installs from a directory of releases (v<version>/...) instead
# of GitHub, and EIDER_RELEASE_PUBKEY overrides the key (both for testing).
set -eu

# The release key (minisign public key; scripts/release-key.sh writes this line).
EIDER_PUBKEY=RWRU4Lz87RI6U3ezc4ZsUqzalMDhVAQTTCRVYOZngxw1s7sv4LFrSTG4

die() { echo "install.sh: $*" >&2; exit 1; }
version=latest
toolchain=
tc_version=
modify_path=
deps=
while [ $# -gt 0 ]; do
  case $1 in
    --version) [ $# -ge 2 ] || die "--version needs a version"; version=${2#v}; shift 2 ;;
    --toolchain) toolchain=1; shift ;;
    --toolchain-version) [ $# -ge 2 ] || die "--toolchain-version needs a version"; toolchain=1; tc_version=${2#v}; shift 2 ;;
    --modify-path) modify_path=1; shift ;;
    --deps) deps=1; shift ;;
    -h|--help) sed -n '2,/^set -eu/p' "$0" | sed '$d; s/^# \{0,1\}//'; exit 0 ;;
    *) die "unknown option $1 (--version V, --toolchain, --toolchain-version V, --modify-path, --deps)" ;;
  esac
done

home=${EIDER_HOME:-$HOME/.eider}
releases=${EIDER_RELEASES:-github:eider-lang/eider-lang}
api=${EIDER_GITHUB_API:-https://api.github.com}
key=${EIDER_RELEASE_PUBKEY:-$EIDER_PUBKEY}
[ -f "$key" ] && key=$(sed -n 2p "$key")

known="Linux on x86_64 and aarch64, macOS on Apple silicon, Windows on x86_64"
case $(uname -s) in
  Linux) os=linux ;;
  Darwin) os=macos ;;
  MINGW*|MSYS*|CYGWIN*) die "on Windows, install with PowerShell:
  irm https://github.com/eider-lang/eider-lang/releases/latest/download/install.ps1 -OutFile install.ps1
  powershell -ExecutionPolicy Bypass -File install.ps1 -Toolchain" ;;
  *) die "there are no Eider releases for $(uname -s) yet ($known)" ;;
esac
case $(uname -m) in
  x86_64|amd64) target=$os-x86_64 ;;
  aarch64|arm64) target=$os-aarch64 ;;
  *) die "there are no Eider releases for $(uname -m) yet ($known)" ;;
esac
if [ $target = macos-x86_64 ]; then
  # a shell under Rosetta says x86_64 on Apple silicon too
  if [ "$(sysctl -n sysctl.proc_translated 2>/dev/null)" = 1 ]; then target=macos-aarch64
  elif [ "$version" = latest ]; then die "0.11.5 is the last version of Eider for Intel Macs. To install it:
  sh install.sh --version 0.11.5 --toolchain-version 0.11.5"; fi
fi
for t in base64 dd od; do command -v $t >/dev/null || die "needs $t"; done
if command -v sha256sum >/dev/null; then sha256() { sha256sum "$1"; }
elif command -v shasum >/dev/null; then sha256() { shasum -a 256 "$1"; }
else die "needs sha256sum or shasum"; fi

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
chmod 700 "$work"

# ---- what Eider needs
have() { command -v "$1" >/dev/null 2>&1; }
major() { "$1" --version 2>/dev/null | sed -n 's/.*version \([0-9][0-9]*\).*/\1/p' | head -1; }
modern() { m=$(major "$1"); [ -n "$m" ] && [ "$m" -ge 17 ]; }
# macOS's own openssl is LibreSSL, without -rawin: Homebrew's is beside it, not on PATH
find_openssl() {
  for o in openssl /opt/homebrew/opt/openssl@3/bin/openssl /usr/local/opt/openssl@3/bin/openssl; do
    if have $o && $o pkeyutl -help 2>&1 | grep -q -- -rawin; then echo $o; return; fi
  done
}
# look: sets `missing` (names: clang libc git curl openssl), `why` (a line for each) and `cc`, the clang to use
look() {
  missing= why= cc=${EIDER_LLVM_CC:-clang}
  need() { missing="$missing $1"; why="$why  $2
"; }
  # on a Mac without the command line tools clang and git are there, but only open a window that offers them
  if [ $os = macos ] && ! xcode-select -p >/dev/null 2>&1; then
    need clang "Apple's command line tools (clang and git), to build programs"
  else
    if [ -z "${EIDER_LLVM_CC:-}" ] && ! modern clang; then
      # a distribution's newer clang has its version in its name
      for n in 30 29 28 27 26 25 24 23 22 21 20 19 18 17; do if modern clang-$n; then cc=clang-$n; break; fi; done
    fi
    if ! modern "$cc"; then
      m=$(major "$cc")
      need clang "clang from LLVM 17 or newer, to build programs ($cc: ${m:+LLVM $m}${m:-not found})"
    elif ! { have "${CC:-cc}" && printf '#include <pthread.h>\n#include <stdio.h>\nint main(void) { return 0; }\n' > "$work/t.c" &&
             "${CC:-cc}" -pthread -o "$work/t" "$work/t.c" -lm && "$cc" -pthread -o "$work/t" "$work/t.c" -lm; } >/dev/null 2>&1; then
      need libc "a C compiler called cc and the C library's headers, to link programs"
    fi
    have git || need git "git, to fetch packages"
  fi
  have curl || need curl "curl, to download Eider and its packages"
  if [ -z "$(find_openssl)" ] && ! have minisign && [ $os != macos ]; then need openssl "OpenSSL 3, to check signatures"; fi
}
# install_command: sets `cmd`, what installs `missing` here (empty when this system's package manager is not known), and `note`
install_command() {
  cmd= note= pm=
  if [ $os = macos ]; then
    case $missing in
      *clang*) if xcode-select -p >/dev/null 2>&1; then note="Update Apple's command line tools (Software Update), or install Homebrew's clang (brew install llvm) and set EIDER_LLVM_CC to it."
               else cmd="xcode-select --install"; fi ;;
    esac
    return 0
  fi
  for p in apt-get dnf zypper pacman apk; do if have $p; then pm=$p; break; fi; done
  [ -n "$pm" ] || return 0
  sudo=
  if [ "$(id -u)" != 0 ]; then if have sudo; then sudo="sudo "; elif have doas; then sudo="doas "; fi; fi
  pkgs=
  for m in $missing; do
    case $m:$pm in
      clang:apt-get)
        # the plain package may be too old: take the newest with a version in its name, when the package lists are here
        c=$(apt-cache policy clang 2>/dev/null | sed -n 's/^ *Candidate: *\([0-9]*:\)\{0,1\}\([0-9][0-9]*\).*/\2/p')
        p=clang
        if [ -n "$c" ] && [ "$c" -lt 17 ]; then
          n=$(apt-cache search --names-only '^clang-[0-9]+$' | sed 's/^clang-\([0-9]*\) .*/\1/' | sort -n | tail -1)
          if [ -n "$n" ] && [ "$n" -ge 17 ]; then p="clang-$n gcc libc6-dev"
          else p=; note="This system's packages have only clang $c. Get a newer one from https://apt.llvm.org, then run this again."; fi
        fi
        pkgs="$pkgs $p" ;;
      clang:apk) pkgs="$pkgs clang gcc musl-dev" ;;
      clang:*) pkgs="$pkgs clang gcc" ;;
      libc:apt-get) pkgs="$pkgs gcc libc6-dev" ;;
      libc:apk) pkgs="$pkgs gcc musl-dev" ;;
      libc:pacman) pkgs="$pkgs gcc glibc" ;;
      libc:*) pkgs="$pkgs gcc glibc-devel" ;;
      curl:*) pkgs="$pkgs curl ca-certificates" ;;
      git:*) pkgs="$pkgs git ca-certificates" ;; # without the certificates git clones nothing over https
      *) pkgs="$pkgs $m" ;;
    esac
  done
  all=$pkgs pkgs=
  for p in $all; do case " $pkgs " in *" $p "*) ;; *) pkgs="${pkgs:+$pkgs }$p" ;; esac; done
  [ -n "$pkgs" ] || return 0
  case $pm in
    apt-get) cmd="${sudo}apt-get install -y --no-install-recommends $pkgs" ;;
    dnf) cmd="${sudo}dnf install -y --setopt=install_weak_deps=False $pkgs" ;;
    zypper) cmd="${sudo}zypper --non-interactive install --no-recommends $pkgs" ;;
    pacman) # the first time (a new container) there are no package lists; getting them goes with an upgrade on Arch
      if [ -e /var/lib/pacman/sync/core.db ]; then s=-S; else s=-Syu; fi
      cmd="${sudo}pacman $s --needed --noconfirm $pkgs" ;;
    apk) cmd="${sudo}apk add $pkgs" ;;
  esac
}
# without its package lists apt finds nothing (a new container), and with old ones it asks for files that are gone
apt_lists() { if [ "$pm" = apt-get ]; then ${sudo}apt-get update -q; fi; }
advice() { # advice: what to do about `missing`, for a person or a program that reads it
  if [ -n "$cmd" ]; then
    echo "  $([ "$pm" != apt-get ] || echo "${sudo}apt-get update && ")$cmd"
    [ $os != macos ] || echo "  (it opens a window; when that is done, run install.sh again)"
  elif [ -z "$note" ]; then echo "  (install these with your system's package manager)"; fi
  [ -z "$note" ] || echo "  $note"
}
look
if [ -n "$missing" ]; then
  install_command
  echo "install.sh: Eider needs programs that are not here:"
  printf '%s' "$why"
  go=$deps
  # a person can answer when there is a terminal, also when the script itself comes in through a pipe
  if [ -z "$go" ] && [ -n "$cmd" ] && [ -z "${CI:-}" ] && [ -t 1 ] && (: < /dev/tty) 2>/dev/null; then
    advice
    printf 'install.sh: run this now? [y/N] '
    read -r answer < /dev/tty || answer=
    case $answer in [yY]*) go=1 ;; esac
  fi
  if [ -n "$go" ]; then
    apt_lists || echo "install.sh: apt-get update failed" >&2
    install_command
    if [ -n "$cmd" ]; then
      echo "install.sh: $cmd"
      $cmd || echo "install.sh: that did not work (exit $?)" >&2
    fi
    look
    [ -z "$missing" ] || install_command
  fi
fi
case $missing:$releases in
  *curl*:github:*|*openssl*) { echo "install.sh: curl and OpenSSL 3 (or minisign) are needed to go on:"; advice; } >&2; exit 1 ;;
esac

# ---- the release's files: fetch <asset name> <dest>
case $releases in
  github:*)
    repo=${releases#github:}
    token=${GH_TOKEN:-${GITHUB_TOKEN:-}}
    if [ -z "$token" ] && command -v gh >/dev/null; then token=$(gh auth token 2>/dev/null || true); fi
    # the token, when there is one, goes to curl in a header file only this user can read, not
    # on its command line; without one the requests are anonymous (a public repository)
    printf 'X-GitHub-Api-Version: 2022-11-28\nUser-Agent: eider-install.sh\n' > "$work/headers"
    hint="set GH_TOKEN (or GITHUB_TOKEN), or log in with \`gh auth login\`"
    if [ -n "$token" ]; then printf 'Authorization: Bearer %s\n' "$token" >> "$work/headers"; fi
    denied() { # denied <code> <what>: GitHub's 403 and 429
      if [ -n "$token" ]; then die "GitHub answered $1 for $2: the token may not read $repo, or the API rate limit was reached"; fi
      die "GitHub answered $1 for $2: the rate limit for requests without a token was reached (60 an hour for one address); $hint"
    }
    # https only, unless EIDER_GITHUB_API itself is http (a local test server)
    proto="--proto =https"
    case $api in http:*) proto= ;; esac
    get() { # get <url> <accept> <out>: the HTTP status on stdout
      curl -sS -L $proto --retry 2 -H "@$work/headers" -H "Accept: $2" -o "$3" -w '%{http_code}' "$1"
    }
    if [ "$version" = latest ]; then url=$api/repos/$repo/releases/latest; else url=$api/repos/$repo/releases/tags/v$version; fi
    code=$(get "$url" application/vnd.github+json "$work/release.json") || die "curl failed for $url"
    case $code in
      200) ;;
      401) die "GitHub rejected the token (401): check GH_TOKEN, GITHUB_TOKEN or \`gh auth status\`" ;;
      403|429) denied "$code" "the release $version of $repo" ;;
      404) if [ -n "$token" ]; then die "no release $version in $repo, or the token cannot see it (404: for a private repository the token needs read access)"
           else die "no release $version in $repo (404); if the repository is private, $hint"; fi ;;
      *) die "GitHub answered $code for $url" ;;
    esac
    tag=$(tr ',' '\n' < "$work/release.json" | sed -n 's/^ *"tag_name": *"\([^"]*\)".*/\1/p' | head -1)
    # each asset's API URL and name: the "url" of an asset (…/releases/assets/<id>) comes
    # just before its "name"
    tr ',{}' '\n\n\n' < "$work/release.json" | sed -n -e 's/^ *"url": *"\([^"]*\)".*/url \1/p' -e 's/^ *"name": *"\([^"]*\)".*/name \1/p' |
      while read -r k s; do
        case $k:$s in url:*/releases/assets/*[!0-9]*) u= ;; url:*/releases/assets/[0-9]*) u=$s ;; url:*) u= ;; name:*) [ -z "$u" ] || echo "$s $u"; u= ;; esac
      done > "$work/assets"
    fetch() {
      u=$(while read -r n s; do [ "$n" != "$1" ] || echo "$s"; done < "$work/assets")
      [ -n "$u" ] || die "release $tag has no $1"
      code=$(get "$u" application/octet-stream "$2") || die "curl failed for $1"
      case $code in 200) ;; 403|429) denied "$code" "$1" ;; *) die "GitHub answered $code for $1" ;; esac
    }
    ;;
  file://*|/*|[A-Za-z]:/*)
    dir=${releases#file://}
    case $dir in /[A-Za-z]:/*) dir=${dir#/} ;; esac
    if [ "$version" = latest ]; then
      tag=$(ls "$dir" | grep -E '^v[0-9]+\.[0-9]+\.[0-9]+$' | sed 's/^v//' | sort -t. -k1,1n -k2,2n -k3,3n | tail -1)
      [ -n "$tag" ] || die "no releases in $dir"
      tag=v$tag
    else
      tag=v$version
    fi
    [ -d "$dir/$tag" ] || die "no release $tag in $dir"
    fetch() { [ -f "$dir/$tag/$1" ] || die "release $tag has no $1"; cp "$dir/$tag/$1" "$2"; }
    ;;
  *) die "EIDER_RELEASES: github:<owner>/<repo> or file:///<dir>" ;;
esac
v=${tag#v}
name=eider-$v-$target
echo "install.sh: eider $v for $target from $releases"
fetch SHA256SUMS "$work/SHA256SUMS"
fetch SHA256SUMS.minisig "$work/SHA256SUMS.minisig"

# ---- 1. the signature
b64() { printf '%s' "$1" | base64 -d 2>/dev/null; }
slice() { dd bs=1 skip="$2" count="$3" if="$1" 2>/dev/null; }
hexof() { od -An -tx1 -v "$1" | tr -d ' \n'; }
sig=$work/SHA256SUMS.minisig
[ "$(wc -l < "$sig" | tr -d ' ')" = 4 ] || die "SHA256SUMS.minisig is not minisign's four lines"
b64 "$key" > "$work/key.bin" || die "the release key is not base64"
b64 "$(sed -n 2p "$sig")" > "$work/sig.raw" || die "the signature is not base64"
b64 "$(sed -n 4p "$sig")" > "$work/global.bin" || die "the global signature is not base64"
[ "$(wc -c < "$work/key.bin" | tr -d ' ')" = 42 ] || die "the release key is not a minisign Ed25519 key"
[ "$(wc -c < "$work/sig.raw" | tr -d ' ')" = 74 ] || die "the signature line is not 74 bytes"
[ "$(wc -c < "$work/global.bin" | tr -d ' ')" = 64 ] || die "the global signature is not 64 bytes"
slice "$work/sig.raw" 0 2 > "$work/alg"
[ "$(cat "$work/alg")" = Ed ] || die "the signature's algorithm is not the legacy Ed (Ed25519 over the file)"
slice "$work/key.bin" 2 8 > "$work/kid"; slice "$work/sig.raw" 2 8 > "$work/sid"
[ "$(hexof "$work/kid")" = "$(hexof "$work/sid")" ] || die "SHA256SUMS was signed by another key than the release key"
slice "$work/key.bin" 10 32 > "$work/pk"
slice "$work/sig.raw" 10 64 > "$work/sig.bin"
trusted=$(sed -n 3p "$sig")
case $trusted in "trusted comment: "*) ;; *) die "the signature's third line is not a trusted comment" ;; esac
trusted=${trusted#trusted comment: }
{ cat "$work/sig.bin"; printf '%s' "$trusted"; } > "$work/global.msg"
verified=
openssl=$(find_openssl)
if [ -n "$openssl" ]; then
  # the raw key in an Ed25519 SubjectPublicKeyInfo (RFC 8410): 302a300506032b6570032100 || key
  { printf '\060\052\060\005\006\003\053\145\160\003\041\000'; cat "$work/pk"; } > "$work/pk.der"
  osslv() { $openssl pkeyutl -verify -pubin -keyform DER -inkey "$work/pk.der" -rawin -in "$1" -sigfile "$2" >/dev/null 2>&1; }
  osslv "$work/SHA256SUMS" "$work/sig.bin" || die "refusing: SHA256SUMS.minisig does not verify (SHA256SUMS was changed, or not signed by the release key)"
  osslv "$work/global.msg" "$work/global.bin" || die "refusing: the trusted comment's signature does not verify"
  verified=openssl
elif command -v minisign >/dev/null; then
  minisign -V -q -P "$key" -m "$work/SHA256SUMS" -x "$sig" || die "refusing: minisign rejects SHA256SUMS.minisig"
  verified=minisign
elif [ $os = macos ] && xcode-select -p >/dev/null 2>&1 && command -v swift >/dev/null; then
  cat > "$work/verify.swift" <<'EOF'
import CryptoKit
import Foundation
let a = CommandLine.arguments
func data(_ p: String) throws -> Data { try Data(contentsOf: URL(fileURLWithPath: p)) }
let key = try Curve25519.Signing.PublicKey(rawRepresentation: data(a[1]))
exit(key.isValidSignature(try data(a[3]), for: try data(a[2])) ? 0 : 1)
EOF
  swiftv() { swift "$work/verify.swift" "$work/pk" "$1" "$2" >/dev/null 2>&1; }
  swiftv "$work/SHA256SUMS" "$work/sig.bin" || die "refusing: SHA256SUMS.minisig does not verify (SHA256SUMS was changed, or not signed by the release key)"
  swiftv "$work/global.msg" "$work/global.bin" || die "refusing: the trusted comment's signature does not verify"
  verified=CryptoKit
elif [ $os = macos ]; then
  die "cannot check the signature: install Apple's command line tools (xcode-select --install), which building programs needs too, or minisign (brew install minisign)"
else
  die "cannot check the signature: needs OpenSSL 3 (openssl pkeyutl -rawin) or minisign"
fi
case "	$trusted	" in
  *"	release:eider $v	"*) ;;
  *) die "refusing: the signed SHA256SUMS is not for eider $v (trusted comment: $trusted)" ;;
esac

# ---- 2. the checksum
want=$(while read -r h n; do [ "${n#\*}" != "$name" ] || echo "$h"; done < "$work/SHA256SUMS")
[ -n "$want" ] || die "SHA256SUMS does not list $name"
fetch "$name" "$work/eider"
got=$(sha256 "$work/eider" | cut -d' ' -f1)
[ "$got" = "$want" ] || die "refusing $name: its SHA-256 is $got, but the signed SHA256SUMS says $want"

# ---- install
mkdir -p "$home/bin"
cp "$work/eider" "$home/bin/eider.new"
chmod 755 "$home/bin/eider.new"
mv -f "$home/bin/eider.new" "$home/bin/eider"
echo "install.sh: installed $home/bin/eider ($("$home/bin/eider" --version); signature checked with $verified, and its SHA-256)"
line="export PATH=\"$home/bin:\$PATH\""
# a clang that is not called clang has to be named
[ "$cc" = "${EIDER_LLVM_CC:-clang}" ] || { line="$line
export EIDER_LLVM_CC=$cc"; EIDER_LLVM_CC=$cc; export EIDER_LLVM_CC; }
if [ -n "$modify_path" ]; then
  for rc in "$HOME/.profile" "$HOME/.bashrc" "$HOME/.zshrc"; do
    [ "$rc" = "$HOME/.profile" ] || [ -f "$rc" ] || continue
    [ "$(grep -cxF "$line" "$rc" 2>/dev/null)" = "$(echo "$line" | wc -l | tr -d ' ')" ] || { printf '\n# eider (install.sh)\n%s\n' "$line" >> "$rc"; echo "install.sh: added eider to PATH in $rc"; }
  done
else
  echo "install.sh: add eider to your PATH (install.sh --modify-path does it for you):"
  echo "$line" | sed 's/^/  /'
fi
if [ -n "$toolchain" ]; then
  # shellcheck disable=SC2086
  EIDER_HOME=$home "$home/bin/eider" toolchain install $tc_version
  echo "install.sh: start a project with: eider new hello --template cli   (cli, lib, service or wasm)"
elif ! ls "$home"/toolchains/* >/dev/null 2>&1; then
  echo "install.sh: then install a toolchain: eider toolchain install"
fi
if [ -n "$missing" ]; then
  echo "install.sh: still to install:"
  printf '%s' "$why"
  advice
fi
