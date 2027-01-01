#!/bin/sh
# The repositories next to this one, against this checkout: the editor tooling
# (eider-lsp, the language server; tree-sitter-eider, the grammar Neovim highlights
# with), which must keep up with the language (a syntax or IDE-visible change updates them
# in the same wave: LAYERS.md, "Tooling"), and the libraries and frameworks that left this
# repository (LAYERS.md, "Where code lives"; eider-toml, eider-json, eider-markdown, eider-logging, eider-command,
# eider-http, eider-rpc, eider-openapi, eider-compression, eider-tls, eider-postgres, eider-sql, eider-tracing, eider-kv, eider-auth, eider-template, eider-smithy, eider-aws, and the example service), which must keep building and passing their tests
# on it. This is the "tools" leg of scripts/verify.sh.
#
#   scripts/check-tools.sh [<name>...]     all of them, or these (lsp, tree-sitter, http, ...)
#
# The repositories are checked at the same time, each by a process of its own (`--one <name>`) with its
# own copy and store, at most $TOOLS_JOBS at once (default: half the CPUs, at least 2); the output is in
# the order below. One whose checkout, dependencies, compiler and std have not changed since it passed is
# not run again (scripts/green.sh; VERIFY_ALL=1 runs it). `--needs <library>` prints the libraries in its
# dependency graph, `--times` each one's wall time on stderr.
#
# Where the repositories are: EIDER_<NAME> for each (EIDER_LSP, TREE_SITTER_EIDER,
# EIDER_TOML, EIDER_JSON, EIDER_MARKDOWN, EIDER_LOGGING, EIDER_COMMAND, EIDER_HTTP, EIDER_RPC, EIDER_OPENAPI, EIDER_COMPRESSION, EIDER_TLS, EIDER_POSTGRES, EIDER_SQL, EIDER_TRACING, EIDER_KV, EIDER_AUTH, EIDER_TEMPLATE, EIDER_TLS), else
# $EIDER_SIBLINGS/<repository> (EIDER_SIBLINGS: default .., the directory holding this
# checkout). One that is absent is `skip`, so a plain checkout stays green.
#
# - versions: the tools ship with the toolchain (docs/site/tooling/releases.md), and before
#   1.0 the libraries keep its MAJOR.MINOR too: each sibling's VERSION must have
#   eider-lang's MAJOR.MINOR (VERSION) and agree with its own files (its scripts/version.sh
#   check, when it has one); `scripts/version.sh check-siblings`. One line, `ok   versions:
#   <each component's version>`, naming the repositories that are absent, or `FAIL ...` per
#   sibling that differs.
# - eider-lsp: a copy of the repository (its sources, without target/) is built (its
#   scripts/build.sh, with EIDER_TOOLCHAIN this checkout: its eider.toml's eiderc dependency is
#   the toolchain's compiler/, which build.sh links as target/toolchain) and tested
#   (tests/run.sh: the scripted sessions, and tests/clean.sh, no diagnostics on any file of
#   examples/ and std/). Its json dependency comes from the eider-json checkout, else this
#   checkout's .vendor/json, the pinned release (EIDER_PKG_OVERRIDE). The repository itself
#   is left alone.
# - tree-sitter-eider: its scripts/check-eider-lang.sh on this checkout (every .ei file parses
#   without ERROR or MISSING nodes, apart from the fixtures meant not to parse).
# - each library: its VERSION must have this checkout's MAJOR.MINOR (before 1.0 they move
#   together), then a copy of it is built and tested (scripts/test.sh, with EIDER_TOOLCHAIN
#   this checkout) with its git dependencies taken from the sibling checkouts (EIDER_PKG_OVERRIDE,
#   through the EIDER_<NAME> its scripts/env.sh reads), json from .vendor/json when there is
#   no eider-json checkout. One whose dependency has no checkout is skipped (it would need
#   the network). The store is a fresh $EIDER_HOME. crypto (eider-tls, eider-postgres,
#   eider-sql) is no dependency to fetch: it is the toolchain's own package (`[deps.crypto]
#   toolchain = true`, docs/decisions.md C898), this checkout's packages/crypto here.
# eider-pkg (for the language server and the libraries) needs .vendor/toml, and json's fallback
# .vendor/json: both are fetched by scripts/vendor.sh (from the checkouts when they are here);
# what needs one that can't be fetched is skipped.
#
# The siblings' scripts find their toolchain as `eider` does, EIDER_TOOLCHAIN first (else the
# installed release `eider toolchain show` names), so EIDER_TOOLCHAIN=<this checkout> is what
# makes them build and test against it; they run eiderc and eider-pkg through `eider` when it
# is on the PATH, else this checkout's scripts/ei and scripts/eider-pkg directly.
#
# Each prints `ok   ...`, `FAIL ...` (with the failures under it) or `skip: <reason>`. Exits 1
# if one fails, else 0.
cd "$(dirname "$0")/.." || exit 1
here=$(pwd -P)
fail=0
sib=${EIDER_SIBLINGS:-$here/..}
LIBS="toml json markdown logging command proto http rpc openapi compression tls postgres sql tracing kv auth template smithy aws example-shopping-service"
var_of() { echo "EIDER_$(echo "$1" | tr 'a-z-' 'A-Z_')"; }   # <library>: the variable that says where its checkout is
one= times=
case $1 in
  --one) one=$2 ;;
  --times) times=1 ;;
  --needs)
    # the library's own list of its git packages, transitive ones included (DEPS in its scripts/env.sh);
    # without one, every library
    eval "d=\${$(var_of "$2"):-$sib/eider-$2}"
    grep -q '^DEPS="' "$d/scripts/env.sh" 2>/dev/null && sed -n 's/^DEPS="\(.*\)".*/\1/p' "$d/scripts/env.sh" || echo "$LIBS"
    exit 0 ;;
  -*) echo "usage: sh scripts/check-tools.sh [--times | <name>...]" >&2; exit 2 ;;
esac
only=" $* "; [ -z "$one$times$*" ] && only=
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
series=$(sed -n '1s/^\([0-9]*\.[0-9]*\)\..*/\1/p' VERSION)
EIDER_HOME=$T/home
export EIDER_HOME

# copy <repo> <dir>: the repository's files, without target/ and .git
copy() {
  mkdir -p "$2"
  (cd "$1" && find . -path ./target -prune -o -path ./.git -prune -o -type f -print -o -type l -print) |
    while read -r f; do mkdir -p "$2/$(dirname "$f")"; cp -P "$1/$f" "$2/$f"; done
}
# repo_dir <repository> <VAR>: where it is, or nothing
repo_dir() {
  eval "d=\${$2:-$sib/$1}"
  [ -f "$d/eider.toml" ] || [ -f "$d/grammar.js" ] || [ -f "$d/server/eider.toml" ] || return 1
  (cd "$d" && pwd -P)
}

# ---- versions
if [ -z "$one" ]; then
sh "$here/scripts/version.sh" check-siblings > "$T/versions" 2>&1
vrc=$?
if [ $vrc = 0 ]; then
  have="eider-lang $(tr -d ' \n' < "$here/VERSION")"
  for c in $(sed -n 's/^ok   \([a-z-]*\) \([^ ]*\) .*/\1:\2/p' "$T/versions"); do have="$have, ${c%%:*} ${c#*:}"; done
  absent=$(sed -n 's/^skip: \([a-z-]*\):.*/\1/p' "$T/versions" | paste -sd, - | sed 's/,/, /g')
  if [ -n "$absent" ]; then echo "ok   versions: $have (same MAJOR.MINOR; absent: $absent)"; else echo "ok   versions: $have (same MAJOR.MINOR)"; fi
else
  grep -v '^ok\|^skip' "$T/versions"
  fail=1
fi
fi

# The libraries' checkouts, exported as the EIDER_<NAME> their scripts/env.sh reads (json
# falls back to .vendor/json, the release this checkout pins).
for n in $LIBS; do
  var=$(var_of $n)
  if d=$(repo_dir "eider-$n" "$var"); then eval "$var=\$d"; export "$var"; else unset "$var"; fi
done
# eider-proto is not tested here (nothing of the toolchain uses it), but eider-rpc depends on it: its checkout,
# when there is one, is what the copy of eider-rpc builds against (else its tag is fetched)
if d=$(repo_dir "eider-proto" "EIDER_PROTO"); then EIDER_PROTO=$d; export EIDER_PROTO; fi
# fetched: vendor_ok <name>: .vendor/<name> is the pinned release (else $novendor says why)
vendor_ok() {
  sh "$here/scripts/vendor.sh" fetch "$1" > "$T/vendor-$1" 2>&1 && return 0
  novendor="no checkout of eider-$1 here, and .vendor/$1 can't be fetched ($(grep 'cannot fetch' "$T/vendor-$1" | head -1 | sed 's/^vendor.sh: //; s/, no source has it.*//'): sh scripts/vendor.sh fetch $1)"
  grep -q 'cannot fetch' "$T/vendor-$1" || { echo "FAIL vendor: sh scripts/vendor.sh fetch $1"; sed 's/^/  /' "$T/vendor-$1"; fail=1; }
  return 1
}
nopkg=
vendor_ok toml || nopkg="eider-pkg can't be built: $novendor"
nojson=
if [ -z "$EIDER_JSON" ]; then
  if vendor_ok json; then EIDER_JSON=$here/.vendor/json; export EIDER_JSON; json_from=".vendor/json"; else nojson=$novendor; fi
fi
json_from=${json_from:-$EIDER_JSON}

if [ -z "$one" ]; then
  # what they all start from, built once: the compiler, eider-pkg
  sh scripts/ei --help >/dev/null 2>&1
  [ -n "$nopkg" ] || sh scripts/eider-pkg --version >/dev/null 2>&1
  J=${TOOLS_JOBS:-$(n=$(($(nproc 2>/dev/null || echo 4) / 2)); [ "$n" -lt 2 ] && n=2; echo "$n")}
  cat > "$T/run-one" <<'EOF'
# usage: run-one <scratch dir> <name>
a=$(date +%s)
k=$(sh scripts/green.sh key tool-$2)
sh scripts/green.sh show "$k" > "$1/$2.out" 2>/dev/null || {
  sh scripts/check-tools.sh --one "$2" > "$1/$2.out" 2>&1; echo $? > "$1/$2.rc"
  [ "$(cat "$1/$2.rc")" = 0 ] && sh scripts/green.sh write "$k" tool-$2 < "$1/$2.out"
}
echo "$(($(date +%s) - a))s $2" >> "$1/times"
EOF
  # the longest first
  picked() { [ -z "$only" ] || [ -n "$times" ] || case $only in *" $1 "*) ;; *) return 1 ;; esac; }
  for n in aws http kv lsp postgres rpc auth openapi tracing sql tls $LIBS tree-sitter; do ! picked "$n" || echo "$n"; done | awk '!seen[$0]++' |
    xargs -P "$J" -I{} sh "$T/run-one" "$T" {}
  for n in lsp tree-sitter $LIBS; do
    picked "$n" || continue
    cat "$T/$n.out"
    rc=$(cat "$T/$n.rc" 2>/dev/null || echo 0)
    [ "$rc" = 0 ] || { fail=1; grep -q '^FAIL' "$T/$n.out" || echo "FAIL $n: its check stopped with exit $rc"; }
  done
  [ -n "$times" ] && sort -rn "$T/times" >&2
  exit $fail
fi

# ---- eider-lsp
if [ "$one" != lsp ]; then :
elif ! an=$(repo_dir eider-lsp EIDER_LSP) || [ ! -f "$an/scripts/build.sh" ] || [ ! -f "$an/tests/run.sh" ]; then
  echo "skip: eider-lsp: no repository at ${EIDER_LSP:-$sib/eider-lsp} (set EIDER_LSP or EIDER_SIBLINGS)"
elif ! command -v "${CC:-cc}" >/dev/null 2>&1; then
  echo "skip: eider-lsp: no C compiler (${CC:-cc})"
elif [ -n "$nopkg" ] || [ -n "$nojson" ]; then
  echo "skip: eider-lsp: ${nopkg:-$nojson}"
else
  w=$T/eider-lsp
  copy "$an" "$w"
  rm -f "$w/eider.lock"
  if ! EIDER_TOOLCHAIN=$here EIDER_PKG_OVERRIDE="json=$EIDER_JSON" sh "$w/scripts/build.sh" > "$T/an.log" 2>&1; then
    echo "FAIL eider-lsp: build ($an against $here; json from $json_from)"
    grep -E '^error|-->|build.sh|FAIL' "$T/an.log" | head -10 | sed 's/^/  /'
    fail=1
  elif EIDER_TOOLCHAIN=$here NOBUILD=1 sh "$w/tests/run.sh" > "$T/an.log" 2>&1; then
    echo "ok   eider-lsp ($(grep -c '^ok' "$T/an.log") test groups: sessions, no diagnostics on examples/ and std/, stand-in, perf; json from $json_from)"
  else
    echo "FAIL eider-lsp: tests/run.sh ($an against $here)"
    grep -A8 '^FAIL' "$T/an.log" | head -30 | sed 's/^/  /'
    fail=1
  fi
fi

# ---- tree-sitter-eider
if [ "$one" != tree-sitter ]; then :
elif ! ts=$(repo_dir tree-sitter-eider TREE_SITTER_EIDER) || [ ! -f "$ts/scripts/check-eider-lang.sh" ]; then
  echo "skip: tree-sitter-eider: no repository with scripts/check-eider-lang.sh at ${TREE_SITTER_EIDER:-$sib/tree-sitter-eider} (set TREE_SITTER_EIDER or EIDER_SIBLINGS)"
else
  sh "$ts/scripts/check-eider-lang.sh" "$here" > "$T/ts.log" 2>&1
  code=$?
  if [ $code = 0 ]; then
    grep '^ok' "$T/ts.log"
  elif [ $code = 2 ]; then
    # no tree-sitter CLI (or no C compiler to build the parser)
    echo "skip: tree-sitter-eider: $(grep '^check-eider-lang: ' "$T/ts.log" | sed 's/^check-eider-lang: //' | tail -1)"
  else
    sed -n '1p' "$T/ts.log"
    sed -n '2,31p' "$T/ts.log"
    fail=1
  fi
fi

# ---- the libraries and frameworks
# needs <name>: the git dependencies (other than json) it can't build without
needs() { case $1 in http) echo "logging" ;; rpc) echo "http logging proto" ;; openapi) echo "http logging" ;; postgres) echo "tls" ;; sql) echo "postgres tls" ;; tracing) echo "http logging rpc proto" ;; auth) echo "http logging" ;; smithy) echo "http logging compression tls" ;; aws) echo "smithy http logging compression tls" ;; example-*) echo "http logging openapi rpc proto compression tls" ;; *) echo "" ;; esac; }
for n in $LIBS; do
  [ "$n" = "$one" ] || continue
  var=$(var_of $n)
  eval "d=\${$var:-}"
  if [ -z "$d" ] || [ "$d" = "$here/.vendor/$n" ]; then
    echo "skip: eider-$n: no repository at $sib/eider-$n (set $var or EIDER_SIBLINGS)"
    continue
  fi
  missing=
  for dep in $(needs "$n"); do
    dv=$(var_of $dep)
    eval "dd=\${$dv:-}"
    [ -n "$dd" ] || missing="$missing eider-$dep"
  done
  if [ -n "$missing" ]; then
    echo "skip: eider-$n: needs a checkout of$missing (else it fetches it from its repository)"
    continue
  fi
  if [ -n "$nopkg" ]; then echo "skip: eider-$n: $nopkg"; continue; fi
  if [ -n "$nojson" ] && grep -q '^\[deps\.json\]' "$d/eider.toml"; then echo "skip: eider-$n: $nojson"; continue; fi
  v=$(tr -d ' \n' < "$d/VERSION" 2>/dev/null)
  if [ "${v%.*}" != "$series" ]; then
    echo "FAIL eider-$n: VERSION is \`$v\`, but this checkout is Eider $(cat VERSION): libraries keep the toolchain's MAJOR.MINOR before 1.0 (LAYERS.md)"
    fail=1
    continue
  fi
  w=$T/eider-$n
  copy "$d" "$w"
  # the example's lock names the released libraries; its web part is not built here
  case $n in example-*) rm -f "$w"/*/eider.lock; WITHOUT_WEB=1; export WITHOUT_WEB ;; esac
  # without a sibling next to the copy, scripts/env.sh takes each dependency from EIDER_<NAME>
  if EIDER_TOOLCHAIN=$here sh "$w/scripts/test.sh" > "$T/$n.log" 2>&1; then
    echo "ok   eider-$n $v ($(grep -c '^ok\|\.\.\. ok$' "$T/$n.log") tests against this checkout)"
    # a test that did not run is not a pass: without this line nobody would know (the database tests were skipped for weeks)
    # Google's conformance runner has no binary to fetch: eider-proto runs the same cases against Google's Go implementation
    sed -n "/^skip conformance runner/!s/^skip /skip: eider-$n: /p; s/^skip conformance runner/known: eider-$n: no conformance runner/p" "$T/$n.log"
  else
    echo "FAIL eider-$n $v: scripts/test.sh ($d against $here)"
    grep -B2 -A10 '^FAIL\|: ' "$T/$n.log" | head -30 | sed 's/^/  /'
    # the whole log outlives this run: a failure that only happens beside the other legs can't be asked again
    mkdir -p "$here/target/verify" && cp "$T/$n.log" "$here/target/verify/tools-eider-$n.log" && echo "  the whole log: target/verify/tools-eider-$n.log"
    fail=1
  fi
done
exit $fail
