#!/bin/sh
# eiderc's library tests (scripts/test-compiler.sh, "export"): `eiderc build --lib` of
# shapes.ei, nested.ei and points.ei, the first two linked statically into consumer.c, which includes both headers
# (each has its own include guard); both headers compile as C11
# and as C++; a trap inside a library exits 101; and the headers' prototypes agree with
# the functions the libraries define. usage: run.sh <eiderc>
cd "$(dirname "$0")/../../.." || exit 1
E=$1
CC=${CC:-cc}
T=target/exporttest
rm -rf $T
mkdir -p $T
so=so; case $(uname -s) in MINGW* | MSYS*) so=dll ;; esac
for l in shapes nested points; do
  $E build --lib compiler/tests/export/$l.ei -o $T/$l >$T/$l.log 2>&1 || { echo "FAIL build --lib $l"; cat $T/$l.log; exit 1; }
  [ "$(cat $T/$l.log)" = "built $T/lib$l.a, $T/lib$l.$so, $T/$l.h" ] || { echo "FAIL build --lib $l message: $(cat $T/$l.log)"; exit 1; }
  for x in c c++; do
    if [ $x = c ]; then cmd="$CC -std=c11 -pedantic -Wall -Wextra -Werror -x c"; else command -v c++ >/dev/null || continue; cmd="c++ -Wall -Wextra -Werror -x c++"; fi
    printf '#include "%s.h"\nint main(void) { return 0; }\n' $l >$T/h_$l.src
    $cmd -I$T -o $T/h_$l $T/h_$l.src || { echo "FAIL $l.h is not valid $x"; exit 1; }
  done
done
want="12
1 12 1
7
shapes
0 42
4 3 5"
$CC -std=c11 -Wall -Werror -I$T -o $T/consumer compiler/tests/export/consumer.c $T/libshapes.a $T/libnested.a || { echo "FAIL static link"; exit 1; }
got=$($T/consumer | tr -d "\r")   # (the C library of Windows writes \r\n)
[ "$got" = "$want" ] || { echo "FAIL consumer output:"; echo "$got"; exit 1; }
x=so; [ -f $T/libshapes.so ] || x=dll   # (by file: `-lshapes` can take the archive)
$CC -std=c11 -Wall -Werror -I$T -o $T/consumer_so compiler/tests/export/consumer.c $T/libshapes.$x $T/libnested.$x || { echo "FAIL shared link"; exit 1; }
got=$(LD_LIBRARY_PATH=$T PATH=$T:$PATH $T/consumer_so | tr -d "\r")
[ "$got" = "$want" ] || { echo "FAIL shared consumer output:"; echo "$got"; exit 1; }
# two libraries with a record of one name: the prefixed type names (EIDER_<NAME>_PREFIXED)
$CC -std=c11 -pedantic -Wall -Wextra -Werror -I$T -o $T/clash compiler/tests/export/clash.c $T/libnested.a $T/libpoints.a || { echo "FAIL clash.c (prefixed record names)"; exit 1; }
[ "$($T/clash | tr -d "\r")" = "3 5 42
seg a, pt b" ] || { echo "FAIL clash output: $($T/clash)"; exit 1; }
printf '#include <stdint.h>\nint32_t eider_crash(int32_t);\nint main(void) { return eider_crash(0); }\n' >$T/trap.c
$CC -o $T/trap $T/trap.c $T/libnested.a || { echo "FAIL trap link"; exit 1; }
$T/trap 2>$T/trap.err
code=$?
[ $code -eq 101 ] || { echo "FAIL trap exit code $code"; exit 1; }
grep -q 'division by zero (lib:' $T/trap.err || { echo "FAIL trap message: $(cat $T/trap.err)"; exit 1; }
# an edit compiles the module it changed, not the library; --release compiles the module as one; both are cached
mkdir -p $T/src
cp compiler/tests/export/*.ei $T/src/
cp -R compiler/tests/export/lib $T/src/
nobj() { find $T/cache/obj -type f | wc -l | tr -d ' '; }
lib() { EIDER_CACHE=$T/cache $E build --lib "$@" $T/src/nested.ei -o $T/again >$T/again.log 2>&1 || { echo "FAIL build --lib $*:"; cat $T/again.log; exit 1; }; }
if [ $so = so ]; then
  lib; n0=$(nobj)
  lib; [ "$(nobj)" = "$n0" ] || { echo "FAIL a library that did not change was compiled again"; exit 1; }
  sed 's/^export fn crash/fn unused_here(x: i32) -> i32 { x +% 7 }\n\n&/' compiler/tests/export/nested.ei >$T/src/nested.ei
  printf '\nexport fn added(x: i32) -> i32 { x +%% 7 }\n' >>$T/src/nested.ei
  lib; n1=$(($(nobj) - n0))
  [ $n1 -ge 1 ] && [ $n1 -le 2 ] || { echo "FAIL an edit to nested.ei compiled $n1 units, not its own and the exports'"; exit 1; }
  lib --release; [ $(($(nobj) - n0 - n1)) = 1 ] || { echo "FAIL --release: not one unit"; exit 1; }
fi
rm -rf $T
echo "ok   export: eiderc build --lib (records, nested records, an imported module's export, externs inside exports; C and C++ headers, two in one C file, two with a record of one name; static + shared; traps exit 101)"
