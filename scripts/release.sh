#!/bin/sh
# Cut a release of the Eider toolchain and the tools shipped with it
# (docs/site/tooling/releases.md). scripts/ship.sh runs it, with the qualification record of the commit.
#
#   scripts/release.sh [--skip-verify] [--native=<directory>] [--no-binaries]
#
# Runs the release (unit and functional) tests only: proofs and memory safety are scripts/qualify.sh's. RELEASE.toml says
# `qualification = "qualified"` when ship.sh gives it that record, else `"pending"`.
#
# 1. Checks: eider-lang and every sibling (eider-lsp, tree-sitter-eider, eider-profiler;
#    EIDER_LSP, TREE_SITTER_EIDER, EIDER_PROFILER, default $EIDER_SIBLINGS/<name> with
#    EIDER_SIBLINGS defaulting to ..) is present and clean (no uncommitted or untracked
#    files); the versions agree (scripts/version.sh check and check-siblings: one
#    MAJOR.MINOR); each CHANGELOG.md has a section for its version; eiderc and
#    eider-pkg print `<tool> <VERSION>`; scripts/verify.sh ends with ALL GREEN (its tools leg
#    builds and tests the siblings against this checkout) and scripts/selfhost.sh prints
#    SELF-HOSTED. --skip-verify leaves out verify and selfhost, to try the script: the
#    release then says `verified = false` and is not a release.
# 2. Writes target/release/eider-<VERSION>/RELEASE.toml: each component's exact version and
#    commit and the tag it gets, the targets and how they were built, the release key's id.
# 3. Writes target/release/eider-<VERSION>.tar.gz, the source bundle: RELEASE.toml, a README
#    (building all of it with only a C compiler, plus node for regenerating the grammar), and
#    each repository's committed files at that commit (`git archive`; eider-lang without its
#    tests): the seed, core, std, the compiler, scripts, eider-pkg, eider-doc, the packages
#    and the docs, and the siblings' sources.
# 4. Takes the toolchain packages from the directory --native: what scripts/release-native.sh made on Linux, macOS and Windows, where
#    they were tested too. Each has to be of this very commit and match the SHA-256 its .toml says. Without the option it makes the
#    Linux ones itself. The toolchain archive eider-<VERSION>-<target>.tar.gz holds eider-<VERSION>-<target>/: bin/{eiderc, eider-pkg,
#    eider-doc, eider}, core/, std/, compiler/ (the compiler's sources without its tests: the eiderc package, which eider-lsp imports
#    from the toolchain it is built with), packages/crypto (the crypto package, `[deps.crypto] toolchain = true`) and lib/crypto/
#    awslc-noasm/ (AWS-LC built for the target, `libeider_crypto.a`: what a program that imports crypto links, compiler/driver.ei
#    shipped_backend), VERSION, LICENSE, toolchain.toml and README.md; `eider` alone is eider-<VERSION>-<target>.
# 5. Collects the release's files in target/release/assets/v<VERSION>/, what publish.sh
#    uploads and a release directory `eider` installs from (EIDER_RELEASES=file://<assets>):
#    the archives, the eider binaries, the source bundle, RELEASE.toml, install.sh, install.ps1, and
#    SHA256SUMS over all of them. publish.sh adds SHA256SUMS.minisig.
# Its archives and the Linux ones are reproducible: sorted, owner 0, normalized modes, every mtime the
# eider-lang commit's time, gzip -n (GNU tar). --no-binaries stops after step 3.
cd "$(dirname "$0")/.." || exit 1
here=$(pwd -P)
skip_verify=
binaries=1
native=
while [ $# -gt 0 ]; do
  case $1 in
    --skip-verify) skip_verify=1; shift ;;
    --no-binaries) binaries=; shift ;;
    --native=?*) native=${1#*=}; shift ;;
    *) echo "usage: scripts/release.sh [--skip-verify] [--native=<directory>] [--no-binaries]" >&2; exit 2 ;;
  esac
done
die() { echo "release: $*" >&2; exit 1; }
V=$(tr -d ' \n' < VERSION)
S=${V%.*}
sibs=${EIDER_SIBLINGS:-$here/..}

# ---- the packages
nfield() { sed -n "s/^$2 = \"\([^\"]*\)\".*/\1/p" "$native/$1.toml"; }
TARGETS=
take_packages() { # checks what is in $native
  for f in "$native"/*.toml; do
    [ -f "$f" ] || die "$native has no packages (scripts/release-native.sh)"
    t=$(basename "$f" .toml)
    case $t in linux-x86_64|linux-aarch64|macos-aarch64) x= ;; windows-x86_64) x=.exe ;; *) die "$f: unknown target $t" ;; esac
    [ "$(nfield $t commit)" = "$(git rev-parse HEAD)" ] || die "$t was built from $(nfield $t commit), not from this commit"
    for p in "archive:sha256:eider-$V-$t.tar.gz" "eider:sha256_eider:eider-$V-$t$x"; do
      file=${p##*:}; k=${p#*:}; k=${k%%:*}
      [ "$(nfield $t ${p%%:*})" = "$file" ] && [ -f "$native/$file" ] || die "$t: no $file in $native"
      [ "$(sha256sum "$native/$file" | cut -d" " -f1)" = "$(nfield $t $k)" ] || die "$t: $file is not the file that was built and tested (its SHA-256 differs)"
    done
    TARGETS="$TARGETS $t"
  done
  for t in linux-x86_64 linux-aarch64; do case " $TARGETS " in *" $t "*) ;; *) die "$native has no package for $t (scripts/release-native.sh on Linux)" ;; esac; done
}
[ -z "$native" ] || [ -n "$binaries" ] || die "--native with --no-binaries"
[ -z "$native" ] || take_packages

# ---- the components
dir_of() {
  case $1 in
    eider-lang) echo "$here" ;;
    eider-lsp) d=${EIDER_LSP:-$sibs/eider-lsp} ;;
    tree-sitter-eider) d=${TREE_SITTER_EIDER:-$sibs/tree-sitter-eider} ;;
    eider-profiler) d=${EIDER_PROFILER:-$sibs/eider-profiler} ;;
  esac
  [ "$1" = eider-lang ] || { [ -d "$d" ] && (cd "$d" && pwd -P); }
}
COMPONENTS="eider-lang eider-lsp tree-sitter-eider eider-profiler"
for c in $COMPONENTS; do
  d=$(dir_of $c)
  [ -n "$d" ] && [ -f "$d/VERSION" ] || die "$c: no repository with a VERSION (set EIDER_SIBLINGS, or EIDER_LSP, TREE_SITTER_EIDER, EIDER_PROFILER); the tools are released together"
  git -C "$d" rev-parse --verify -q HEAD >/dev/null || die "$c: $d is not a git repository with a commit"
  [ -z "$(git -C "$d" status --porcelain)" ] || { git -C "$d" status --short | head -10 >&2; die "$c: $d has uncommitted or untracked files"; }
done
export EIDER_LSP="$(dir_of eider-lsp)" TREE_SITTER_EIDER="$(dir_of tree-sitter-eider)" EIDER_PROFILER="$(dir_of eider-profiler)"

# ---- versions
sh scripts/version.sh check || die "the versions in this checkout disagree (scripts/version.sh check)"
sh scripts/version.sh check-siblings || die "a sibling's version disagrees (scripts/version.sh check-siblings)"
for c in $COMPONENTS; do
  d=$(dir_of $c); cv=$(tr -d ' \n' < "$d/VERSION")
  grep -q "^## $cv\$" "$d/CHANGELOG.md" 2>/dev/null || die "$c: CHANGELOG.md has no \`## $cv\` section"
done
scripts/ei --help >/dev/null || die "cannot build target/eiderc"
got=$(target/eiderc --version)
[ "$got" = "eiderc $V" ] || die "target/eiderc prints \`$got\`, not \`eiderc $V\`: rebuild it (rm target/eiderc)"
got=$(scripts/eider-pkg --version)
[ "$got" = "eider-pkg $V" ] || die "eider-pkg prints \`$got\`, not \`eider-pkg $V\`"
key_id=$(sed -n 's/^pub const KEY_ID: str = "\(.*\)"$/\1/p' packages/eider/release_key.ei)
if [ -n "$binaries" ] && [ "$key_id" = 0000000000000000 ]; then
  die "packages/eider/release_key.ei has no release key yet: sh scripts/release-key.sh, then commit it"
fi

# ---- green
# A verify that ended ALL GREEN for this very state (the commit, the siblings' commits, the
# toolchain: scripts/verify-stamp.sh) is reused, not repeated. Nothing is
# reused from a dirty tree. The release's own build below is always from scratch.
if [ -z "$skip_verify" ]; then
  # a release runs the unit and functional tests; proofs and memory safety are scripts/qualify.sh's
  export VERIFY_SCOPE=release EIDER_SANITIZERS=0
  if sh scripts/verify-stamp.sh check; then
    echo "release: scripts/verify.sh already ended ALL GREEN for this commit, the siblings and the toolchain (target/verify-green.log): not repeated"
    cp target/verify-green.log target/release-verify.log
  else
    echo "release: the earlier verify is $(sh scripts/verify-stamp.sh why verify)"
    echo "release: sh scripts/verify.sh (the full matrix, with the siblings)"
    sh scripts/verify.sh > target/release-verify.log 2>&1
    tail -1 target/release-verify.log | grep -q "^ALL GREEN" || { grep "^FAIL" target/release-verify.log >&2; die "verify is not ALL GREEN (target/release-verify.log)"; }
  fi
  grep "^skip" target/release-verify.log | sed 's/^/release: verify skipped: /'
  # a release is built from a run in which no leg was skipped: a skipped leg hides what it
  # would have found (the eider leg skipped for lack of AWS-LC hid a failing expectation)
  if grep "^skip" target/release-verify.log | grep -v "^skip debug" | grep -qv "^skip crypto (\(openssl\|libressl\|boringssl\|awslc-fips\))"; then
    die "verify skipped a leg (above): a release needs every leg to run (scripts/release-env/README.md)"
  fi
  grep -q "^ok   tools" target/release-verify.log || die "verify did not build and test the siblings (its tools leg)"
  grep -q "^ok   eider" target/release-verify.log || die "verify did not run the eider leg"
  grep -q "^ok   crypto" target/release-verify.log || die "verify did not run the crypto leg"
  grep -q "^ok   clang [0-9]* (" target/release-verify.log || die "verify did not run the llvms leg (programs built with other clang versions: sh scripts/clang-matrix.sh --fetch)"
  grep -q "^ok   seed" target/release-verify.log || die "verify did not build the compiler from the seed and the previous release (its seed leg)"
  verified=true
else
  echo "release: --skip-verify: not running verify.sh; this is not a release"
  verified=false
fi

# ---- RELEASE.toml
out=target/release
name=eider-$V
B=$out/$name
rm -rf "$B" "$B.tar.gz"
mkdir -p "$B"
epoch=$(git log -1 --format=%ct HEAD)
# the backend programs are built with: LLVM, the only one (U23; the driver asks for clang,
# $EIDER_LLVM_CC); eider warns when clang 17+ is missing
backend=llvm
# the clang versions programs were built with in the verify run: the llvms leg's (`ok   clang
# N (X.Y.Z)`) and the clang on PATH, which every other leg uses (docs/site/tooling/llvm.md)
clang_tested=
if [ "$verified" = true ]; then
  clang_tested=$({ sed -n 's/^ok   clang [0-9]* (\([0-9.]*\)).*/\1/p' target/release-verify.log; "${EIDER_LLVM_CC:-clang}" --version 2>/dev/null | sed -n 's/.*clang version \([0-9][0-9.]*\).*/\1/p' | head -1; } | sort -uV | sed 's/.*/"&"/' | paste -sd, - | sed 's/,/, /g')
fi
if [ -n "$binaries" ] && [ -z "$native" ]; then
  sh scripts/release-native.sh || die "the Linux packages (scripts/release-native.sh)"
  native=$here/target/release/native; take_packages
fi
{
  echo "# RELEASE.toml: the components of Eider $V, released together (docs/site/tooling/releases.md)."
  echo "# Every component has the toolchain's MAJOR.MINOR; PATCH versions are each component's own."
  echo
  echo "[release]"
  echo "version = \"$V\""
  echo "series = \"$S\""
  echo "date = \"$(git log -1 --format=%cs HEAD)\""
  echo "verified = $verified"
  # the memory-safety claim is the qualification record's (scripts/qualify.sh); scripts/ship.sh names one
  # that says `qualified` for this commit in EIDER_QUALIFICATION
  if [ -n "$EIDER_QUALIFICATION" ] && [ "$(sed -n 1p "$EIDER_QUALIFICATION" 2>/dev/null)" = "result: qualified" ] && grep -q "^eider-lang $(git rev-parse HEAD)\$" "$EIDER_QUALIFICATION"; then
    echo "qualification = \"qualified\""
  else
    echo "qualification = \"pending\""
  fi
  echo "backend = \"$backend\""
  [ -z "$clang_tested" ] || echo "clang_tested = [$clang_tested]   # the clang versions programs were built and tested with (scripts/clang-matrix.sh)"
  echo "release_key = \"$key_id\"   # minisign key id of SHA256SUMS.minisig (packages/eider/release.pub)"
  for c in $COMPONENTS; do
    d=$(dir_of $c); cv=$(tr -d ' \n' < "$d/VERSION")
    echo
    echo "[component.$c]"
    echo "version = \"$cv\""
    echo "commit = \"$(git -C "$d" rev-parse HEAD)\""
    echo "tag = \"v$cv\""
    case $c in
      eider-lang) echo "contains = [\"eiderc\", \"core\", \"std\", \"eider-pkg\", \"eider-doc\", \"eider\", \"docs\"]" ;;
    esac
  done
  for t in $TARGETS; do echo; grep -v "^commit = \|^sha256" "$native/$t.toml"; done
} > "$B/RELEASE.toml"

# ---- the sources
for c in $COMPONENTS; do
  d=$(dir_of $c)
  if [ $c = eider-lang ]; then
    # everything but the tests (the bundle builds; development and verify use the repositories)
    git -C "$d" archive --format=tar --prefix="$c/" HEAD -- . ':(exclude)tests' ':(exclude)compiler/tests' ':(exclude).claude' | tar -C "$B" -xf -
  else
    git -C "$d" archive --format=tar --prefix="$c/" HEAD | tar -C "$B" -xf -
  fi
done

# ---- README
doc_line="eider-doc: not in this release (packages/doc is missing)"
if [ -f "$B/eider-lang/packages/doc/eider.toml" ]; then
  dm=$(sed -n 's/^main = "\(.*\)"$/\1/p' "$B/eider-lang/packages/doc/eider.toml" | head -1)
  doc_line="scripts/ei build packages/doc/${dm:-main.ei} -o target/eider-doc   # eider-doc; eider-doc --version"
fi
cat > "$B/README.md" <<EOF
# Eider $V

The Eider toolchain and the tools shipped with it, released together (RELEASE.toml has each
component's version and commit). Every component has the toolchain's MAJOR.MINOR ($S);
PATCH versions are each component's own. Before 1.0 a MINOR may break compatibility:
packages say \`eider = "$S"\` in their eider.toml (or a range that accepts it, such as
\`">=$S"\`), and the compiler refuses a toolchain the package does not accept (E0811).

| Directory | Version | What |
|---|---|---|
| eider-lang/ | $V | the language: the compiler (eiderc; its seed, seed/eiderc.wasm, with the translator seed/wasm2c.c), core, std, eider-pkg, eider-doc, eider, the packages, scripts, docs |
| eider-lsp/ | $(tr -d ' \n' < "$B/eider-lsp/VERSION") | the language server (LSP) |
| tree-sitter-eider/ | $(tr -d ' \n' < "$B/tree-sitter-eider/VERSION") | the tree-sitter grammar (Neovim and others) |
| eider-profiler/ | $(tr -d ' \n' < "$B/eider-profiler/VERSION") | profiles of Eider programs |

Prebuilt toolchains ($(echo $TARGETS | sed "s/ /, /g")) are the release's
eider-$V-<target>.tar.gz files; \`eider toolchain install $V\` installs one
(eider-lang/docs/site/tooling/eider.md).

## Building

Needs a C11 compiler (\`cc\`, or \`\$CC\`) and a POSIX system with threads to build the
compiler, and clang 17 or newer to build programs with it (tested with the versions
RELEASE.toml lists as \`clang_tested\`; the tools are Eider programs);
node for regenerating or testing the grammar. The tools take the toolchain from
\`EIDER_TOOLCHAIN\` (else the installed release \`eider\` picks): point it at ../eider-lang.

\`\`\`sh
cd eider-lang
scripts/ei --version              # builds target/eiderc (from the seed: cc, then clang): eiderc $V
scripts/eider-pkg --version       # builds target/eider-pkg (Eider, with that eiderc): eider-pkg $V
$doc_line
scripts/ei run examples/fib.ei    # a program
cd ../eider-lsp
EIDER_TOOLCHAIN=../eider-lang sh scripts/build.sh   # target/bin/eider-lsp (checks it is Eider $S.x)
target/bin/eider-lsp --version
cd ../eider-profiler
EIDER_TOOLCHAIN=../eider-lang sh scripts/build.sh   # eider-profiler (checks it is Eider $S.x)
cd ../tree-sitter-eider
cc -shared -fPIC -O2 -I src -o eider.so src/parser.c src/scanner.c   # the parser: cc only
npm install && npx tree-sitter test                                    # node: regenerate, test
\`\`\`

\`sh scripts/previous.sh fetch\` first makes that faster: the previous release's eiderc, checked
against seed/previous.txt, then builds the compiler. Without it \`scripts/ei\` starts from the
seed, the compiler as WebAssembly, translated to
C by seed/wasm2c.c and compiled with only the C compiler (then, with clang, natively from
compiler/): the bundle needs no earlier Eider. The compiler from its Eider sources:
\`scripts/ei build compiler/main.ei -o target/eiderc-next\`, and \`sh scripts/selfhost.sh\`
rebuilds it from itself until it reproduces itself.

The tests are not in the bundle: develop and verify from the repositories at the tags in
RELEASE.toml (eider-lang's docs/site/tooling/releases.md).
EOF

# reproducible archives: tarball <dir under $out> <file>
tarball() {
  tar -C "$out" --sort=name --mtime="@$epoch" --owner=0 --group=0 --numeric-owner --format=gnu \
    --mode='u+rwX,go+rX,go-w' -cf - "$1" | gzip -n -9 > "$2" || die "tar failed (GNU tar is needed)"
}
tarball "$name" "$B.tar.gz"
sum=$(sha256sum "$B.tar.gz" 2>/dev/null || shasum -a 256 "$B.tar.gz")
echo "release: $B.tar.gz ($(wc -c < "$B.tar.gz" | tr -d ' ') bytes, sha256 ${sum%% *})"

# ---- the assets
A=$out/assets/v$V
if [ -n "$binaries" ]; then
  rm -rf "$out/assets"
  mkdir -p "$A"
  for t in $TARGETS; do cp "$native/$(nfield $t archive)" "$native/$(nfield $t eider)" "$A/" || die "$t"; done
  cp "$B.tar.gz" "$B/RELEASE.toml" "$A/"
  cp install.sh install.ps1 "$A/"
  (cd "$A" && for f in $(ls | sort); do case $f in SHA256SUMS*) ;; *) sha256sum "$f" ;; esac; done) > "$out/SHA256SUMS" && mv "$out/SHA256SUMS" "$A/SHA256SUMS"
  echo "release: $A:"
  (cd "$A" && ls -l | sed -n '2,$p' | awk '{ printf "  %10s  %s\n", $5, $9 }')
fi

echo "release: $B/RELEASE.toml"
sed -n '/^\[component/,$p' "$B/RELEASE.toml" | sed 's/^/  /'
echo
if [ "$verified" != true ]; then
  echo "Not verified (--skip-verify): this is not a release; do not sign, tag or publish it."
else
  echo "Verified. scripts/ship.sh adds the qualification record and the notes, and scripts/publish.sh signs and publishes."
fi
