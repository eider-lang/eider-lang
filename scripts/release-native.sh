#!/bin/sh
# The toolchain package of this machine's system, macOS or Windows, for a release (docs/site/tooling/releases.md, "macOS and
# Windows"). scripts/release.sh builds the Linux ones on Linux with clang and musl; these need their own system's headers and linker, so each is
# built and tested where it runs, and release.sh --native=<directory> takes them into the release.
#
#   sh scripts/release-native.sh        (on Windows in Git's shell, with LLVM-MinGW on PATH)
#
# Writes target/release/native/: eider-<version>-<target>.tar.gz, laid out as the Linux archives are, eider-<version>-<target>
# (.exe on Windows), the command alone, and <target>.toml, its part of RELEASE.toml. The tree has to be a clean commit
# (--dirty, to try the script). Then the unpacked toolchain builds and runs programs, with nothing else of Eider.
cd "$(dirname "$0")/.." || exit 1
die() { echo "release-native: $*" >&2; exit 1; }
[ "${1:-}" = --dirty ] || [ -z "$(git status --porcelain)" ] || { git status --short | head -10 >&2; die "the tree is not clean"; }
here=$(pwd -P) x= ld=
case $(uname -s) in
  Darwin)
    os=macos
    export MACOSX_DEPLOYMENT_TARGET=11.0 COPYFILE_DISABLE=1 ;;
  MINGW*|MSYS*) os=windows x=.exe here=$(cygpath -m "$here") ;;
  *) die "Linux packages are scripts/release.sh's" ;;
esac
case $(uname -m) in x86_64|amd64) arch=x86_64 ;; aarch64|arm64) arch=aarch64 ;; *) die "no releases for $(uname -m)" ;; esac
[ $os-$arch != macos-x86_64 ] || die "0.11.5 was the last release for Intel Macs"
t=$os-$arch V=$(tr -d ' \r\n' < VERSION) S=$(sed 's/\.[^.]*$//' VERSION | tr -d ' \r\n')
name=eider-$V-$t out=$here/target/release/native W=$here/target/release/build-$t
sum() { if command -v sha256sum > /dev/null; then sha256sum "$1"; else shasum -a 256 "$1"; fi | cut -d' ' -f1; }
rm -rf "$out" "$W"; mkdir -p "$out" "$W/bin" "$W/src"
unset EIDER_ROOT EIDER_TOOLCHAIN EIDER_CRYPTO
export EIDER_CACHE=off

scripts/ei --version > /dev/null || die "the compiler does not build"
[ "$("target/eiderc$x" --version | tr -d '\r')" = "eiderc $V" ] || die "target/eiderc is not $V (core/version.ei)"
sh scripts/vendor.sh fetch > /dev/null || die "the pinned libraries (scripts/vendor.sh fetch)"
sh scripts/crypto-build.sh --check awslc-noasm || die "AWS-LC (scripts/fetch-awslc.sh)"
EIDER_CRYPTO_OUT=$W/crypto sh scripts/crypto-build.sh awslc-noasm > "$W/crypto.log" 2>&1 || { tail -20 "$W/crypto.log" >&2; die "AWS-LC did not build"; }
build() { # build <source> <program> [options]
  p=$2; f=$1; shift 2
  EIDER_ROOT=$here EIDER_CFLAGS="-s -L$W/crypto/awslc-noasm" "target/eiderc$x" build "$f" -o "$W/bin/$p$x" "$@" > "$W/$p.log" 2>&1 || { tail -20 "$W/$p.log" >&2; die "$p did not build"; }
}
build compiler/main.ei eiderc
build packages/pkg/main.ei eider-pkg
build packages/doc/main.ei eider-doc
build packages/eider/main.ei eider --crypto awslc-noasm
for b in eiderc eider-pkg eider-doc eider; do
  # only what every such system has
  if [ $os = macos ]; then
    otool -L "$W/bin/$b" | sed 1d | grep -v '^[[:space:]]*/usr/lib/\|^[[:space:]]*/System/Library/' && die "$b needs a library that macOS does not have"
    lipo -archs "$W/bin/$b" | grep -qx "$(echo $arch | sed s/aarch64/arm64/)" || die "$b is for $(lipo -archs "$W/bin/$b")"
  else
    for d in $(llvm-objdump -p "$W/bin/$b.exe" | sed -n 's/^ *DLL Name: //p' | tr -d '\r'); do
      case $d in api-ms-win-*|ucrtbase.dll) ;; *) [ -f "$(cygpath -u "$SYSTEMROOT")/System32/$d" ] || die "$b needs $d, which Windows does not have" ;; esac
    done
  fi
done

# ---- the toolchain directory
T=$W/$name
git -c core.autocrlf=false archive --format=tar HEAD -- core std compiler debug packages/crypto VERSION LICENSE ':(exclude)compiler/tests' | tar -C "$W/src" -xf - || die "git archive"
mkdir -p "$T/bin" "$T/packages" "$T/lib/crypto/awslc-noasm"
cp "$W"/bin/* "$T/bin/"
for f in core std compiler debug VERSION LICENSE; do cp -R "$W/src/$f" "$T/"; done
cp -R "$W/src/packages/crypto" "$T/packages/"
cp "$W/crypto/awslc-noasm/libeider_crypto.a" "$W/crypto/awslc-noasm/libs" "$T/lib/crypto/awslc-noasm/"
with="$(clang --version | head -1 | tr -d '\r"')"
cat > "$T/toolchain.toml" <<EOF
# toolchain.toml: an Eider toolchain, installed by \`eider toolchain install\` (docs/site/tooling/eider.md).
[toolchain]
version = "$V"
target = "$t"
commit = "$(git rev-parse HEAD)"
# llvm: building programs needs clang from LLVM 17+ (\$EIDER_LLVM_CC, default clang)
backend = "llvm"
built_with = "$with"
tested = true
EOF
cat > "$T/README.md" <<EOF
# Eider $V for $t

The Eider toolchain: \`bin/eiderc\` (the compiler), \`bin/eider-pkg\` (packages), \`bin/eider-doc\` (documentation), \`bin/eider\` (the
command that selects a toolchain and runs these), with \`core/\`, \`std/\`, the compiler's sources and the crypto package. Building a
program needs clang from LLVM 17 or newer. Usually installed and run through \`eider\`:

    eider toolchain install $V
    eider run hello.ei

See RELEASE.toml in the release and docs/site/tooling/eider.md in eider-lang.
EOF
(cd "$W" && tar -cf - "$name" | gzip -n -9 > "$out/$name.tar.gz") || die "tar"
cp "$W/bin/eider$x" "$out/$name$x"

# ---- the test: unpacked elsewhere, as a user has it
U=$(mktemp -d); trap 'rm -rf "$U"' EXIT
[ -z "$x" ] || U=$(cygpath -ml "$U")
(cd "$U" && gzip -dc "$out/$name.tar.gz" | tar -xf -) || die "the archive does not unpack"
UT=$U/$name
same() { [ "$2" = "$3" ] || die "$1: got \`$2\`, not \`$3\`"; echo "ok   $t: $1"; }
for b in eiderc eider-pkg eider-doc eider; do same "$b --version" "$("$UT/bin/$b$x" --version 2>&1 | tr -d '\r')" "$b $V"; done
mkdir "$U/hello" "$U/crypto"
printf 'import core.version\n\nfn main() uses io {\n    print("hello from eider")\n    print(version.VERSION)\n}\n' > "$U/hello/hello.ei"
want=$(printf 'hello from eider\n%s' "$V")
same "eiderc runs a program" "$(cd "$U/hello" && "$UT/bin/eiderc$x" run hello.ei 2>&1 | tr -d '\r')" "$want"
same "and an optimized one" "$(cd "$U/hello" && "$UT/bin/eiderc$x" run --release hello.ei 2>&1 | tr -d '\r')" "$want"
export EIDER_HOME="$U/home"
same "eider runs a program" "$(cd "$U/hello" && EIDER_TOOLCHAIN=$UT "$UT/bin/eider$x" run hello.ei 2>&1 | tr -d '\r')" "$want"
printf '[package]\nname = "cryptohello"\nversion = "0.1.0"\neider = "%s"\n\n[deps.crypto]\ntoolchain = true\nuses = ["io"]\n' "$S" > "$U/crypto/eider.toml"
printf 'import std.encoding\nimport crypto\n\nfn main() uses io {\n    print(encoding.hex(crypto.sha256("abc".bytes())))\n}\n' > "$U/crypto/main.ei"
got=$(cd "$U/crypto" && EIDER_TOOLCHAIN=$UT "$UT/bin/eider$x" fetch 2>&1) || die "a project that needs crypto cannot be fetched: $got"
same "crypto comes with it" "$(cd "$U/crypto" && EIDER_TOOLCHAIN=$UT "$UT/bin/eider$x" run main.ei 2>&1 | tr -d '\r')" ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad

cat > "$out/$t.toml" <<EOF
[target.$t]
archive = "$name.tar.gz"
eider = "$name$x"
built_with = "$with"
tested = true    # on $(uname -sm): --version, programs built and run
commit = "$(git rev-parse HEAD)"
sha256 = "$(sum "$out/$name.tar.gz")"
sha256_eider = "$(sum "$out/$name$x")"
EOF
ls -l "$out"
