#!/bin/sh
# Build an Eider library, link a C program against it (static and shared), compare output.
# EIDER=<compiler> picks the compiler (default: scripts/ei, the seed's eiderc).
cd "$(dirname "$0")/../.." || exit 1
E=${EIDER:-scripts/ei}
T=$(mktemp -d)
cp tests/export/mathlib.ei tests/export/driver.c "$T/"
$E build --lib "$T/mathlib.ei" -o "$T/mathlib" >/dev/null || { echo "FAIL build --lib"; exit 1; }
CC=${CC:-cc}
want="42
11
1
hello from eider
3
héllo 6
ababab! 7
[] 0
7 0 255 4
0 4
1
42 second
2042"
$CC -std=c11 -Wall -I"$T" -o "$T/d_static" "$T/driver.c" "$T/libmathlib.a" || { echo "FAIL static link"; exit 1; }
# (C's printf ends lines with \r\n on Windows, and a DLL is found on the PATH)
got=$("$T/d_static" | tr -d "\r")
[ "$got" = "$want" ] || { echo "FAIL static output: $got"; exit 1; }
# (by its file: `-lmathlib` can take the archive, as on Windows and macOS)
so=$T/libmathlib.so; [ -f "$so" ] || so=$T/libmathlib.dll
$CC -std=c11 -Wall -I"$T" -o "$T/d_shared" "$T/driver.c" "$so" || { echo "FAIL shared link"; exit 1; }
got=$(PATH="$T:$PATH" LD_LIBRARY_PATH="$T" "$T/d_shared" | tr -d "\r")
[ "$got" = "$want" ] || { echo "FAIL shared output: $got"; exit 1; }
# the shared library shows its exports and nothing else, and calls its own functions where the program has one of the same name (#385)
case "$(uname -s)" in
  Linux) nm -D --defined-only "$T/libmathlib.so" | awk '{ print $NF }' ;;
  Darwin) nm -gU "$T/libmathlib.so" | awk '{ sub(/^_/, "", $NF); print $NF }' ;;
  *) for o in llvm-objdump objdump; do command -v $o >/dev/null && { $o -p "$T/libmathlib.dll" | tr -d '\r' | awk '/^Export Table|Ordinal\/Name/ { on = 1; next } on && /^$/ { exit } on && ($1 ~ /^[0-9]+$/ || $1 == "[") { print $NF }'; break; }; done ;;
esac | sort > "$T/shown"
grep -o '\beider_[A-Za-z_0-9]*(' "$T/mathlib.h" | tr -d '(' | sort -u > "$T/offered"
cmp -s "$T/shown" "$T/offered" || { echo "FAIL the shared library shows (<), offers (>):"; diff "$T/shown" "$T/offered" | head -20; exit 1; }
if [ -n "$(command -v nm)" ] && case "$(uname -s)" in Linux|Darwin) true ;; *) false ;; esac; then
  cat > "$T/same.c" <<'EOT'
#include <stdio.h>
#include "mathlib.h"
void ei_export_free(void *p) { (void)p; puts("the program's function"); }
int main(void) {
    eider_string s = eider_echo("own", 3);
    puts(s.ptr);
    eider_free(s.ptr);
    return 0;
}
EOT
  r=; [ "$(uname -s)" = Linux ] && r=-rdynamic
  $CC $r -I"$T" -o "$T/same" "$T/same.c" "$so" || { echo "FAIL same name link"; exit 1; }
  got=$(LD_LIBRARY_PATH="$T" DYLD_LIBRARY_PATH="$T" "$T/same")
  [ "$got" = own ] || { echo "FAIL same name: the library calls $got"; exit 1; }
fi
# --no-opt: the library unoptimized, so another one (#306)
cp "$T/libmathlib.a" "$T/opt.a"
$E build --lib --no-opt "$T/mathlib.ei" -o "$T/mathlib" >/dev/null || { echo "FAIL build --lib --no-opt"; exit 1; }
[ "$(cksum < "$T/opt.a")" != "$(cksum < "$T/libmathlib.a")" ] || { echo "FAIL --no-opt: the library is optimized"; exit 1; }
$CC -std=c11 -Wall -I"$T" -o "$T/d_noopt" "$T/driver.c" "$T/libmathlib.a" || { echo "FAIL --no-opt link"; exit 1; }
[ "$("$T/d_noopt" | tr -d "\r")" = "$want" ] || { echo "FAIL --no-opt output"; exit 1; }
# what an archive needs besides itself is printed (tests/crypto/run.sh); nothing when it needs nothing (#375)
$E build --lib "$T/mathlib.ei" -o "$T/mathlib" | grep -q "^link with" && { echo "FAIL link with: mathlib needs nothing"; exit 1; }
# the header must also be valid C++
if command -v c++ >/dev/null; then
  printf '#include "mathlib.h"\nint main(){return eider_add(1,2)==3?0:1;}\n' > "$T/t.cpp"
  c++ -I"$T" -o "$T/d_cpp" "$T/t.cpp" "$T/libmathlib.a" || { echo "FAIL c++ link"; exit 1; }
  "$T/d_cpp" || { echo "FAIL c++ run"; exit 1; }
fi
# a trap inside the library terminates the process with exit code 101
cat > "$T/trap.c" <<'EOT'
#include "mathlib.h"
int main(void) { return eider_checked_div(1, 0); }
EOT
$CC -I"$T" -o "$T/d_trap" "$T/trap.c" "$T/libmathlib.a" && "$T/d_trap" 2>/dev/null
[ $? -eq 101 ] || { echo "FAIL trap exit code"; exit 1; }
# a C caller's mistakes with text, bytes and handles are traps too
cat > "$T/misuse.c" <<'EOT'
#include "mathlib.h"
int main(int argc, char **argv) {
    (void)argv;
    switch (argc) {
        case 1: eider_echo("a\xff", 2); break;
        case 2: eider_echo("a\0b", 3); break;
        case 3: eider_counter_total(0); break;
        default: eider_count(0, 3);
    }
    return 0;
}
EOT
$CC -I"$T" -o "$T/misuse" "$T/misuse.c" "$T/libmathlib.a" || { echo "FAIL misuse link"; exit 1; }
for a in "" "1" "1 2" "1 2 3"; do
  "$T/misuse" $a 2>>"$T/misuse.err"
  [ $? -eq 101 ] || { echo "FAIL misuse '$a': no trap"; exit 1; }
done
[ "$(grep -c "isn't valid UTF-8\|null handle\|null pointer with a length" "$T/misuse.err")" = 4 ] || { echo "FAIL misuse messages:"; cat "$T/misuse.err"; exit 1; }
# nothing leaks, and one handle may be used by several threads (the sanitizers' libraries: Linux qualification)
if [ "${EIDER_SANITIZERS:-0}" = 1 ] && [ "$(uname -s)" = Linux ]; then
  for s in address,undefined thread; do
    mkdir "$T/san"
    cp tests/export/mathlib.ei "$T/san"
    $E build --lib --sanitize=$s "$T/san/mathlib.ei" -o "$T/san/mathlib" >"$T/san/log" 2>&1 || { echo "FAIL build --lib --sanitize=$s"; cat "$T/san/log"; exit 1; }
    ${EIDER_LLVM_CC:-clang} -g -fsanitize=$s -std=c11 -I"$T/san" -o "$T/san/d" "$T/driver.c" "$T/san/libmathlib.a" || { echo "FAIL $s link"; exit 1; }
    got=$(ASAN_OPTIONS=detect_leaks=1 "$T/san/d" 2>"$T/san/err") || { echo "FAIL $s:"; cat "$T/san/err"; exit 1; }
    [ "$got" = "$want" ] || { echo "FAIL $s output: $got"; exit 1; }
    rm -rf "$T/san"
  done
fi
sh tests/export/callback/run.sh "$E" || exit 1
echo "ok   tests/export (C and C++ consumers, static + shared)"
rm -rf "$T"
