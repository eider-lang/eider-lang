#!/bin/sh
# The C libraries that Eider's Linux programs are cross-built with and tested against, made from their upstream sources with clang:
# the same on every Linux distribution. No root is needed when the directory is yours.
#
#   sh sysroots.sh <directory> [<name>...]     default: every name below; one that is there already is kept
#
#   <directory>/x86_64-linux-musl    EIDER_SYSROOT                 musl, the kernel's headers and LLVM's compiler runtime: a program
#   <directory>/aarch64-linux-musl   EIDER_SYSROOT_AARCH64         built with one is static and runs on any Linux of that machine
#   <directory>/aarch64-linux-gnu    EIDER_GLIBC_SYSROOT_AARCH64   glibc, for tests only: Bootlin's build of it, unpacked
#
# Needs clang (EIDER_LLVM_CC), llvm-ar and llvm-ranlib, make, cmake, git, curl, tar, xz, perl, and about 1 GB in $TMPDIR (/var/tmp) while it runs.
# Every download is pinned: a file by its SHA-256, LLVM's sources by their commit.
set -eu
MUSL=1.2.6 MUSL_SHA=d585fd3b613c66151fc3249e8ed44f77020cb5e6c1e635a616d3f9f82460512a
# musl's published fixes for that release on 64-bit machines (https://musl.libc.org), until 1.2.7 has them: file, SHA-256, address
PATCHES="CVE-2026-107891-regcomp 0cf0090ab433e8f9ed08ae03a0c93aff557c1d3e347260f62a61a10281f5333b https://www.openwall.com/lists/musl/2026/10/21/1/1
CVE-2026-6042-iconv 444fa70e52ca158fb7d4bad560637790bbf8f72e80b82fff840dd66fa83091e3 https://www.openwall.com/lists/musl/2026/04/03/2/1"
KERNEL=6.12.123 KERNEL_SHA=392e4f76ff9c70efabf4dc6d35ed340934b8b8c58e1c02fe8e19c53d842d37d5
LLVM=22.1.8 LLVM_COMMIT=ca7933e47d3a3451d81e72ac174dcb5aa28b59d1
GLIBC=aarch64--glibc--stable-2025.08-1 GLIBC_SHA=dfb47eee874eef9e8a7fc042eee4e0a183f444b6bcde6a82fef8f009918389c9

die() { echo "sysroots: $*" >&2; exit 1; }
[ $# -ge 1 ] || { sed -n '2,/^[^#]/s/^# \{0,1\}//p' "$0"; exit 2; }
mkdir -p "$1"; out=$(cd "$1" && pwd); shift
[ $# -gt 0 ] || set -- x86_64-linux-musl aarch64-linux-musl aarch64-linux-gnu
clang=${EIDER_LLVM_CC:-clang}; jobs=$(nproc)
w=$(mktemp -d "${TMPDIR:-/var/tmp}/sysroots.XXXXXX"); trap 'rm -rf "$w"' EXIT; trap 'exit 1' HUP INT TERM

fetch() { # address file sha256
  curl -fsSL --retry 3 --retry-all-errors --connect-timeout 30 -o "$2" "$1" || die "cannot download $1"
  echo "$3  $2" | sha256sum -c - >/dev/null || die "$1 is not the file pinned here"
}
run() { l=$1; shift; "$@" > "$w/$l.log" 2>&1 || { tail -n 30 "$w/$l.log" >&2; die "$l failed"; }; }

sources() { # once, for both musl targets
  [ ! -d "$w/musl" ] || return 0
  fetch "https://musl.libc.org/releases/musl-$MUSL.tar.gz" "$w/musl.tar.gz" $MUSL_SHA
  mkdir "$w/musl"; tar -xzf "$w/musl.tar.gz" -C "$w/musl" --strip-components=1
  echo "$PATCHES" | while read -r p sha url; do
    fetch "$url" "$w/$p.patch" "$sha"
    (cd "$w/musl" && GIT_CEILING_DIRECTORIES=$w git apply "$w/$p.patch") || die "$p does not apply"
  done || exit 1
  # of the kernel only what makes its headers
  fetch "https://cdn.kernel.org/pub/linux/kernel/v${KERNEL%%.*}.x/linux-$KERNEL.tar.xz" "$w/kernel.tar.xz" $KERNEL_SHA
  mkdir "$w/kernel"
  tar -xJf "$w/kernel.tar.xz" -C "$w/kernel" --strip-components=1 --wildcards "linux-$KERNEL/Makefile" "linux-$KERNEL/scripts" "linux-$KERNEL/include" \
    "linux-$KERNEL/arch/x86" "linux-$KERNEL/arch/arm64" "linux-$KERNEL/tools/include" "linux-$KERNEL/usr/include"
  rm "$w/kernel.tar.xz"
  run llvm-sources git -c advice.detachedHead=false clone -q --depth 1 --filter=blob:none --sparse --branch "llvmorg-$LLVM" https://github.com/llvm/llvm-project "$w/llvm"
  [ "$(git -C "$w/llvm" rev-parse HEAD)" = $LLVM_COMMIT ] || die "llvmorg-$LLVM is not the commit pinned here"
  run llvm-sources git -C "$w/llvm" sparse-checkout set compiler-rt/cmake compiler-rt/lib/builtins cmake llvm/cmake third-party/siphash
}

musl() { # target
  t=$1; cpu=${t%%-*}; case $cpu in x86_64) karch=x86 ;; aarch64) karch=arm64 ;; esac
  sources; d=$w/new/$t; b=$w/build-$t; mkdir -p "$d" "$b"
  run "kernel-headers-$t" make -C "$w/kernel" ARCH=$karch LLVM=1 HOSTCC="$clang" O="$b/kernel" -j"$jobs" headers
  mkdir -p "$d/include"; (cd "$b/kernel/usr/include" && find . -name '*.h' | tar -cf - -T -) | tar -xf - -C "$d/include"
  mkdir -p "$b/musl"
  (cd "$b/musl" && run "musl-$t" env CC="$clang --target=$t" AR=llvm-ar RANLIB=llvm-ranlib CFLAGS="-O2 -ffile-prefix-map=$w=." LIBCC=" " "$w/musl/configure" --target=$t --prefix="$d" --syslibdir="$d/lib" --disable-shared)
  run "musl-$t" make -C "$b/musl" -j"$jobs" install-libs install-headers
  # with the headers just installed and none of this machine's
  run "builtins-$t" cmake -S "$w/llvm/compiler-rt/lib/builtins" -B "$b/builtins" -DCMAKE_BUILD_TYPE=Release -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR="$cpu" \
    -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY -DCMAKE_C_COMPILER="$clang" -DCMAKE_CXX_COMPILER="$clang" -DCMAKE_CXX_COMPILER_TARGET="$t" -DCMAKE_ASM_COMPILER="$clang" -DCMAKE_C_COMPILER_TARGET="$t" -DCMAKE_ASM_COMPILER_TARGET="$t" \
    -DCMAKE_AR="$(command -v llvm-ar)" -DCMAKE_RANLIB="$(command -v llvm-ranlib)" -DCOMPILER_RT_DEFAULT_TARGET_ONLY=ON -DCOMPILER_RT_BAREMETAL_BUILD=ON -DCOMPILER_RT_BUILD_CRT=OFF \
    -DCMAKE_C_FLAGS="-nostdlibinc -isystem $d/include -ffile-prefix-map=$w=." -DCMAKE_CXX_FLAGS="-nostdlibinc -isystem $d/include -ffile-prefix-map=$w=."
  run "builtins-$t" cmake --build "$b/builtins" -j"$jobs"
  mkdir -p "$d/lib/clang/lib/$t"; find "$b/builtins" -name 'libclang_rt.builtins*.a' -exec cp {} "$d/lib/clang/lib/$t/libclang_rt.builtins-$cpu.a" \;
  [ -f "$d/lib/clang/lib/$t/libclang_rt.builtins-$cpu.a" ] || die "no compiler runtime for $t"
}

glibc() {
  fetch "https://toolchains.bootlin.com/downloads/releases/toolchains/aarch64/tarballs/$GLIBC.tar.xz" "$w/glibc.tar.xz" $GLIBC_SHA
  mkdir "$w/glibc"; tar -xJf "$w/glibc.tar.xz" -C "$w/glibc" --strip-components=1
  mkdir -p "$w/new"; mv "$w/glibc/aarch64-buildroot-linux-gnu/sysroot" "$w/new/aarch64-linux-gnu"
  # gcc's start files and libgcc, where clang looks for them in a sysroot
  mkdir -p "$w/new/aarch64-linux-gnu/usr/lib/gcc"; mv "$w/glibc/lib/gcc/aarch64-buildroot-linux-gnu" "$w/new/aarch64-linux-gnu/usr/lib/gcc/aarch64-linux-gnu"
}

for t; do
  [ ! -d "$out/$t" ] || { echo "kept $out/$t"; continue; }
  case $t in *-linux-musl) musl "$t" ;; aarch64-linux-gnu) glibc ;; *) die "no such name: $t" ;; esac
  mv "$w/new/$t" "$out/$t"; chmod -R go+rX "$out/$t"; echo "made $out/$t"
done
