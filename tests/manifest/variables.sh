# The environment variables that a build reads (run.sh; `both` and `ck` are in lib.sh)
. tests/manifest/lib.sh

# ---- the environment
printf '#!/bin/sh\nif [ "$1" = --version ]; then echo "a wrapped compiler"; fi\nexec cc "$@"\n' > "$work/cc2"
printf '#!/bin/sh\nif [ "$1" = --version ]; then echo "a wrapped clang"; fi\nexec clang "$@"\n' > "$work/clang2"
chmod +x "$work/cc2" "$work/clang2"
cp -R "$tc" "$work/tc2" && printf 'fn word() -> str { "another toolchain" }\n' > "$work/tc2/std/mtest.ei"
both "$p" build main.ei -o prog; ck miss "before the variables"
for e in "EIDER_ROOT=$work/tc2" "HOME=$work/home2" "EIDER_HOME=$work/home3" "EIDER_CFLAGS=-DEI_RT_COUNT_ALLOCS" "CC=$work/cc2" "EIDER_LLVM_CC=$work/clang2" "EIDER_LLVM_UNITS=0" "LIBRARY_PATH=$work" "CPATH=$work" "C_INCLUDE_PATH=$work"; do
  ENVS=$e; both "$p" build main.ei -o prog; ck miss "${e%%=*}, the first build"
  both "$p" build main.ei -o prog; ck hit "${e%%=*}, unchanged"
  ENVS=; both "$p" build main.ei -o prog; ck any "without ${e%%=*} again"
done
ENVS="EIDER_ROOT=$work/tc2"; both "$p" build main.ei -o prog
[ "$("$work/m.bin" | sed -n 2p)" = "another toolchain" ] || { echo "FAIL manifest: EIDER_ROOT: the other toolchain's std is not in the program"; fail=1; }
ENVS="EIDER_CFLAGS=-DEI_RT_COUNT_ALLOCS"; both "$p" build main.ei -o prog
"$work/m.bin" 2>&1 | grep -q '^eider: outstanding allocations' || { echo "FAIL manifest: EIDER_CFLAGS: the counting runtime is not in the program"; fail=1; }
ENVS=
# these change the build only on some machines (lld, clang 23) or for some programs: compared
for e in "EIDER_LLVM_LTO=0" "EIDER_LLVM_FLOAT=hex" "EIDER_LLVM_FLOAT=f0x" "EIDER_SYSROOT=$work" "EIDER_CRYPTO=openssl" "EIDER_CACHE_MAX=1G"; do
  # a value the machine's clang refuses (f0x before clang 23) fails both builds alike, with a message
  # that names each build's own temporary directory: the same exit code is then all there is to compare
  ENVS=$e; both "$p" build args.ei -o prog
  if [ "$(cat "$work/r.rc")" != 0 ] && same "$work/m.rc" "$work/r.rc"; then nok=$((nok + 2)); ENVS=; continue; fi
  ck any "$e"
  both "$p" build args.ei -o prog; ck hit "$e, unchanged"
  ENVS=; both "$p" build args.ei -o prog; ck any "without ${e%%=*} again"
done
both "$p" build main.ei -o prog --target x86_64-linux-musl; ck any "--target (as the full build: built, or the same reason why not)"
ok "each variable a build reads (EIDER_ROOT, HOME, EIDER_HOME, EIDER_CFLAGS, CC, EIDER_LLVM_CC, EIDER_LLVM_UNITS, EIDER_LLVM_LTO, EIDER_LLVM_FLOAT, LIBRARY_PATH, CPATH, C_INCLUDE_PATH, EIDER_SYSROOT, EIDER_CRYPTO) gives the full build's program"

finish
