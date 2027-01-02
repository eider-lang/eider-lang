# Every kind of input of a build, and errors (run.sh; `both` and `ck` are in lib.sh)
. tests/manifest/lib.sh

both "$p" build main.ei -o prog; ck miss "the first build"; ran "util one" "the first build"
[ "$(nman)" = 1 ] || { echo "FAIL manifest: the first build should leave 1 manifest, not $(nman)"; fail=1; }
both "$p" build main.ei -o prog; ck hit "an unchanged program"; ran "util one" "an unchanged program"
both "$p" build main.ei -o prog -j 1; ck hit "-j"
ENVS="EIDER_JOBS=1 TMPDIR=$work"; both "$p" build main.ei -o prog; ck hit "EIDER_JOBS and TMPDIR"; ENVS=
(cd "$p" && EIDER_CACHE="$C" "$eiderc" build main.ei -o other/deep/prog2) && same "$p/other/deep/prog2" "$work/m.bin" || { echo "FAIL manifest: a hit with another -o"; fail=1; }
touch "$p/main.ei" "$p/util.ei"
both "$p" build main.ei -o prog; ck hit "sources touched, not changed"
ok "an unchanged program is served from the manifest (also with -j, EIDER_JOBS, TMPDIR, another -o, touched sources)"

# ---- every kind of input
printf 'select 2\n' > "$p/data/q.txt"
both "$p" build main.ei -o prog; ck miss "an embedded file changed"
[ "$("$work/m.bin" | sed -n 3p)" = "select 2" ] || { echo "FAIL manifest: the embedded file's new text is not in the program"; fail=1; }
both "$p" build main.ei -o prog; ck hit "after the embedded file's rebuild"
printf 'fn name() -> str { "util two" }\n' > "$p/util.ei"
both "$p" build main.ei -o prog; ck miss "an imported module changed"; ran "util two" "an imported module changed"
printf 'fn word() -> str { "two" }\n' > "$tc/std/mtest.ei"
both "$p" build main.ei -o prog; ck miss "a std module changed"
[ "$("$work/m.bin" | sed -n 2p)" = "two" ] || { echo "FAIL manifest: the std module's new text is not in the program"; fail=1; }
sed 's/print(Q)/print(Q)\n    print("more")/' "$p/main.ei" > "$p/main.new" && mv "$p/main.new" "$p/main.ei"
both "$p" build main.ei -o prog; ck miss "the entry file changed"
"$work/m.bin" | grep -qx more || { echo "FAIL manifest: the entry file's new text is not in the program"; fail=1; }
both "$p" build main.ei -o prog; ck hit "after those rebuilds"
# an edit that keeps the length
printf 'fn name() -> str { "util 2wo" }\n' > "$p/util.ei"
both "$p" build main.ei -o prog; ck miss "an edit of the same length"; ran "util 2wo" "an edit of the same length"
ok "an edit to the entry file, a module beside it, a std module or an embedded file is a full build"

# an embedded directory: a file changed, a file added
mkdir -p "$p/assets/sub"
printf 'a' > "$p/assets/a.txt"; printf 'bb' > "$p/assets/sub/b.txt"
printf 'const A: List[u8] = comptime embed_dir("assets")\n\nfn main() uses io {\n    print(A.len())\n}\n' > "$p/dir.ei"
both "$p" build dir.ei -o prog; ck miss "embed_dir, the first build"; l1=$("$work/m.bin")
both "$p" build dir.ei -o prog; ck hit "embed_dir, unchanged"
printf 'cc' > "$p/assets/sub/b.txt"
both "$p" build dir.ei -o prog; ck miss "embed_dir, a file changed"
printf 'new' > "$p/assets/sub/c.txt"
both "$p" build dir.ei -o prog; ck miss "embed_dir, a file added"; l2=$("$work/m.bin")
[ "$l1" != "$l2" ] || { echo "FAIL manifest: embed_dir: the added file is not in the program"; fail=1; }
rm "$p/assets/a.txt"
both "$p" build dir.ei -o prog; ck miss "embed_dir, a file removed"
both "$p" build dir.ei -o prog; ck hit "embed_dir, after the rebuilds"
ok "an embedded directory: a file changed, added or removed is a full build"

# a new eider.toml above a file that was in no package: `import util` is then not a module of it
both "$p" build main.ei -o prog; ck hit "before the new eider.toml"
printf '[package]\nname = "app"\nversion = "0.1.0"\nmain = "main.ei"\n' > "$p/eider.toml"
both "$p" build main.ei -o prog; ck any "a new eider.toml above the file"
[ "$(cat "$work/m.rc")" != 0 ] || { echo "FAIL manifest: a new eider.toml above the file should change what the imports mean (the full build fails), and the build passed"; fail=1; }
rm "$p/eider.toml"
both "$p" build main.ei -o prog; ck hit "the eider.toml removed again"
mkdir -p "$work/up/in/src"
printf 'fn main() uses io {\n    print("deep")\n}\n' > "$work/up/in/src/deep.ei"
both "$work/up/in" build src/deep.ei -o prog; ck miss "a file in no package"
both "$work/up/in" build src/deep.ei -o prog; ck hit "a file in no package, unchanged"
printf '[package]\nname = "up"\nversion = "0.1.0"\nmain = "in/src/deep.ei"\nsandbox = true\n' > "$work/up/eider.toml"
both "$work/up/in" build src/deep.ei -o prog; ck miss "a new eider.toml two directories above"
ok "a new eider.toml above a source is seen (the probes that found nothing are recorded)"

# a package: eider.toml is an input
q=$work/q
mkdir -p "$q"
printf '[package]\nname = "app"\nversion = "0.1.0"\nmain = "main.ei"\n' > "$q/eider.toml"
printf 'import app.lib\n\nfn main() uses io {\n    print(lib.name())\n}\n' > "$q/main.ei"
printf 'fn name() -> str { "lib one" }\n' > "$q/lib.ei"
both "$q" build main.ei -o prog; ck miss "a package, the first build"; ran "lib one" "a package"
both "$q" build main.ei -o prog; ck hit "a package, unchanged"
printf '\n[lints]\nescape_copy = "allow"\n' >> "$q/eider.toml"
both "$q" build main.ei -o prog; ck miss "eider.toml changed"
both "$q" build main.ei -o prog; ck hit "a package, after eider.toml's rebuild"
ok "an edit to eider.toml is a full build"
# the toolchain the package asks for is a line of eider.toml: a floor raised above this
# toolchain is refused (E0811), not served from the manifest of the build that accepted it
printf '[package]\nname = "app"\nversion = "0.1.0"\nmain = "main.ei"\neider = ">=0.1.0"\n' > "$q/eider.toml"
both "$q" build main.ei -o prog; ck miss "a patch floor this toolchain meets"
both "$q" build main.ei -o prog; ck hit "the patch floor, unchanged"
printf '[package]\nname = "app"\nversion = "0.1.0"\nmain = "main.ei"\neider = ">=99.0.1"\n' > "$q/eider.toml"
both "$q" build main.ei -o prog; ck any "the patch floor raised above this toolchain"
{ [ "$(cat "$work/m.rc")" != 0 ] && grep -q 'E0811' "$work/m.err"; } || { echo "FAIL manifest: a floor raised above this toolchain should be E0811, and the build gave exit $(cat "$work/m.rc"): $(head -1 "$work/m.err")"; fail=1; }
printf '[package]\nname = "app"\nversion = "0.1.0"\nmain = "main.ei"\neider = ">=0.1.0"\n' > "$q/eider.toml"
both "$q" build main.ei -o prog; ck hit "the patch floor as it was"
ok "a changed \`eider\` floor is a changed eider.toml: E0811 when this toolchain is below it"

# a git dependency: the store's copy, until a .vendor copy shadows it; eider.lock is an input
v=$work/v
h=00112233445566ffeeddccbbaa99887766554433221100ffeeddccbbaa998877
st=$EIDER_HOME/pkg/dep-00112233445566ff
mkdir -p "$v" "$st"
printf '[package]\nname = "app"\nversion = "0.1.0"\nmain = "main.ei"\n\n[deps.dep]\ngit = "file:///nonexistent/dep"\nversion = "1.0.0"\n' > "$v/eider.toml"
printf '# eider.lock: written by `eider-pkg`. Do not edit.\nversion = 1\n\n[[package]]\nname = "dep"\nversion = "1.0.0"\nsource = "git+file:///nonexistent/dep#0123456789abcdef0123456789abcdef01234567"\nhash = "sha256-%s"\ndeps = []\ngrants = []\n' $h > "$v/eider.lock"
printf 'import dep\n\nfn main() uses io {\n    print(dep.where())\n}\n' > "$v/main.ei"
printf '[package]\nname = "dep"\nversion = "1.0.0"\nmain = "dep.ei"\n' > "$st/eider.toml"
printf 'fn where() -> str { "the store" }\n' > "$st/dep.ei"
both "$v" build main.ei -o prog; ck miss "a git dependency, the first build"; ran "the store" "a git dependency"
both "$v" build main.ei -o prog; ck hit "a git dependency, unchanged"
mkdir -p "$v/.vendor/dep"
printf '[package]\nname = "dep"\nversion = "1.0.0"\nmain = "dep.ei"\n' > "$v/.vendor/dep/eider.toml"
printf 'fn where() -> str { "vendored" }\n' > "$v/.vendor/dep/dep.ei"
both "$v" build main.ei -o prog; ck miss "a .vendor copy that shadows the store's"; ran "vendored" "a .vendor copy that shadows the store's"
both "$v" build main.ei -o prog; ck hit "the vendored dependency, unchanged"
printf '\n# a comment\n' >> "$v/eider.lock"
both "$v" build main.ei -o prog; ck miss "eider.lock changed"
ENVS="EIDER_HOME=$work/nohome"; both "$v" build main.ei -o prog; ck miss "EIDER_HOME"; ENVS=
ok "a module that now shadows another (a .vendor copy before the store's) is seen; eider.lock and EIDER_HOME are inputs"

# a symbolic link that now leads elsewhere
ln=$work/ln
mkdir -p "$ln/one" "$ln/two"
for w in one two; do
  printf 'import helper\n\nfn main() uses io {\n    print(helper.name())\n}\n' > "$ln/$w/m.ei"
  printf 'fn name() -> str { "%s" }\n' $w > "$ln/$w/helper.ei"
done
ln -s one "$ln/cur"
both "$ln" build cur/m.ei -o prog; ck miss "through a symbolic link"; ran "one" "through a symbolic link"
both "$ln" build cur/m.ei -o prog; ck hit "through a symbolic link, unchanged"
rm "$ln/cur" && ln -s two "$ln/cur"
both "$ln" build cur/m.ei -o prog; ck miss "the link leads elsewhere"; ran "two" "the link leads elsewhere"
# the same command in another directory is another program
mkdir -p "$work/p2" && cp -R "$p/main.ei" "$p/data" "$work/p2/" && printf 'fn name() -> str { "the other directory" }\n' > "$work/p2/util.ei"
both "$p" build main.ei -o prog; ck hit "before the other directory"
both "$work/p2" build main.ei -o prog; ck miss "another working directory"; ran "the other directory" "another working directory"
ok "a symbolic link that leads elsewhere, and the same command in another directory, are other programs"

# ---- the same output: errors, and a program the lints warn about
both "$p" build main.ei -o prog; ck hit "before the error"
cp "$p/util.ei" "$work/util.keep"
printf 'fn name() -> str { 7 }\n' > "$p/util.ei"
both "$p" build main.ei -o prog; ck any "a type error in a module"
[ "$(cat "$work/m.rc")" = 1 ] && [ -s "$work/m.err" ] || { echo "FAIL manifest: a type error should be reported (exit 1), not exit $(cat "$work/m.rc")"; fail=1; }
rm "$p/util.ei"
both "$p" build main.ei -o prog; ck any "a module that is gone"
[ "$(cat "$work/m.rc")" = 1 ] || { echo "FAIL manifest: a module that is gone should be reported (exit 1), not exit $(cat "$work/m.rc")"; fail=1; }
cp "$work/util.keep" "$p/util.ei"
both "$p" build main.ei -o prog; ck hit "the module as it was"
both "$p" build nosuch.ei -o prog; ck any "a file that is not there"
printf 'fn keep(xs: List[u8]) -> List[u8] {\n    let ys = xs.copy()\n    ys\n}\n\nfn main() uses io {\n    let mut unused: List[u8] = List.new()\n    unused.push(1)\n    print(keep(unused).len())\n}\n' > "$p/warn.ei"
both "$p" build warn.ei -o prog; ck miss "a program the lints warn about"; w1=$(cat "$work/m.err")
both "$p" build warn.ei -o prog; ck hit "a program the lints warn about, unchanged"; w2=$(cat "$work/m.err")
[ "$w1" = "$w2" ] || { echo "FAIL manifest: the build from the manifest prints other text on stderr: '$w2', not '$w1'"; fail=1; }
ok "errors and warnings: the same text and exit code with a manifest present as without"

finish
