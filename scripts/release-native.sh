#!/bin/sh
# The toolchain packages of this machine's system, for a release (docs/site/tooling/releases.md). macOS and Windows: the one for
# this machine, with the system's own headers and linker. Linux: x86_64 and aarch64, static executables with clang, lld and musl
# ($EIDER_SYSROOT and $EIDER_SYSROOT_AARCH64: scripts/release-env/sysroots.sh), the other architecture cross-built.
#
#   sh scripts/release-native.sh        (on Windows in Git's shell, with LLVM-MinGW on PATH)
#
# Writes target/release/native/ for each target: eider-<version>-<target>.tar.gz, eider-<version>-<target> (.exe on Windows), the
# command alone, and <target>.toml, its part of RELEASE.toml. release.sh --native=<directory> takes them into the release. The tree has
# to be a clean commit (--dirty, to try the script). Then the unpacked toolchain builds and runs programs, with nothing else of Eider;
# of the other architecture the executables only start, where there is an emulator.
cd "$(dirname "$0")/.." || exit 1
die() { echo "release-native: $*" >&2; exit 1; }
[ "${1:-}" = --dirty ] || [ -z "$(git status --porcelain)" ] || { git status --short | head -10 >&2; die "the tree is not clean"; }
here=$(pwd -P) x=
case $(uname -m) in x86_64|amd64) arch=x86_64 ;; aarch64|arm64) arch=aarch64 ;; *) die "no releases for $(uname -m)" ;; esac
case $(uname -s) in
  Darwin)
    os=macos targets=macos-$arch
    [ $arch != x86_64 ] || die "0.11.5 was the last release for Intel Macs"
    export MACOSX_DEPLOYMENT_TARGET=11.0 COPYFILE_DISABLE=1 ;;
  MINGW*|MSYS*) os=windows targets=windows-$arch x=.exe here=$(cygpath -m "$here") ;;
  *)
    os=linux targets="linux-x86_64 linux-aarch64"
    for a in x86_64 aarch64; do why=$(sh scripts/cross-cc.sh --check $a-linux-musl 2>&1) || die "the packages are static, built with clang and musl: $why"; done
    for p in llvm-ar file readelf; do command -v $p > /dev/null || die "$p is missing"; done ;;
esac
host=$os-$arch V=$(tr -d ' \r\n' < VERSION) S=$(sed 's/\.[^.]*$//' VERSION | tr -d ' \r\n') commit=$(git rev-parse HEAD)
out=$here/target/release/native
sum() { if command -v sha256sum > /dev/null; then sha256sum "$1"; else shasum -a 256 "$1"; fi | cut -d' ' -f1; }
rm -rf "$out"; mkdir -p "$out"
unset EIDER_ROOT EIDER_TOOLCHAIN EIDER_CRYPTO
export EIDER_CACHE=off

scripts/ei --version > /dev/null || die "the compiler does not build"
[ "$("target/eiderc$x" --version | tr -d '\r')" = "eiderc $V" ] || die "target/eiderc is not $V (core/version.ei)"
sh scripts/vendor.sh fetch > /dev/null || die "the pinned libraries (scripts/vendor.sh fetch)"
sh scripts/crypto-build.sh --check awslc || die "AWS-LC (scripts/fetch-awslc.sh)"
clang="$(clang --version | head -1 | tr -d '\r"')"
U=$(mktemp -d); trap 'rm -rf "$U"' EXIT
[ -z "$x" ] || U=$(cygpath -ml "$U")
same() { [ "$2" = "$3" ] || die "$t: $1: got \`$2\`, not \`$3\`"; echo "ok   $t: $1"; }

build() { # build <source> <program> [options]
  p=$2; f=$1; shift 2
  if [ $os = linux ]; then
    # a cross build for this machine's architecture too: the same musl for both
    root=${EIDER_SYSROOT:-}; [ $arch != aarch64 ] || root=${EIDER_SYSROOT_AARCH64:-$([ $host != linux-aarch64 ] || echo "${EIDER_SYSROOT:-}")}
    env -u CC -u EIDER_SYSROOT ${root:+EIDER_SYSROOT="$root"} EIDER_LLVM_LTO=0 EIDER_CFLAGS="-s -L$W/crypto/awslc" target/eiderc build "$f" --target $arch-linux-musl -o "$W/bin/$p" "$@"
  else EIDER_ROOT=$here EIDER_CFLAGS="-s -L$W/crypto/awslc" "target/eiderc$x" build "$f" -o "$W/bin/$p$x" "$@"
  fi > "$W/${p##*/}.log" 2>&1 || { tail -20 "$W/${p##*/}.log" >&2; die "$t: $p did not build"; }
}
only_system() { # only_system <program>: it needs nothing but what every such system has, and is for the right machine
  b=$1 f=$W/bin/$1$x
  case $os in
    linux)
      case $arch in x86_64) want=x86-64 ;; aarch64) want="ARM aarch64" ;; esac
      case $(file "$f") in *"ELF 64-bit LSB executable, $want"*"statically linked"*) ;; *) die "$b is no static $arch executable: $(file "$f")" ;; esac
      readelf -l "$f" | grep -q INTERP && die "$b asks for a dynamic loader (an INTERP header)" ;;
    macos)
      otool -L "$f" | sed 1d | grep -v '^[[:space:]]*/usr/lib/\|^[[:space:]]*/System/Library/' && die "$b needs a library that macOS does not have"
      lipo -archs "$f" | grep -qx "$(echo $arch | sed s/aarch64/arm64/)" || die "$b is for $(lipo -archs "$f")" ;;
    windows)
      for d in $(llvm-objdump -p "$f" | sed -n 's/^ *DLL Name: //p' | tr -d '\r'); do
        case $d in api-ms-win-*|ucrtbase.dll) ;; *) [ -f "$(cygpath -u "$SYSTEMROOT")/System32/$d" ] || die "$b needs $d, which Windows does not have" ;; esac
      done ;;
  esac
  return 0
}

for t in $targets; do
arch=${t#*-} name=eider-$V-$t W=$here/target/release/build-$t
rm -rf "$W"; mkdir -p "$W/bin" "$W/src"
if [ $os = linux ]; then CC="sh $here/scripts/cross-cc.sh $arch-linux-musl" AR=llvm-ar EIDER_CRYPTO_OUT=$W/crypto sh scripts/crypto-build.sh awslc
else EIDER_CRYPTO_OUT=$W/crypto sh scripts/crypto-build.sh awslc; fi > "$W/crypto.log" 2>&1 || { tail -20 "$W/crypto.log" >&2; die "$t: AWS-LC did not build"; }
build compiler/main.ei eiderc
build packages/pkg/main.ei eider-pkg
build packages/doc/main.ei eider-doc
if [ $os = linux ]; then build packages/eider/main.ei eider -l eider_crypto; else build packages/eider/main.ei eider --crypto awslc; fi
for b in eiderc eider-pkg eider-doc eider; do only_system $b; done
if [ $os = linux ]; then
  # so is the crypto backend, which programs link
  got=$(readelf -h "$W/crypto/awslc/libeider_crypto.a" | sed -n 's/^ *Machine: *//p' | sort -u)
  same "libeider_crypto.a is for it" "$got" "$(readelf -h "$W/bin/eiderc" | sed -n 's/^ *Machine: *//p')"
fi

# ---- the toolchain directory
T=$W/$name
git -c core.autocrlf=false archive --format=tar HEAD -- core std compiler debug packages/crypto VERSION LICENSE ':(exclude)compiler/tests' | tar -C "$W/src" -xf - || die "git archive"
mkdir -p "$T/bin" "$T/packages" "$T/lib/crypto/awslc"
cp "$W"/bin/* "$T/bin/"
for f in core std compiler debug VERSION LICENSE; do cp -R "$W/src/$f" "$T/"; done
cp -R "$W/src/packages/crypto" "$T/packages/"
cp "$W/crypto/awslc/libeider_crypto.a" "$W/crypto/awslc/libs" "$T/lib/crypto/awslc/"
with=$clang tested=true how="on $(uname -sm): --version, programs built and run"
[ $os != linux ] || with="clang $(clang --version | sed -n '1s/.*version \([0-9.]*\).*/\1/p') --target=$arch-linux-musl (static)"
[ $t = $host ] || { tested=false how="cross-built on $(uname -sm), not run on an $arch machine"; }
cat > "$T/toolchain.toml" <<EOF
# toolchain.toml: an Eider toolchain, installed by \`eider toolchain install\` (docs/site/tooling/eider.md).
[toolchain]
version = "$V"
target = "$t"
commit = "$commit"
# llvm: building programs needs clang from LLVM 17+ (\$EIDER_LLVM_CC, default clang)
backend = "llvm"
built_with = "$with"
tested = $tested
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
# (GNU tar can make the same bytes every time)
if [ $os = linux ]; then set -- --sort=name --mtime="@$(git log -1 --format=%ct HEAD)" --owner=0 --group=0 --numeric-owner --format=gnu --mode='u+rwX,go+rX,go-w'; else set --; fi
(cd "$W" && tar "$@" -cf - "$name" | gzip -n -9 > "$out/$name.tar.gz") || die "tar"
cp "$W/bin/eider$x" "$out/$name$x"

# ---- the test: unpacked elsewhere, as a user has it
(cd "$U" && gzip -dc "$out/$name.tar.gz" | tar -xf -) || die "the archive does not unpack"
UT=$U/$name
[ -f "$UT/compiler/ide.ei" ] && [ ! -d "$UT/compiler/tests" ] && [ ! -e "$UT/scripts" ] || die "$t: the archive has no compiler/ sources, or has tests or scripts/"
emu=; [ $t = $host ] || emu=$(command -v qemu-$arch)
if [ $t = $host ] || [ -n "$emu" ]; then
  for b in eiderc eider-pkg eider-doc eider; do same "$b --version" "$($emu "$UT/bin/$b$x" --version 2>&1 | tr -d '\r')" "$b $V"; done
fi
# the crypto library in the archive, with the published test vectors: as the CPU is, and as one without the instructions that its assembly
# is for (tests/crypto/run.sh has more, for the build of a checkout)
if [ $t = $host ] || [ -n "$emu" ]; then
  mkdir "$W/vectors"
  for v in rfc cavp pubkey kdf; do
    if [ $os = linux ]; then set -- -l eider_crypto; else set -- --crypto awslc; fi
    build tests/crypto/$v.ei ../vectors/$v --release "$@" &
  done
  wait
  for v in rfc cavp pubkey kdf; do
    [ -f "$W/vectors/$v$x" ] || die "$t: tests/crypto/$v.ei did not build"
    old="env OPENSSL_ia32cap=0:0"; [ $arch != aarch64 ] || old=; [ -z "$emu" ] || old="$emu -cpu cortex-a53"
    for how in "$emu" ${old:+"$old"}; do
      got=$($how "$W/vectors/$v$x" 2>&1) || { echo "$got" | tail -5 >&2; die "$t: tests/crypto/$v.ei failed (${how:-as the CPU is})"; }
      echo "ok   $t: crypto $v${how:+ ($(echo "$how" | sed "s|^/[^ ]*/||"))}: $(echo "$got" | tail -1 | tr -d '\r')"
    done
  done
fi
if [ $t = $host ]; then
mkdir "$U/hello" "$U/crypto"
printf 'import core.version\n\nfn main() uses io {\n    print("hello from eider")\n    print(version.VERSION)\n}\n' > "$U/hello/hello.ei"
want=$(printf 'hello from eider\n%s' "$V")
same "eiderc runs a program" "$(cd "$U/hello" && "$UT/bin/eiderc$x" run hello.ei 2>&1 | tr -d '\r')" "$want"
same "and an optimized one" "$(cd "$U/hello" && "$UT/bin/eiderc$x" run --release hello.ei 2>&1 | tr -d '\r')" "$want"
EIDER_HOME=$U/home; export EIDER_HOME
same "eider runs a program" "$(cd "$U/hello" && EIDER_TOOLCHAIN=$UT "$UT/bin/eider$x" run hello.ei 2>&1 | tr -d '\r')" "$want"
printf '[package]\nname = "cryptohello"\nversion = "0.1.0"\neider = "%s"\n\n[deps.crypto]\ntoolchain = true\nuses = ["io"]\n' "$S" > "$U/crypto/eider.toml"
printf 'import std.encoding\nimport crypto\n\nfn main() uses io {\n    print(encoding.hex(crypto.sha256("abc".bytes())))\n}\n' > "$U/crypto/main.ei"
got=$(cd "$U/crypto" && EIDER_TOOLCHAIN=$UT "$UT/bin/eider$x" fetch 2>&1) || die "a project that needs crypto cannot be fetched: $got"
same "crypto comes with it" "$(cd "$U/crypto" && EIDER_TOOLCHAIN=$UT "$UT/bin/eider$x" run main.ei 2>&1 | tr -d '\r')" ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad
fi

cat > "$out/$t.toml" <<EOF
[target.$t]
archive = "$name.tar.gz"
eider = "$name$x"
built_with = "$with"
tested = $tested    # $how
commit = "$commit"
sha256 = "$(sum "$out/$name.tar.gz")"
sha256_eider = "$(sum "$out/$name$x")"
EOF
done
ls -l "$out"
