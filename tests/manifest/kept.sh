# What a build keeps for the next one after an edit: the graph, units and checks (run.sh; `both` and `ck` are in lib.sh)
. tests/manifest/lib.sh

# the graph (`eiderc graph`, "C8.138"): the program's key changes with everything the program can reach, and with nothing else
g=$work/graph; mkdir -p "$g"
cat > "$g/lib.ei" <<'I'
type P = { a: i64, b: i64 }
const K: i64 = 7
const T: List[i64] = comptime List[3, 4]
trait Name { fn name(self) -> str }
impl Name for P { fn name(self) -> str { "pee" } }
fn deep(x: i64) -> i64 { x + K + T[0] }
fn used(p: P) -> i64 { deep(p.a) }
fn twice[T](x: T) -> List[T] { List[x] }
fn unused(p: P) -> i64 { p.b * 3 }
I
cat > "$g/main.ei" <<'I'
import "lib.ei" as lib
fn main() uses io {
    let p = lib.P(1, 2)
    print(lib.used(p))
    print(lib.twice(4).len())
    print(p.name())
}
I
cp "$g/lib.ei" "$g/lib.was"; cp "$g/main.ei" "$g/main.was"
gkey() { (cd "$g" && EIDER_CACHE="$C" "$eiderc" graph main.ei 2>&1 | sed -n 's/^program //p'); }
first=$(gkey); [ -n "$first" ] || { echo "FAIL manifest: eiderc graph gives no key"; fail=1; }
ngraph=0
# edited <same|changed> <what> <sed script for lib.ei> [<for main.ei>]
edited() {
  sed "$3" "$g/lib.was" > "$g/lib.ei"; sed "${4:-}" "$g/main.was" > "$g/main.ei"; k=$(gkey); ngraph=$((ngraph + 1))
  if [ -z "$k" ]; then echo "FAIL manifest: the graph of an edited program ($2) can't be made"; fail=1
  elif { [ "$k" = "$first" ] && echo same || echo changed; } | grep -qvx "$1"; then echo "FAIL manifest: the graph's key after an edit ($2) should be: $1"; fail=1; fi
  # ... and built with what the last edit's build left ("C8.141: kept units"), it is the program of a full build
  both "$g" build main.ei -o prog; ck any "$2, built after the edit before it"
}
both "$g" build main.ei -o prog; ck miss "the graph's program"
edited changed "a function two calls down" 's/x + K/x - K/'
edited changed "a constant" 's/i64 = 7/i64 = 8/'
edited changed "a table in the program's data" 's/List\[3, 4\]/List[3, 5]/'
edited changed "a new field" 's/b: i64 }/b: i64, c: i64 }/' 's/P(1, 2)/P(1, 2, 3)/'
edited changed "two fields of one type swapped" 's/a: i64, b: i64 }/b: i64, a: i64 }/'
edited changed "a field's type" 's/a: i64, b: i64 }/a: i64, b: i32 }/;s/p.b \* 3/p.a/'
edited changed "a generic function" 's/List\[x\]/List[x, x]/'
edited changed "the text in a trait's method" 's/pee/poo/'
edited changed "a value in main" '' 's/twice(4)/twice(5)/'
edited same "a function nothing calls" 's/p.b \* 3/p.b * 4/'
edited same "a new function with a text of its own" '$a\
fn more() -> str { "abc" }'
edited same "a comment" 's|^const K.*|& // seven|'
edited same "nothing" ''
[ $fail = 0 ] && ok "the graph: $ngraph edits, each changing the program's key exactly when the program can reach what was edited, and each built right with the units kept from the last"

# kept units ("C8.141"): main.ei is edited and lib.ei's unit is taken from the last build. An entry that says something
# else about it shows that it is (EIDER_KEPT=check stops), and is no harm without the check: there is no such object
nkept=0
# a default method that a type derives is code of the trait's module, which doesn't know the type
k=$work/derived; mkdir -p "$k"
cat > "$k/tr.ei" <<'I'
@[derive]
trait Fields {
    fn names(self) -> List[str] {
        let mut out: List[str] = List.new()
        comptime for f in fields(Self) { out.push(f.name) }
        out
    }
}
impl Fields for i64 { fn names(self) -> List[str] { List.new() } }
I
printf '@[derive(Fields)]\ntype Pair = { w: i64, h: i64 }\nfn mk() -> Pair { Pair(3, 4) }\n' > "$k/ty.ei"
printf 'import "tr.ei" as tr\nimport "ty.ei" as ty\nfn main() uses io { print(ty.mk().names()[0]) }\n' > "$k/main.ei"
both "$k" build main.ei -o prog; ck miss "a derived method"; ran w "a derived method"
sed 's/w: i64, h: i64/h: i64, w: i64/' "$k/ty.ei" > "$k/ty.new" && mv "$k/ty.new" "$k/ty.ei"
both "$k" build main.ei -o prog; ck miss "a derived method, the fields swapped"; ran h "a derived method, the fields swapped"
# again <what>: main.ei edited and built, with a program to compare
again() { nkept=$((nkept + 1)); sed "s/twice(4)/twice($((nkept + 10)))/" "$g/main.was" > "$g/main.ei"; both "$g" build main.ei -o prog; ck miss "$1"; }
again "a unit kept"
ENVS=EIDER_KEPT=check; again "a unit kept, checked"; ENVS=
newest() { find "$C/$1" -type f -exec grep -l "^eiderc $1" {} + | xargs ls -t | head -1; }
keptf=$(newest kept); checksf=$(newest checks)
cp "$keptf" "$work/kept.good"
# entry <awk program>: the good entry with its unit lines ("m <module> <key> <object>") changed, and with the hash
# of its text at the end, as `eiderc` writes it
sum256() { if command -v sha256sum > /dev/null; then sha256sum; else shasum -a 256; fi | cut -d' ' -f1; }
entry() {
  sed '$d' "$work/kept.good" | awk "$1" > "$work/kept"
  h=$({ printf '%s:' "$(wc -c < "$work/kept" | tr -d ' ')"; cat "$work/kept"; } | sum256)
  { cat "$work/kept"; printf '%s' "$h"; } > "$keptf"
}
entry '{ print }'; same "$keptf" "$work/kept.good" || { echo "FAIL manifest: the test does not write a kept entry as eiderc does"; fail=1; }
# (each unit gets the object of the one before it)
entry '/^m /{ h = $4; if (was != "") $4 = was; was = h } { print }'
sed 's/twice(4)/twice(9)/' "$g/main.was" > "$g/main.ei"
if (cd "$g" && EIDER_KEPT=check EIDER_CACHE="$C" "$eiderc" build main.ei -o prog) > "$work/m.out" 2>&1; then echo "FAIL manifest: EIDER_KEPT=check should find a kept unit that differs"; fail=1
elif ! grep -q "the kept unit" "$work/m.out"; then echo "FAIL manifest: EIDER_KEPT=check: $(head -3 "$work/m.out")"; fail=1; fi
entry '/^m /{ $4 = "00112233" } { print }'; again "a kept unit whose object is not there"
rm -rf "$C/obj"; again "all objects gone"
for how in cut empty byte; do
  size=$(wc -c < "$keptf" | tr -d ' ')
  case $how in cut) head -c $((size / 2)) "$keptf" > "$work/kept" ;; empty) : > "$work/kept" ;; byte) sed '2s/ [0-9a-f]\([0-9a-f]*\)$/ X\1/' "$keptf" > "$work/kept" ;; esac
  cp "$work/kept" "$keptf"; again "what is kept is damaged ($how)"
done
# what the checks did ("C8.142"): an error in main.ei is reported as without it, steps that were damaged aren't used
sed 's/twice(4)/twice("4")/' "$g/main.was" > "$g/main.ei"; both "$g" build main.ei -o prog; ck any "an error, with kept checks"
cp "$checksf" "$work/checks.good"
for how in cut empty byte; do
  size=$(wc -c < "$work/checks.good" | tr -d ' ')
  case $how in cut) head -c $((size / 2)) "$work/checks.good" > "$checksf" ;; empty) : > "$checksf" ;; byte) sed '$s/^d\([0-9 ]*\)/d\1 9/;/^d /s/ 2 / 1 /' "$work/checks.good" > "$checksf" ;; esac
  again "the kept checks are damaged ($how)"
done
ENVS=EIDER_KEPT=check; again "units and checks kept again, checked"; ENVS=
[ $fail = 0 ] && ok "kept units: taken from the last build, checked with EIDER_KEPT=check, and generated when their entry or object is damaged or gone"

finish
