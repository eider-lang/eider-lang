#!/bin/sh
# Cut a release of the Eider toolchain and the tools shipped with it
# (docs/site/tooling/releases.md). scripts/publish.sh runs it, then signs and publishes.
#
#   scripts/release.sh [--skip-verify] [--allow-skipped-legs] [--targets "<target>..."] [--native=<directory>] [--no-binaries]
#
# Runs the release (unit and functional) tests only: proofs and memory safety are scripts/qualify.sh's, and
# RELEASE.toml says `qualification = "pending"`.
#
# 1. Checks: eider-lang and every sibling (eider-analyzer, tree-sitter-eider, eider-profiler;
#    EIDER_ANALYZER, TREE_SITTER_EIDER, EIDER_PROFILER, default $EIDER_SIBLINGS/<name> with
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
# 4. For each target (default linux-x86_64 linux-aarch64), builds static binaries with
#    `eiderc build --target <arch>-linux-musl` (clang, lld, and the musl that $EIDER_SYSROOT and
#    $EIDER_SYSROOT_AARCH64 name: scripts/release-env/sysroots.sh): eiderc, eider-pkg, eider-doc,
#    and eider with AWS-LC (its portable build, for the signature checks; sh
#    scripts/fetch-awslc.sh), whose C compiler is scripts/cross-cc.sh. The toolchain archive
#    eider-<VERSION>-<target>.tar.gz holds eider-<VERSION>-<target>/: bin/{eiderc, eider-pkg,
#    eider-doc, eider}, core/, std/, compiler/ (the compiler's sources without its tests: the
#    eiderc package, which eider-analyzer imports from the toolchain it is built with),
#    packages/crypto (the crypto package, `[deps.crypto] toolchain = true`) and lib/crypto/
#    awslc-noasm/ (AWS-LC built for the target, `libeider_crypto.a`: what a program that imports
#    crypto links, compiler/driver.ei shipped_backend; the glue is scripts/crypto-build.sh's),
#    VERSION, LICENSE, toolchain.toml and README.md; `eider` alone is
#    eider-<VERSION>-<target>. Smoke tests: `file` and `readelf` (static, the right machine)
#    on every binary; on a machine of the target's architecture also each --version, and a
#    program built and run with the unpacked toolchain, through eiderc and through eider, and a
#    project with `[deps.crypto] toolchain = true` fetched, built and run with it alone.
#    linux-aarch64 is cross-built, and untested beyond file and readelf until an arm64
#    machine or CI exists (RELEASE.toml says `tested = false`).
#    macOS and Windows: --native names a directory with what scripts/release-native.sh wrote on
#    those systems (the workflow "Native packages"). Each has to be of this very commit and match
#    the SHA-256 its .toml says; it was tested where it was built, and is taken as it is.
# 5. Collects the release's files in target/release/assets/v<VERSION>/, what publish.sh
#    uploads and a release directory `eider` installs from (EIDER_RELEASES=file://<assets>):
#    the archives, the eider binaries, the source bundle, RELEASE.toml, install.sh, and
#    SHA256SUMS over all of them. publish.sh adds SHA256SUMS.minisig.
# Every archive is reproducible: sorted, owner 0, normalized modes, every mtime the
# eider-lang commit's time, gzip -n (GNU tar). --no-binaries stops after step 3.
cd "$(dirname "$0")/.." || exit 1
here=$(pwd -P)
skip_verify=
allow_skipped=
binaries=1
native=
TARGETS="linux-x86_64 linux-aarch64"
while [ $# -gt 0 ]; do
  case $1 in
    --skip-verify) skip_verify=1; shift ;;
    --allow-skipped-legs) allow_skipped=1; shift ;;
    --no-binaries) binaries=; shift ;;
    --native=?*) native=${1#*=}; shift ;;
    --targets) [ $# -ge 2 ] || { echo "release: --targets needs a list" >&2; exit 2; }; TARGETS=$2; shift 2 ;;
    *) echo "usage: scripts/release.sh [--skip-verify] [--allow-skipped-legs] [--targets \"linux-x86_64 linux-aarch64\"] [--native=<directory>] [--no-binaries]" >&2; exit 2 ;;
  esac
done
for t in $TARGETS; do
  case $t in linux-x86_64|linux-aarch64) ;; *) echo "release: unknown target $t (linux-x86_64, linux-aarch64)" >&2; exit 2 ;; esac
done
die() { echo "release: $*" >&2; exit 1; }
V=$(tr -d ' \n' < VERSION)
S=${V%.*}
sibs=${EIDER_SIBLINGS:-$here/..}

# ---- the packages built on macOS and Windows
nfield() { sed -n "s/^$2 = \"\([^\"]*\)\".*/\1/p" "$native/$1.toml"; }
NATIVE=
if [ -n "$native" ]; then
  [ -n "$binaries" ] || die "--native with --no-binaries"
  for f in "$native"/*.toml; do
    [ -f "$f" ] || die "$native has no packages (scripts/release-native.sh)"
    t=$(basename "$f" .toml)
    case $t in macos-aarch64|macos-x86_64) x= ;; windows-x86_64) x=.exe ;; *) die "$f: unknown target $t" ;; esac
    [ "$(nfield $t commit)" = "$(git rev-parse HEAD)" ] || die "$t was built from $(nfield $t commit), not from this commit"
    for p in "archive:sha256:eider-$V-$t.tar.gz" "eider:sha256_eider:eider-$V-$t$x"; do
      file=${p##*:}; k=${p#*:}; k=${k%%:*}
      [ "$(nfield $t ${p%%:*})" = "$file" ] && [ -f "$native/$file" ] || die "$t: no $file in $native"
      [ "$(sha256sum "$native/$file" | cut -d" " -f1)" = "$(nfield $t $k)" ] || die "$t: $file is not the file that was built and tested (its SHA-256 differs)"
    done
    NATIVE="$NATIVE $t"
  done
fi

# ---- the components
dir_of() {
  case $1 in
    eider-lang) echo "$here" ;;
    eider-analyzer) d=${EIDER_ANALYZER:-$sibs/eider-analyzer} ;;
    tree-sitter-eider) d=${TREE_SITTER_EIDER:-$sibs/tree-sitter-eider} ;;
    eider-profiler) d=${EIDER_PROFILER:-$sibs/eider-profiler} ;;
  esac
  [ "$1" = eider-lang ] || { [ -d "$d" ] && (cd "$d" && pwd -P); }
}
COMPONENTS="eider-lang eider-analyzer tree-sitter-eider eider-profiler"
for c in $COMPONENTS; do
  d=$(dir_of $c)
  [ -n "$d" ] && [ -f "$d/VERSION" ] || die "$c: no repository with a VERSION (set EIDER_SIBLINGS, or EIDER_ANALYZER, TREE_SITTER_EIDER, EIDER_PROFILER); the tools are released together"
  git -C "$d" rev-parse --verify -q HEAD >/dev/null || die "$c: $d is not a git repository with a commit"
  [ -z "$(git -C "$d" status --porcelain)" ] || { git -C "$d" status --short | head -10 >&2; die "$c: $d has uncommitted or untracked files"; }
done
export EIDER_ANALYZER="$(dir_of eider-analyzer)" TREE_SITTER_EIDER="$(dir_of tree-sitter-eider)" EIDER_PROFILER="$(dir_of eider-profiler)"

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

# ---- the build tools for the binaries (checked before the long verify run)
if [ -n "$binaries" ]; then
  for t in $TARGETS; do
    why=$(sh scripts/cross-cc.sh --check ${t#linux-}-linux-musl 2>&1) || die "the release binaries are static, built with clang and musl: $why (docs/site/tooling/releases.md; or pass --no-binaries)"
  done
  command -v llvm-ar >/dev/null || die "the release binaries need llvm-ar"
  clang_version=$("${EIDER_LLVM_CC:-clang}" --version | sed -n '1s/.*version \([0-9.]*\).*/\1/p')
  sh scripts/crypto-build.sh --check awslc-noasm >/dev/null 2>&1 || die "eider needs the AWS-LC sources: sh scripts/fetch-awslc.sh"
  for t in file readelf; do command -v $t >/dev/null || die "the smoke tests need $t"; done
  sh scripts/vendor.sh fetch >/dev/null || die "eider-pkg, eider-doc and eider need the pinned libraries: sh scripts/vendor.sh fetch"
fi

# ---- green
# A verify that ended ALL GREEN for this very state (the commit, the siblings' commits, the
# toolchain: scripts/verify-stamp.sh) is reused, not repeated; so is a selfhost. Nothing is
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
  # --allow-skipped-legs (the owner's decision, for a machine that cannot run a leg: a TSan that cannot
  # follow longjmp, say) lets the release go on and says so: RELEASE.toml's `skipped_legs` and the
  # release notes (publish.sh) list what was not run
  skipped_file=target/release-skipped-legs.txt
  rm -f "$skipped_file"
  if grep "^skip" target/release-verify.log | grep -v "^skip debug" | grep -qv "^skip crypto (\(openssl\|libressl\|boringssl\|awslc-fips\))"; then
    if [ -n "$allow_skipped" ]; then
      echo "release: --allow-skipped-legs: releasing although verify skipped the legs above; RELEASE.toml and the release notes will say so"
      grep "^skip" target/release-verify.log | grep -v "^skip debug" | grep -v "^skip crypto (\(openssl\|libressl\|boringssl\|awslc-fips\))" | sed 's/^skip //; s/ *$//' > "$skipped_file"
    else
      die "verify skipped a leg (above): a release needs every leg to run; fetch what is missing (sh scripts/fetch-awslc.sh, sh scripts/vendor.sh fetch, clang with wasm32, wasm-ld, node) and run verify again (--allow-skipped-legs: release anyway and say so in RELEASE.toml)"
    fi
  fi
  grep -q "^ok   tools" target/release-verify.log || die "verify did not build and test the siblings (its tools leg)"
  grep -q "^ok   eider" target/release-verify.log || die "verify did not run the eider leg"
  grep -q "^ok   crypto" target/release-verify.log || die "verify did not run the crypto leg"
  grep -q "^ok   clang [0-9]* (" target/release-verify.log || [ -s "${skipped_file:-/nonexistent}" ] || die "verify did not run the llvms leg (programs built with other clang versions: sh scripts/clang-matrix.sh --fetch)"
  if sh scripts/verify-stamp.sh check-selfhost; then
    echo "release: scripts/selfhost.sh already printed SELF-HOSTED for this commit: not repeated"
  else
    echo "release: the earlier selfhost is $(sh scripts/verify-stamp.sh why selfhost)"
    echo "release: sh scripts/selfhost.sh"
    key=$(sh scripts/green.sh key selfhost)
    if ! sh scripts/green.sh show "$key" > target/release-selfhost.log; then
      sh scripts/selfhost.sh > target/release-selfhost.log 2>&1
      grep -q SELF-HOSTED target/release-selfhost.log || die "selfhost did not print SELF-HOSTED (target/release-selfhost.log)"
      echo "ok   selfhost (SELF-HOSTED)" | sh scripts/green.sh write "$key" selfhost
    fi
    sh scripts/verify-stamp.sh write-selfhost
  fi
  verified=true
else
  echo "release: --skip-verify: not running verify.sh and selfhost.sh; this is not a release"
  rm -f target/release-skipped-legs.txt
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
host_arch=$(uname -m); case $host_arch in amd64) host_arch=x86_64 ;; arm64) host_arch=aarch64 ;; esac
{
  echo "# RELEASE.toml: the components of Eider $V, released together (docs/site/tooling/releases.md)."
  echo "# Every component has the toolchain's MAJOR.MINOR; PATCH versions are each component's own."
  echo
  echo "[release]"
  echo "version = \"$V\""
  echo "series = \"$S\""
  echo "date = \"$(git log -1 --format=%cs HEAD)\""
  echo "verified = $verified"
  if [ -s target/release-skipped-legs.txt ]; then
    echo "# verify ran with these legs skipped on the publishing machine (release.sh --allow-skipped-legs):"
    echo "skipped_legs = [$(sed 's/\\/\\\\/g; s/"/\\"/g; s/.*/"&"/' target/release-skipped-legs.txt | awk 'NR > 1 { printf ", " } { printf "%s", $0 }')]"
  fi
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
  if [ -n "$binaries" ]; then
    for t in $TARGETS; do
      arch=${t#linux-}
      echo
      echo "[target.$t]"
      echo "archive = \"$name-$t.tar.gz\""
      echo "eider = \"$name-$t\""
      echo "built_with = \"clang $clang_version --target=$arch-linux-musl (static)\""
      if [ "$arch" = "$host_arch" ]; then
        echo "tested = true    # smoke-tested on $(uname -sm): --version, a program built and run"
      else
        echo "tested = false   # cross-built on $(uname -sm); untested until an $arch machine or CI exists (file and readelf checks only)"
      fi
    done
    for t in $NATIVE; do echo; grep -v "^commit = \|^sha256" "$native/$t.toml"; done
  fi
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
| eider-analyzer/ | $(tr -d ' \n' < "$B/eider-analyzer/VERSION") | the language server (LSP) |
| tree-sitter-eider/ | $(tr -d ' \n' < "$B/tree-sitter-eider/VERSION") | the tree-sitter grammar (Neovim and others) |
| eider-profiler/ | $(tr -d ' \n' < "$B/eider-profiler/VERSION") | profiles of Eider programs |

Prebuilt toolchains ($(echo $TARGETS$NATIVE | sed "s/ /, /g")) are the release's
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
cd ../eider-analyzer
EIDER_TOOLCHAIN=../eider-lang sh scripts/build.sh   # target/bin/eider-analyzer (checks it is Eider $S.x)
target/bin/eider-analyzer --version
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

# ---- the binaries
A=$out/assets/v$V
if [ -n "$binaries" ]; then
  rm -rf "$out/assets" "$out/build"
  mkdir -p "$A"
  # the toolchain's own files at the commit: core/ and std/ (what eiderc reads: the runtime's
  # C, the prelude, the modules), and compiler/ without its tests (the eiderc package, for
  # tools that import the compiler's modules: eider-analyzer)
  mkdir -p "$out/build/src"
  git archive --format=tar HEAD -- core std compiler debug packages/crypto VERSION LICENSE ':(exclude)compiler/tests' | tar -C "$out/build/src" -xf -
  hello=$out/build/hello
  mkdir -p "$hello"
  printf 'import core.version\n\nfn main() uses io {\n    print("hello from eider")\n    print(version.VERSION)\n}\n' > "$hello/hello.ei"
  for t in $TARGETS; do
    arch=${t#linux-}
    W=$out/build/$t
    mkdir -p "$W/bin"
    echo "release: $t: eiderc, crypto, eider-pkg, eider-doc, eider with clang --target=$arch-linux-musl"
    # Every binary is a cross build of eiderc's own (`--target`, docs/site/tooling/cross.md), for this machine's architecture
    # too: the same static musl for both. EIDER_SYSROOT names the other architecture's; this machine's musl is found without it,
    # and with it the kernel's headers.
    sysroot=; [ "$arch" = "$host_arch" ] || [ "$arch" != aarch64 ] || sysroot=${EIDER_SYSROOT_AARCH64:-}
    zb() { env -u CC -u EIDER_SYSROOT ${sysroot:+EIDER_SYSROOT="$sysroot"} EIDER_LLVM_LTO=0 EIDER_CACHE=off EIDER_CFLAGS="-s $2" target/eiderc build "$1" --target "$arch-linux-musl" -o "$3" $4; }
    zb compiler/main.ei "" "$W/bin/eiderc" "" >"$W/eiderc.log" 2>&1 ||
      { tail -20 "$W/eiderc.log" >&2; die "$t: eiderc did not build"; }
    CC="sh $here/scripts/cross-cc.sh $arch-linux-musl" AR=llvm-ar EIDER_CRYPTO_OUT=$here/$W/crypto sh scripts/crypto-build.sh awslc-noasm >"$W/crypto.log" 2>&1 ||
      { tail -20 "$W/crypto.log" >&2; die "$t: AWS-LC did not build"; }
    for p in pkg:packages/pkg/main.ei doc:packages/doc/main.ei eider:packages/eider/main.ei; do
      bin=${p%%:*}; [ $bin = eider ] || bin=eider-$bin
      libs=; [ $bin = eider ] && libs="-l eider_crypto"
      zb "${p#*:}" "-L$here/$W/crypto/awslc-noasm" "$W/bin/$bin" "$libs" >"$W/$bin.log" 2>&1 ||
        { tail -20 "$W/$bin.log" >&2; die "$t: $bin did not build"; }
    done
    # smoke tests every target gets: static ELF executables for the right machine
    case $arch in x86_64) machine="Advanced Micro Devices X86-64"; filearch=x86-64 ;; aarch64) machine=AArch64; filearch="ARM aarch64" ;; esac
    for b in eiderc eider-pkg eider-doc eider; do
      f=$W/bin/$b
      file "$f" | grep -q "ELF 64-bit LSB executable, $filearch" || die "$t: $b: not an $arch executable: $(file "$f")"
      file "$f" | grep -q "statically linked" || die "$t: $b is not statically linked: $(file "$f")"
      readelf -h "$f" | grep -q "Machine: *$machine" || die "$t: $b: readelf says $(readelf -h "$f" | grep Machine)"
      readelf -l "$f" | grep -q INTERP && die "$t: $b asks for a dynamic loader (an INTERP header)"
    done
    echo "release: $t: file, readelf: 4 static $arch executables"
    # those of the other architecture start, where there is an emulator
    if [ "$arch" = aarch64 ] && [ "$host_arch" != aarch64 ] && command -v qemu-aarch64 >/dev/null; then
      for b in eiderc eider-pkg eider-doc eider; do
        got=$(qemu-aarch64 "$W/bin/$b" --version 2>&1) || die "$t: $b --version under qemu-aarch64: $got"
        case $got in *"$V"*) ;; *) die "$t: $b --version prints $got" ;; esac
      done
      echo "release: $t: the 4 executables start under qemu-aarch64"
    fi
    # the crypto backend the toolchain ships is for the target too
    got=$(readelf -h "$W/crypto/awslc-noasm/libeider_crypto.a" | sed -n 's/^ *Machine: *//p' | sort -u)
    [ "$got" = "$machine" ] || die "$t: lib/crypto/awslc-noasm/libeider_crypto.a: readelf says Machine: $got, not $machine"
    # the toolchain directory
    T=$out/$name-$t
    rm -rf "$T"
    mkdir -p "$T/bin"
    cp "$W/bin/eiderc" "$W/bin/eider-pkg" "$W/bin/eider-doc" "$W/bin/eider" "$T/bin/"
    cp -R "$out/build/src/core" "$out/build/src/std" "$out/build/src/compiler" "$out/build/src/debug" "$out/build/src/VERSION" "$out/build/src/LICENSE" "$T/"
    # crypto: the package (its source) and AWS-LC's portable build for this target, the
    # backend a program that imports it links (compiler/driver.ei shipped_backend;
    # docs/decisions.md C898)
    mkdir -p "$T/packages" "$T/lib/crypto/awslc-noasm"
    cp -R "$out/build/src/packages/crypto" "$T/packages/"
    cp "$W/crypto/awslc-noasm/libeider_crypto.a" "$W/crypto/awslc-noasm/libs" "$T/lib/crypto/awslc-noasm/"
    tested=$(sed -n "/^\[target.$t\]/,/^\[/s/^tested = \([a-z]*\).*/\1/p" "$B/RELEASE.toml")
    {
      echo "# toolchain.toml: an Eider toolchain, installed by \`eider toolchain install\` (docs/site/tooling/eider.md)."
      echo "[toolchain]"
      echo "version = \"$V\""
      echo "target = \"$t\""
      echo "commit = \"$(git rev-parse HEAD)\""
      echo "# llvm: building programs needs clang from LLVM 17+ (\$EIDER_LLVM_CC, default clang)"
      echo "backend = \"$backend\""
      echo "built_with = \"clang $clang_version --target=$arch-linux-musl (static)\""
      echo "tested = $tested"
      echo
      echo "# bin/eiderc (the compiler; it builds programs with clang 17+, \$EIDER_LLVM_CC, and \$CC), bin/eider-pkg,"
      echo "# bin/eider-doc, bin/eider; core/ and std/ (eiderc finds them above its own directory);"
      echo "# compiler/, the compiler's sources (the eiderc package eider-analyzer imports)"
      echo "# packages/crypto, the crypto package (a manifest says [deps.crypto] toolchain = true), and lib/crypto/awslc-noasm/,"
      echo "# AWS-LC's portable build for this target, which a program that imports crypto links"
    } > "$T/toolchain.toml"
    cat > "$T/README.md" <<EOF
# Eider $V for $t

The Eider toolchain: \`bin/eiderc\` (the compiler), \`bin/eider-pkg\` (packages),
\`bin/eider-doc\` (documentation), \`bin/eider\` (the command that selects a toolchain and
runs these), with \`core/\` and \`std/\`, and \`compiler/\`, the compiler's sources (the
\`eiderc\` package, for tools that import its modules, such as eider-analyzer), and
\`packages/crypto\` with \`lib/crypto/awslc-noasm/\` (AWS-LC for this target): a package says
\`[deps.crypto]\` with \`toolchain = true\` to use crypto. Static
executables; building a program needs a C compiler (\`cc\`, or \`\$CC\`). Usually installed
and run through \`eider\`:

    eider toolchain install $V
    eider run hello.ei

See RELEASE.toml in the release and docs/site/tooling/eider.md in eider-lang.
EOF
    tarball "$name-$t" "$A/$name-$t.tar.gz"
    cp "$W/bin/eider" "$A/$name-$t"
    # smoke tests on a machine of this architecture: run the unpacked toolchain
    if [ "$arch" = "$host_arch" ]; then
      U=$out/build/unpack-$t
      rm -rf "$U"; mkdir -p "$U"
      tar -C "$U" -xzf "$A/$name-$t.tar.gz"
      UT=$U/$name-$t
      [ -f "$UT/compiler/eider.toml" ] && [ -f "$UT/compiler/ide.ei" ] && [ ! -d "$UT/compiler/tests" ] ||
        die "$t: the toolchain archive has no compiler/ sources (or has its tests)"
      for b in eiderc eider-pkg eider-doc eider; do
        got=$(env -u EIDER_ROOT "$UT/bin/$b" --version 2>&1)
        [ "$got" = "$b $V" ] || die "$t: $b --version printed \`$got\`, not \`$b $V\`"
      done
      got=$(cd "$hello" && env -u EIDER_ROOT -u EIDER_TOOLCHAIN EIDER_CACHE=off "$here/$UT/bin/eiderc" run hello.ei 2>&1)
      [ "$got" = "$(printf 'hello from eider\n%s' "$V")" ] || die "$t: the unpacked eiderc did not build and run a program: $got"
      got=$(cd "$hello" && env -u EIDER_ROOT EIDER_TOOLCHAIN="$here/$UT" EIDER_HOME="$here/$U/home" EIDER_CACHE=off "$here/$UT/bin/eider" run hello.ei 2>&1)
      [ "$got" = "$(printf 'hello from eider\n%s' "$V")" ] || die "$t: the unpacked eider did not run a program: $got"
      echo "release: $t: --version of each, and a program built and run through eiderc and through eider"
      # crypto comes with the toolchain: a project with `[deps.crypto] toolchain = true` is
      # fetched and built with only the unpacked toolchain (no scripts/, no AWS-LC sources)
      [ -f "$UT/packages/crypto/crypto.ei" ] && [ -f "$UT/lib/crypto/awslc-noasm/libeider_crypto.a" ] && [ ! -e "$UT/scripts" ] ||
        die "$t: the toolchain archive has no packages/crypto or lib/crypto/awslc-noasm (or has scripts/)"
      ch=$out/build/crypto-hello
      rm -rf "$ch"; mkdir -p "$ch"
      printf '[package]\nname = "cryptohello"\nversion = "0.1.0"\neider = "%s"\n\n[deps.crypto]\ntoolchain = true\nuses = ["io"]\n' "$S" > "$ch/eider.toml"
      printf 'import std.encoding\nimport crypto\n\nfn main() uses io {\n    print(encoding.hex(crypto.sha256("abc".bytes())))\n}\n' > "$ch/main.ei"
      got=$(cd "$ch" && env -u EIDER_TOOLCHAIN -u EIDER_CRYPTO EIDER_ROOT="$here/$UT" EIDERC="$here/$UT/bin/eiderc" EIDER_HOME="$here/$U/home" EIDER_CACHE=off "$here/$UT/bin/eider-pkg" fetch 2>&1) ||
        die "$t: the unpacked eider-pkg could not fetch a project with a toolchain dependency on crypto: $got"
      want=ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad
      got=$(cd "$ch" && env -u EIDER_ROOT -u EIDER_TOOLCHAIN -u EIDER_CRYPTO EIDER_CACHE=off "$here/$UT/bin/eiderc" run main.ei 2>&1)
      [ "$got" = $want ] || die "$t: the unpacked eiderc did not build and run a program that imports crypto: $got"
      got=$(cd "$ch" && env -u EIDER_ROOT -u EIDER_CRYPTO EIDER_TOOLCHAIN="$here/$UT" EIDER_HOME="$here/$U/home" EIDER_CACHE=off "$here/$UT/bin/eider" run main.ei 2>&1)
      [ "$got" = $want ] || die "$t: the unpacked eider did not build and run a program that imports crypto: $got"
      echo "release: $t: a project with [deps.crypto] toolchain = true fetched, built and run with the unpacked toolchain alone"
    else
      echo "release: $t: cross-built, not run (no $arch machine here): untested beyond file and readelf"
    fi
  done
  for t in $NATIVE; do
    cp "$native/$(nfield $t archive)" "$native/$(nfield $t eider)" "$A/"
    echo "release: $t: built and tested on its own system, from this commit"
  done
  cp "$B.tar.gz" "$B/RELEASE.toml" "$A/"
  cp install.sh "$A/install.sh"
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
  echo "Verified. scripts/publish.sh $V signs SHA256SUMS, tags v$V in eider-lang, pushes the tag"
  echo "and creates the GitHub release (--dry-run: everything but the tag, the push and GitHub)."
  echo "The siblings keep their own versions (RELEASE.toml records their commits); to tag them too:"
  for c in $COMPONENTS; do
    [ $c = eider-lang ] && continue
    d=$(dir_of $c); cv=$(tr -d ' \n' < "$d/VERSION")
    echo "  git -C $d tag -a v$cv $(git -C "$d" rev-parse --short=12 HEAD) -m \"$c $cv (Eider $V)\" && git -C $d push origin v$cv"
  done
fi
