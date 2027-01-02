# Options, `run` and `test`, and a C library (run.sh; `both` and `ck` are in lib.sh)
. tests/manifest/lib.sh

both "$p" build args.ei -o prog; ck miss "args.ei, the first build"
for o in --no-opt -g --profile --sandbox --test "-l m"; do
  both "$p" build args.ei -o prog $o; ck miss "build $o, the first time"
  both "$p" build args.ei -o prog $o; ck hit "build $o, unchanged"
done
both "$p" build args.ei -o prog; ck hit "the plain build after the options'"
ok "each option (--no-opt, -g, --profile, --sandbox, --test, -l) is a build of its own, then a hit"

# run and test: `run` is `build --no-opt`'s program, `run --release` is `build`'s
both "$p" run args.ei a "b c"; ck hit "run after build --no-opt"
[ "$(cat "$work/m.rc")" = 3 ] && [ "$(sed -n 2p "$work/m.out")" = "b c" ] || { echo "FAIL manifest: run from the manifest: exit $(cat "$work/m.rc"), $(cat "$work/m.out")"; fail=1; }
both "$p" run args.ei -- -x --release; ck hit "run with other arguments"
both "$p" run --release args.ei z; ck hit "run --release after build"
printf 'fn main() uses io {\n    print("run first")\n}\n' > "$p/r.ei"
both "$p" run r.ei; ck miss "run, the first time"
both "$p" run r.ei; ck hit "run, unchanged"
[ "$(cat "$work/m.out")" = "run first" ] || { echo "FAIL manifest: run from the manifest prints '$(cat "$work/m.out")'"; fail=1; }
both "$p" build --no-opt r.ei -o prog; ck hit "build --no-opt after run"
both "$p" build r.ei -o prog; ck miss "build after run (another optimization level)"
both "$p" test args.ei; ck miss "test, the first time"
both "$p" test args.ei; ck hit "test, unchanged"
both "$p" test args.ei --filter more; ck hit "test --filter"
grep -q "more: adds" "$work/m.out" || grep -q "more: adds" "$work/m.err" || { echo "FAIL manifest: test --filter from the manifest did not run the test: $(cat "$work/m.out" "$work/m.err" | head -3)"; fail=1; }
both "$p" test args.ei --strict; ck hit "test --strict"
# a module with no `main`: `test` builds it, `build --test` does not
printf 'fn two() -> i32 { 2 }\n\ntest "two" {\n    assert(two() == 2)\n}\n' > "$p/nomain.ei"
both "$p" test nomain.ei; ck miss "test of a module with no main"
both "$p" test nomain.ei; ck hit "test of a module with no main, unchanged"
both "$p" build --test nomain.ei -o prog; ck any "build --test of a module with no main"
[ "$(cat "$work/m.rc")" = 1 ] || { echo "FAIL manifest: build --test of a module with no main should fail as the full build does, not exit $(cat "$work/m.rc")"; fail=1; }
ok "run and test: served from the manifest, with the program's arguments, exit code and test options; run shares build --no-opt's program"

# a C library that is rebuilt (the link key holds its contents, #265)
ldir=$work/lib
mkdir -p "$ldir"
mklib() { printf 'int answer(void) { return %s; }\n' "$1" > "$ldir/a.c" && ${CC:-cc} -c "$ldir/a.c" -o "$ldir/a.o" 2>/dev/null && rm -f "$ldir/libanswer.a" && ar rcs "$ldir/libanswer.a" "$ldir/a.o" 2>/dev/null; }
if mklib 1; then
  cp "$root/compiler/tests/driver/link_lib.ei" "$p/link_lib.ei"
  ENVS="EIDER_CFLAGS=-L$ldir"
  both "$p" run link_lib.ei -l answer; ck miss "a C library, the first run"; r1=$(cat "$work/m.out")
  both "$p" run link_lib.ei -l answer; ck hit "a C library, unchanged"
  mklib 2
  both "$p" run link_lib.ei -l answer; ck miss "a rebuilt C library"; r2=$(cat "$work/m.out")
  ENVS=
  [ "$r1" = 1 ] && [ "$r2" = 2 ] || { echo "FAIL manifest: a rebuilt C library should run the new code (1 then 2), not '$r1' then '$r2'"; fail=1; }
  ok "a rebuilt C library links the program again"
else
  echo "skip manifest (a rebuilt C library): cannot build a C library with ${CC:-cc} and ar"
fi

finish
