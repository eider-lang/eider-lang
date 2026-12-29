#!/bin/sh
# clang as the C compiler for another Linux target: what the release's crypto backend and the C core's cross tests are built with.
# (Eider programs have `eiderc build --target`, which finds the same parts itself: docs/site/tooling/cross.md.)
#
#   sh scripts/cross-cc.sh <target> <compiler arguments>    compile, or link a program (static for musl)
#   sh scripts/cross-cc.sh --check <target>                 exit 0 when this machine has the target's parts, else say what is missing
#
# <target>            where its C library is
# x86_64-linux-musl   $EIDER_SYSROOT, else this machine's /usr/x86_64-linux-musl (Fedora: musl-devel, musl-libc-static)
# aarch64-linux-musl  $EIDER_SYSROOT_AARCH64, else /usr/aarch64-linux-musl
# aarch64-linux-gnu   $EIDER_GLIBC_SYSROOT_AARCH64
# The sysroots for AArch64 are Fedora's packages for it, unpacked (scripts/release-env/sysroots.sh). $EIDER_LLVM_CC names clang.
check=; [ "$1" != --check ] || { check=1; shift; }
t=$1; shift; arch=${t%%-*}; clang=${EIDER_LLVM_CC:-clang}
no() { echo "cross-cc: $t: $1" >&2; exit 2; }
"$clang" --version >/dev/null 2>&1 || no "needs clang"
command -v ld.lld >/dev/null 2>&1 || no "needs lld"
case $t in
  *-linux-gnu)
    s=$EIDER_GLIBC_SYSROOT_AARCH64
    [ $arch = aarch64 ] && [ -f "$s/usr/include/stdio.h" ] || no "needs an AArch64 glibc (EIDER_GLIBC_SYSROOT_AARCH64)"
    [ -z "$check" ] || exit 0
    exec "$clang" --target=aarch64-redhat-linux-gnu --sysroot="$s" -fuse-ld=lld -Wno-unused-command-line-argument "$@" ;;
  x86_64-linux-musl) s=$EIDER_SYSROOT ;;
  aarch64-linux-musl) s=$EIDER_SYSROOT_AARCH64 ;;
  *) no "not a target of this script" ;;
esac
inc=
for r in ${s:+"$s/usr" "$s/usr/$t" "$s"} "/usr/$t"; do
  for l in lib lib64; do [ -n "$inc" ] || [ ! -f "$r/$l/libc.a" ] || [ ! -f "$r/include/bits/alltypes.h" ] || { inc=$r/include lib=$r/$l; }; done
done
[ -n "$inc" ] || no "needs musl's headers and static libraries for it"
# the compiler runtime: the sysroot's, else this clang's own
rt=$(find ${s:+"$s/usr/lib/clang"} "$("$clang" -print-resource-dir)/lib" -path "*$arch*" -name 'libclang_rt.builtins*.a' 2>/dev/null | head -1)
[ -n "$rt" ] || no "needs compiler-rt's builtins for $arch"
# the kernel's headers, after musl's: the sysroot's, or this machine's when it is the same architecture
kernel=
if [ -f "$inc/linux/random.h" ]; then :
elif [ -n "$s" ] && [ -f "$s/usr/include/linux/random.h" ]; then kernel="-idirafter $s/usr/include"
elif [ "$arch" = "$(uname -m)" ] && [ -f /usr/include/linux/random.h ]; then kernel="-idirafter /usr/include"; fi
[ -z "$check" ] || exit 0
link=1; for a in "$@"; do case $a in -c | -S | -E | -fsyntax-only | --version | -dumpmachine) link= ;; esac; done
# shellcheck disable=SC2086
if [ -z "$link" ]; then exec "$clang" --target="$t" -nostdlibinc -isystem "$inc" $kernel "$@"; fi
exec "$clang" --target="$t" -nostdlibinc -isystem "$inc" $kernel -static -fuse-ld=lld -nostdlib "$lib/crt1.o" "$lib/crti.o" "$@" -L"$lib" -lc "$rt" "$lib/crtn.o"
