# Damaged manifests, and the cache around them (run.sh; `both` and `ck` are in lib.sh)
. tests/manifest/lib.sh

# ---- a damaged manifest is no manifest
d=$work/d
mkdir -p "$d"
printf 'fn main() uses io {\n    print("damage")\n}\n' > "$d/main.ei"
printf 'fn main() uses io {\n    print("the other")\n}\n' > "$d/other.ei"
both "$d" build other.ei -o prog; ck miss "damage: the other program"
othermf=$(find "$C/man" -type f)
cp "$othermf" "$work/other.manifest"
both "$d" build main.ei -o prog; ck miss "damage: the first build"
mf=$(find "$C/man" -type f ! -path "$othermf")
[ -f "$mf" ] || { echo "FAIL manifest: damage: no manifest to damage"; fail=1; mf=$work/none; }
cp "$mf" "$work/good.manifest"
size=$(wc -c < "$mf" | tr -d ' ')
for how in cut empty byte text other line; do
  case $how in
    cut) head -c $((size / 2)) "$work/good.manifest" > "$mf" ;;
    empty) : > "$mf" ;;
    byte) sed '2s/[0-9a-f]\([0-9a-f]*\)$/X\1/' "$work/good.manifest" > "$mf" ;;
    text) { cat "$work/good.manifest"; echo "more"; } > "$mf" ;;
    other) cp "$work/other.manifest" "$mf"; find "$C/bin" -type f -exec touch {} + ;; # (just used: not this program's to replace)
    line) grep -v '^c' "$work/good.manifest" > "$mf" ;;
  esac
  if [ $how != other ] && same "$mf" "$work/good.manifest"; then echo "FAIL manifest: damage ($how): the test did not change the manifest"; fail=1; fi
  both "$d" build main.ei -o prog; ck miss "a damaged manifest ($how)"; ran "damage" "a damaged manifest ($how)"
  same "$mf" "$work/good.manifest" || { echo "FAIL manifest: damage ($how): the build did not write the manifest again"; fail=1; }
  both "$d" build main.ei -o prog; ck hit "after a damaged manifest ($how)"
done
ok "a manifest cut short, emptied, changed, extended, missing a line, or another program's: a full build and a good manifest again"

# ---- the cache
# two hours ago, for `touch -t` (GNU date, or BSD's)
ago=$(date -d '2 hours ago' +%Y%m%d%H%M 2> /dev/null || date -v-2H +%Y%m%d%H%M)
rm -rf "$C/bin"
both "$d" build main.ei -o prog; ck miss "the linked program removed from the cache"; ran "damage" "the linked program removed"
both "$d" build main.ei -o prog; ck hit "after the program is linked again"
rm -rf "$C/obj"
both "$d" build main.ei -o prog; ck hit "the objects removed, the program there"
EIDER_CACHE="$C" "$eiderc" cache size > "$work/size" 2>&1
grep -q "^man  *$(nman) files" "$work/size" || { echo "FAIL manifest: cache size does not count the manifests: $(cat "$work/size")"; fail=1; }
find "$C/man" "$C/bin" -type f -exec touch -t "$ago" {} +
EIDER_CACHE="$C" EIDER_CACHE_MAX=1 "$eiderc" cache trim > /dev/null 2>&1
[ "$(nman)" = 0 ] || { echo "FAIL manifest: cache trim left $(nman) manifests not used for two hours"; fail=1; }
both "$d" build main.ei -o prog; ck miss "after a trim"
EIDER_CACHE="$C" "$eiderc" cache clean > /dev/null 2>&1
[ "$(nman)" = 0 ] || { echo "FAIL manifest: cache clean left $(nman) manifests"; fail=1; }
# a hit marks the units' objects used when the manifest was last marked more than five minutes ago
both "$d" build main.ei -o prog; ck miss "after a clean"
find "$C/obj" "$C/bin" "$C/man" -type f -exec touch -t "$ago" {} +
both "$d" build main.ei -o prog; ck hit "entries not used for two hours"
EIDER_CACHE="$C" EIDER_CACHE_MAX=1 "$eiderc" cache trim > /dev/null 2>&1
[ "$(nman)" = 1 ] && [ -n "$(find "$C/obj" -type f)" ] && [ -n "$(find "$C/bin" -type f)" ] || { echo "FAIL manifest: a trim right after a hit removed the manifest, the objects or the program of that build"; fail=1; }
# off switches: no manifest is written
C=$work/cache.off
(cd "$d" && EIDER_CACHE="$C" EIDER_MANIFEST=0 "$eiderc" build main.ei -o prog && EIDER_CACHE="$C" EIDER_MANIFEST=off "$eiderc" build main.ei -o prog && EIDER_CACHE=off "$eiderc" build main.ei -o prog) || { echo "FAIL manifest: a build with the manifest or the cache off"; fail=1; }
[ "$(nman)" = 0 ] && [ -d "$C/bin" ] || { echo "FAIL manifest: EIDER_MANIFEST=0 wrote $(nman) manifests"; fail=1; }
same_program "$d/prog" "$work/r.bin" || { echo "FAIL manifest: the program built with the cache off differs"; fail=1; }
ok "the cache: a program that is gone is built again, objects are not needed, size counts manifests, trim and clean remove them, a hit marks its entries used, EIDER_MANIFEST=0 and EIDER_CACHE=off write none"

# eight builds at once into an empty cache (--no-opt: each compiles the C core, which takes four times as long optimized)
both "$d" build --no-opt main.ei -o prog; ck any "before eight concurrent builds"
C=$work/cache.par
for i in 1 2 3 4 5 6 7 8; do
  (cd "$d" && EIDER_CACHE="$C" "$eiderc" build --no-opt main.ei -o "par$i" > "$work/par$i.log" 2>&1 || echo "$i: exit $?" >> "$work/par.fail") &
done
wait
[ ! -f "$work/par.fail" ] || { echo "FAIL manifest: a concurrent build failed: $(cat "$work/par.fail")"; fail=1; }
for i in 1 2 3 4 5 6 7 8; do same_program "$d/par$i" "$work/r.bin" || { echo "FAIL manifest: concurrent build $i made another program"; fail=1; }; done
[ "$(nman)" = 1 ] || { echo "FAIL manifest: eight builds of one program should leave 1 manifest, not $(nman)"; fail=1; }
[ -z "$(ls "$C/tmp")" ] || { echo "FAIL manifest: concurrent builds left work directories"; fail=1; }
both "$d" build --no-opt main.ei -o prog; ck hit "after eight concurrent builds"
ok "eight builds at once into an empty cache: every program right, one whole manifest, then a hit"

finish
