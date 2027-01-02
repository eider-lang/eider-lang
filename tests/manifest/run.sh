#!/bin/sh
# The program manifest (docs/compiler.md, "C8.118: the program manifest"; compiler/manifest.ei,
# compiler/track.ei) and the rest of the build cache.
# Usage: sh tests/manifest/run.sh <eiderc> [<group>...]   (default: every group)
#
# A build leaves a manifest in the cache (man/); the next build with the same inputs is served
# from it without loading, checking or emitting. Every command here is run twice from the same
# directory, with the same environment: with the manifest (cache $C), and as the reference with
# EIDER_MANIFEST=0 into a cache of its own ($R), which is the build as it was before C8.118. The
# two must agree in exit code, stdout, stderr and the bytes of the program they write. Besides,
# each case says whether the first had to be a hit (no manifest written: a full build that
# succeeds always writes one, and a rename gives the file a new inode) or a miss.
#
# A group is a file here. It needs nothing of another group (its directory, toolchain and caches
# are its own), so that scripts/test-compiler.sh runs them at the same time:
#
#   inputs     an unchanged program; another -o; a source touched but not changed; -j, EIDER_JOBS,
#              TMPDIR. An edit to the entry file, to a module beside it, to a std module, to an
#              embedded file, to a file of an embedded directory, a file added to that directory; an
#              edit to eider.toml; a new eider.toml above a file that was in no package; a .vendor copy
#              that now shadows the store's package; a symbolic link that now leads elsewhere; a deleted
#              module; another working directory. Errors (a type error, a missing file) with a manifest
#              present; a program the lints would warn about (a build prints no warnings)
#   options    --no-opt, -g, --profile, --sandbox, --test, -l, run, run --release, test; `test --filter`;
#              `run` with other arguments; `run --release` after `build`, `build --no-opt` after `run`; a
#              rebuilt C library
#   variables  EIDER_ROOT, EIDER_HOME, HOME, EIDER_CFLAGS, CC, EIDER_LLVM_CC, EIDER_LLVM_UNITS,
#              LIBRARY_PATH, CPATH, C_INCLUDE_PATH; EIDER_LLVM_LTO, EIDER_LLVM_FLOAT, EIDER_SYSROOT and
#              EIDER_CRYPTO are compared, a miss only where they change the build
#   cache      a manifest cut short, emptied, with a byte changed, with text added, replaced by another
#              program's: a full build, and a good manifest again. The linked program removed (a full
#              build), the objects removed; `cache size` counts man/, `cache trim` and `cache clean` remove
#              manifests, EIDER_CACHE=off and EIDER_MANIFEST=0 write none; eight builds at once into an
#              empty cache
#   kept       the graph ("C8.138") after each kind of edit; kept units ("C8.141"): edits built with
#              what the build before left, damaged entries, EIDER_KEPT=check; kept checks ("C8.142")
cd "$(dirname "$0")/../.." || exit 1
eiderc=${1:-target/eiderc}
case $eiderc in /*) ;; *) eiderc=$(pwd)/$eiderc ;; esac
[ $# -gt 0 ] && shift
[ $# -gt 0 ] || set -- inputs options variables cache kept
fail=0
for group in "$@"; do sh tests/manifest/$group.sh "$eiderc" || fail=1; done
exit $fail
