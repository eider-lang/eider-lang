#!/bin/sh
# The C libraries that a release cross-builds for and tests with, on Fedora x86-64, as root: Fedora's own packages, for AArch64
# only unpacked. Used by hm-guest.sh and the two images (Containerfile, eider-release.yaml).
#   /opt/musl-sysroot             EIDER_SYSROOT                 this machine's musl, as clang's --sysroot expects it
#   /opt/musl-sysroot-aarch64     EIDER_SYSROOT_AARCH64         musl, the kernel's headers and compiler-rt
#   /opt/glibc-sysroot-aarch64    EIDER_GLIBC_SYSROOT_AARCH64   glibc and gcc's start files; its programs run with QEMU_LD_PREFIX
set -e
mkdir -p /opt/musl-sysroot/usr
ln -sfn /usr/x86_64-linux-musl/include /opt/musl-sysroot/usr/include; ln -sfn /usr/x86_64-linux-musl/lib64 /opt/musl-sysroot/usr/lib
ln -sf qemu-aarch64-static /usr/bin/qemu-aarch64
unpack() { # directory package...
  d=$1; shift; w=$(mktemp -d /var/tmp/sysroot.XXXXXX); rm -rf "$d"; mkdir -p "$d"
  (cd "$w"; dnf -y -q download --forcearch=aarch64 "$@"; for f in *.rpm; do rpm2archive -n < "$f" | tar -x -C "$d"; done)
  rm -rf "$w"
}
unpack /opt/musl-sysroot-aarch64 musl-devel musl-libc-static kernel-headers compiler-rt
unpack /opt/glibc-sysroot-aarch64 glibc glibc-devel kernel-headers libgcc gcc
rm -rf /opt/glibc-sysroot-aarch64/usr/libexec /opt/glibc-sysroot-aarch64/usr/share /opt/glibc-sysroot-aarch64/usr/bin   # gcc's own programs
# the links /lib and /lib64, which are another package's: libc.so and the loader's name go through them
merge() { for l in lib lib64; do [ ! -d "$1/$l" ] || [ -L "$1/$l" ] || { cp -a "$1/$l/." "$1/usr/$l/"; rm -rf "${1:?}/$l"; }; ln -sfn usr/$l "$1/$l"; done; }
merge /opt/glibc-sysroot-aarch64
