#!/bin/sh
# Tests for the self-hosted compiler (compiler/). Each output is compared with a recorded one:
# tests/expected/ holds the expected output for every input below (tests/expected/README.md;
# docs/compiler.md, "Testing"), one file per (command, input) at
# tests/expected/<source path without .ei>.<kind>. Output is compared with the checkout's
# root written `<root>`. BLESS=1 rewrites the recorded results (and the goldens) from eiderc's output:
# that is how expected behaviour changes from now on, after reviewing the diff.
#
#   front:    for every .ei in the repo and in compiler/tests/{lex,parse}, eiderc's lex or
#             parse error (if any) must be the recorded one (X.front; no file: none), and the recovering
#             front end (lex.lex_all, parse.parse_all; `eiderc parse --all-errors`) has it as its first
#             diagnostic, or with none gives the dump that `eiderc parse` gives.
#   lex_ok:   token dumps of compiler/tests/lex_ok/*.ei match their .tokens goldens
#   parse_ok: AST dumps of compiler/tests/parse_ok/*.ei match their .ast goldens
#   recover:  `eiderc parse --all-errors` of compiler/tests/recover/*.src (programs
#             with several syntax errors; not .ei, so the front-end loop above skips them): every
#             diagnostic as JSON lines, then the AST dump with its error nodes, matches the
#             .recover golden.
#   ir:       IR dumps of compiler/tests/ir/*.ei match their .ir goldens.
#   multi:    compiler/tests/check/multi/*.ei have several independent errors: `check --json`
#             (one JSON line per diagnostic) and `check` (rendered diagnostics, the summary,
#             the --max-errors note) equal the recorded results (X.check.json, X.check.err).
#   check:    for every compile-fail/pass test (tests/checks/{fail,pass}) whose features eiderc
#             supports (it doesn't answer `unsupported`), `eiderc check --json` must equal the
#             recorded results (X.check.json) byte for byte. eiderc's own
#             cases in compiler/tests/check/{fail,pass} must all be in scope and agree.
#   run:      every tests/run/*.ei and compiler/tests/run/*.ei that eiderc checks without
#             `unsupported` must give the recorded stdout, stderr and exit code under
#             `eiderc run` (X.run), and, if it has test blocks, under `eiderc test` (X.test).
#             (EIDER_CFLAGS=-Werror: the C core compiles warning-free too). Exception: a compiler/tests/run file with an X.out (and
#             X.test.out) next to it is a regression test for behaviour eiderc deliberately
#             fixed (LEARNINGS.md); it is compared with that hand-written
#             expected stdout instead (and must exit 0 with empty stderr).
#   sanitize: every run again at -O2 (the IR and the core) under UBSan in trap mode (-fsanitize=undefined
#             -fsanitize-undefined-trap-on-error, no runtime library needed), then under ASan and under TSan when their
#             runtimes are installed; the output must equal the plain run's.
#             (a test with `// nosan: thread` skips TSan: compiler/tests/run/stack_overflow_main.ei).
#   leaks:    the UBSan run is built with -DEI_RT_COUNT_ALLOCS too (the runtime counts live allocations
#             and generated main reports them when the program ends normally): a run that
#             exits 0 must report `eider: outstanding allocations: 0`; that line is not compared.
#   determinism: `emit-llvm --test` of every run test, here and from a copy of the test
#             directory at another path (same relative file name), must be byte-identical.
#   names:    two functions with one C name (compiler/tests/lower/clash.ei) stop `emit-llvm`
#             with an internal error (exit 3) naming both.
#   export:   libraries from `eiderc build --lib`: tests/export/run.sh (C and C++ consumers)
#             with EIDER=eiderc, compiler/tests/export/run.sh (eiderc's own: more types,
#             nested records, two libraries, traps), and `check --lib --json`
#             (X.check-lib.json) and `emit-header` (X.emit-header) equal to the recorded results.
#   wasm:     `check --wasm --json` and `emit-header --wasm` equal to the recorded results
#             (X.check-wasm.json, X.emit-header-wasm) for tests/wasm and
#             compiler/tests/wasm{,/check} (`// mode: wasm` check tests use --wasm in the check
#             section); compiler/tests/wasm/run.sh: core/wasm is strict freestanding C, and
#             `build --wasm` modules give the recorded node output and
#             .d.ts/.js (skipped, with the reason, without clang's wasm32 target, wasm-ld or
#             node: WebAssembly is optional).
#   unit:     programs in compiler/tests/unit that drive a compiler module (sha256.ei) must
#             print their .out.
#   meaning:  tests/std, packages/*/tests and examples/*/tests give their .out when built by this
#             compiler (references by default) as well as by the seed (verify.sh); an
#             X.next.out is this compiler's expected output where it deliberately differs
#             from the seed's (it replaces X.out with the next seed).
#   packages: compiler/tests/pkgs, packages with eider.toml and eider.lock (two packages
#             with a util.ei, a dependency chain, vendored (.vendor/) and store dependencies, the
#             package-import errors E0808/E0809/E0810, capability grants and E0204, `eiderc
#             caps`): each `// pkgtest: <cmd>` file's
#             `eiderc <cmd>` output equals its X.out (BLESS=1 rewrites them; review by
#             hand), and the C of the app is the same from a copy at another path.
#   ide:      `eiderc ide` (ide.ei, the analysis API for language servers) of
#             compiler/tests/ide/*.ei matches the .ide goldens (BLESS=1 rewrites them; review
#             them by hand); a `// overlay: <path> <text file>` line in the file adds
#             `--overlay <path> <text file>`.
#   compile-fail: `eiderc test --compile-fail` prints exactly the recorded runner output, and
#             exits the same (<dir>.compile-fail), for compiler/tests/check and
#             compiler/tests/suite (the runner's own failure cases); for tests/checks it
#             reports 0 failed and every line but the `skip`s (features eiderc doesn't have)
#             and the coverage summary is the recorded one.
#   coverage: `test --coverage --lcov` of compiler/tests/cover (a file whose tests run threads, a
#             package, a file for `--coverage-functions`) gives the recorded report and tracefile;
#             `--coverage-min` passes and fails as recorded.
#   test options: `test --filter`, `--bench` and `--fuzz N` of compiler/tests/driver/testopts.ei
#             give the recorded runs.
#   profile-off: without --profile, `emit-llvm` of every run test (also --test: determinism's output) and of the
#             compiler has no call and no global of the profiler in it (zero cost). Part of determinism.
#   profile:  compiler/tests/profile/*.ei built with --profile write the profile they should:
#             CPU samples under labels, allocation, copy-on-write, .copy(), growth, rehash and
#             Drop sites, lock and channel waits, spawns, a Ref conflict's trap, EIDER_PROF=off;
#             also under ASan+UBSan and TSan when they are installed.
#   cache:    EIDER_CACHE=<dir>: unit objects and linked programs, hits and misses, what the
#             keys cover, -j, concurrent runs and parallel builds into one cache, no work
#             directories left over, eviction (LRU trim, the automatic trim, clean, size).
#   manifest: the program manifest (tests/manifest/run.sh; docs/compiler.md "C8.118"): an
#             unchanged program's build, run and test are served from the cache without the
#             front end, and every build with a manifest present gives what the full build gives.
#   doc:      `eiderc doc` of compiler/tests/doc/shapes (JSON, text, --private) and of one of
#             its files equals the goldens there; core, std and packages/* document cleanly.
#   sandbox:  programs built with --sandbox (#84, docs/design/runtime-sandbox.md): tests/sandbox/run.sh
#             (what `main` declares works, what it does not is refused, the opt-out, nothing
#             without the flag, every std test under the sandbox); it skips with the reason
#             where the kernel refuses a seccomp filter.
#   usage:    `--help` lists every command and equals the recorded results (X.help); unknown
#             options/commands, stray arguments, a bad `-j` or `cache` subcommand exit 2; `--version` and `version` print
#             `eiderc <VERSION>`; `run <file> [--] args...` passes the arguments to the program
#             (compiler/tests/driver/args.ei); an eiderc at <root>/bin/x/eiderc finds its
#             toolchain (toolchain.ei).
#
# The parts run at the same time (docs/site/tooling/releases.md, "What a test run repeats"): each is a
# process of its own with its own scratch directory, target/runtest/<part>, and the parts that are one
# long loop over files (front, check, run, determinism, meaning, profile-off) or groups (manifest) are
# split into shards whose counts are added up for the summary line. The output is in the order below, whatever
# finished first. A part never writes another part's files.
#   TEST_JOBS=N               at most N at once (default: the CPUs); TEST_JOBS=1 is the serial run
#   --only "run cache"        only these parts (a part's name is the one in PARTS below)
#   --except "run cache"      all parts but these
#   --programs                what depends on the clang that builds the programs: the parts in PROGRAMS below, and each run test
#                             plain and at -O2 (with UBSan and the leak count), not under ASan and TSan (scripts/clang-matrix.sh)
#   --times                   each part's wall time, on stderr
# Tests that already passed on this same compiler, with the same inputs, are not repeated
# (scripts/green.sh); VERIFY_ALL=1 repeats them. BLESS=1 and --only always run.
cd "$(dirname "$0")/.." || exit 1
mkdir -p target
PARTS="front dumps ir check lowers multi run determinism names export wasm sandbox unit ide packages coverage testopts meaning compile-fail compile-fail-checks profile frontend cache manifest doc usage"
PROGRAMS="run export wasm sandbox unit packages coverage testopts meaning profile"
SHARDED=" front check run determinism meaning manifest "
part= shard=1 shards=1 only= times=
while [ $# -gt 0 ]; do
  case $1 in
    --part) part=$2; shard=$3; shards=$4; shift 4 ;;   # the driver's own: one part, shard I of N
    --only) only=$2; shift 2 ;;
    --except) for p in $PARTS; do case " $2 " in *" $p "*) ;; *) only="$only $p" ;; esac; done; shift 2 ;;
    --programs) only=$PROGRAMS; TC_PROGRAMS=1; export TC_PROGRAMS; shift ;;
    --times) times=1; shift ;;
    *) echo "usage: sh scripts/test-compiler.sh [--only \"PART ...\" | --except \"PART ...\" | --programs] [--times]" >&2; exit 2 ;;
  esac
done
for p in $only; do case " $PARTS " in *" $p "*) ;; *) echo "test-compiler.sh: no part \`$p\` ($PARTS)" >&2; exit 2 ;; esac; done
if [ -z "$part" ]; then
# EIDERC=<binary> tests that compiler instead of target/eiderc-next, compiler/ as built by
# scripts/ei; scripts/selfhost.sh uses it for its stage 2.
if [ -n "$EIDERC" ]; then
  new=$EIDERC
else
  EIDER_CACHE=off scripts/ei build compiler/main.ei -o target/eiderc-next >/dev/null 2>target/eiderc.build.log || { cat target/eiderc.build.log; echo "FAIL build eiderc"; exit 1; }
  new=./target/eiderc-next
fi
# .vendor/: the pinned libraries packages/pkg and packages/doc depend on by path, fetched by
# scripts/vendor.sh (LAYERS.md, "Vendored libraries"). Without them (no checkout, mirror or
# tarball, and no network) the parts that build those packages are `skip` lines.
novendor=
sh scripts/vendor.sh fetch >target/vendor-fetch.log 2>&1
case $? in
  0) ;;
  3) novendor="needs .vendor/, and the pinned libraries can't be fetched (no checkout, mirror or tarball of $(grep 'cannot fetch' target/vendor-fetch.log | sed 's/^vendor.sh: cannot fetch //; s/ (.*//' | paste -sd, - | sed 's/,/, /g'), and no network; sh scripts/vendor.sh fetch)" ;;
  *) cat target/vendor-fetch.log; echo "FAIL vendor: sh scripts/vendor.sh fetch"; exit 1 ;;
esac
fi
[ -n "$part" ] && { new=$TC_NEW; novendor=$TC_NOVENDOR; }
# needs_vendor <dir>: the package at <dir> depends on a pinned library and .vendor/ is missing
needs_vendor() { [ -n "$novendor" ] && grep -q '^path = "\.\./\.\./\.vendor/' "$1/eider.toml" 2>/dev/null; }
# the recorded results (see the top): `recorded <source> <kind>` is the expected file of that (input,
# command); norm writes the checkout's root as <root>
O=tests/expected
recorded() { echo "$O/${1%.ei}.$2"; }
rootre=$(pwd | sed 's/[]\/.[*^$|]/\\&/g')
# (Windows: a program names it C:/..., the shell /c/...)
case $(uname -s) in
  MINGW* | MSYS* | CYGWIN*) winre=$(cygpath -m "$(pwd)" | sed 's/[]\/.[*^$|]/\\&/g'); norm() { tr -d '\r' | sed -e "s|$winre|<root>|g" -e "s|$rootre/|<root>/|g"; } ;;
  *) norm() { sed "s|$rootre/|<root>/|g"; } ;;
esac
# want_of <source> <kind>: the expected text (a placeholder that never matches if there is
# no recorded file; BLESS=1 records one)
want_of() { p=$(recorded "$1" "$2"); if [ -f "$p" ]; then cat "$p"; else echo "(no recorded file $p)"; fi; }
# ran <name>: what tests/run/<name>.ei prints, of a program that prints nothing on stderr
ran() { sed '/^--- stderr$/,$d' "$(recorded "tests/run/$1.ei" run)"; }
# bless <source> <kind> <file>: under BLESS=1, make <file> the expected output
bless() {
  [ -n "$BLESS" ] || return 0
  p=$(recorded "$1" "$2")
  mkdir -p "$(dirname "$p")"
  cp "$3" "$p"
}
tmp=target/runtest/${part:-driver}
[ $shards = 1 ] || tmp=$tmp.$shard
[ -z "$part" ] || { rm -rf "$tmp"; mkdir -p "$tmp"; }
# usage: outcome <command...>: writes stdout, stderr and the exit code of the command to $tmp/out
outcome() {
  "$@" >$tmp/o 2>$tmp/e
  code=$?
  { cat $tmp/o; echo "--- stderr"; cat $tmp/e; echo "--- exit $code"; } | norm >$tmp/out
}
has_tests() { grep -q '^test ' "$1"; }
# the compiler by absolute path, so it runs from the test directories
case "$new" in /*) anew=$new ;; *) anew=$(pwd)/$new ;; esac
# part <name>: is this process the one that runs it?
part() { [ "$part" = "$1" ]; }
# sharded: of the lines on stdin (a loop's files), those of this shard
sharded() { awk -v i="$shard" -v n="$shards" 'NR % n == i % n'; }
# tally VAR...: this shard's counts (or names), for the part's summary line (sum, all)
tally() { for v in "$@"; do eval "echo \"$v=\$$v\""; done >>$tmp/tally; }
sum() { cat target/runtest/$1.*/tally target/runtest/$1/tally 2>/dev/null | awk -F= -v v="$2" '$1 == v { t += $2 } END { print t + 0 }'; }
all() { cat target/runtest/$1.*/tally target/runtest/$1/tally 2>/dev/null | sed -n "s/^$2=//p" | tr -s ' ' '\n' | grep . | sort -u | sed 's/^/ /' | tr -d '\n'; }
same() { if [ "$1" = "$2" ]; then echo "ok  "; else echo "FAIL"; fi; }
# runs_here <file>: a run test eiderc supports (it does not answer `unsupported`)
runs_here() { case "$($new check --json "$1" 2>&1)" in *'"error":"unsupported"'*) return 1 ;; esac; }
# summary <part>: the summary lines of a sharded part, from its shards' tallies
summary() {
  case $1 in
    front) [ "$(sum front fbad)" = 0 ] && echo "ok   front end (lex+parse): $(sum front n) files agree with the recorded results"
      rbad=$(all front rbad)
      if [ -z "$rbad" ]; then echo "ok   recover: $(sum front n) files: the first of all the front-end errors is eiderc's, and without one the dump is eiderc's"
      else echo "FAIL recover: first error or dump differs from eiderc parse:$rbad"; fi ;;
    check)
      for x in checks own; do
        total=$(sum check ${x}_total); inscope=$(sum check ${x}_inscope); agree=$(sum check ${x}_agree)
        case $x in
          checks) echo "$(same "$agree" "$inscope") check: $agree/$inscope check tests in scope agree ($total tests, $((total - inscope)) out of scope)"
                  echo "     out of scope:$(all check checks_outside)" ;;
          own) echo "$(same "$agree" "$total") check: $agree/$inscope eiderc check cases agree (compiler/tests/check)" ;;
        esac
      done ;;
    run)
      for v in rtotal rscope ragree rexpected rsan rsan_ok rleak rleak_ok rkept; do eval "$v=$(sum run $v)"; done
      sans=$(all run sans)
      echo "$(same "$ragree" "$rscope") run: $ragree/$rscope run tests in scope agree ($rtotal tests; $rexpected compared with hand-written expected output)"
      echo "     out of scope:$(all run routside)"
      [ "$rkept" = 0 ] || echo "     $rkept of them passed before as exactly this program, with these tools, and were not run again (VERIFY_ALL=1 runs all)"
      [ -n "$sans" ] && echo "$(same "$rsan_ok" "$rsan") sanitize: $rsan_ok/$rsan runs at -O2 under -fsanitize={${sans# }} match"
      [ -n "$sans" ] && echo "$(same "$rleak_ok" "$rleak") leaks: $rleak_ok/$rleak runs end with no outstanding allocation (-DEI_RT_COUNT_ALLOCS)" ;;
    determinism) echo "$(same "$(sum determinism dok)" "$(sum determinism dtotal)") determinism: $(sum determinism dok)/$(sum determinism dtotal) programs give byte-identical LLVM IR again and from a copy at another path"
      echo "$(same "$(sum determinism pook)" "$(sum determinism pototal)") profile-off: $(sum determinism pook)/$(sum determinism pototal) emit-llvm outputs without --profile have no profiler in them" ;;
    meaning)
      m_ok=$(sum meaning m_ok); m_n=$(sum meaning m_n); m_skip=$(all meaning m_skip)
      [ "$m_ok" = "$m_n" ] && echo "ok   meaning: $m_ok/$m_n std, package and example tests give their .out with references by default"
      [ -n "$m_skip" ] && echo "skip meaning: $(printf '%s\n' $m_skip | paste -sd, - | sed 's/,/, /g') (they load a pinned library): $novendor"
      ;;
  esac
}
fail=0
if part front; then
n=0
fbad=0
rbad=""
for f in $(find . -name '*.ei' -not -path './target/*' -not -path './.claude/*' -not -path '*/deps/*' | sort | sharded); do
  n=$((n + 1))
  # no .front file: no lex or parse error expected
  p=$(recorded "${f#./}" front)
  want=""
  [ -f "$p" ] && want=$(cat "$p")
  $new parse --json "$f" >$tmp/rp 2>/dev/null
  $new parse --all-errors "$f" >$tmp/ra 2>&1
  got=$(head -1 $tmp/rp | grep '^{"error"' | norm)
  if [ -n "$got" ]; then
    [ "$(head -1 $tmp/rp)" = "$(head -1 $tmp/ra)" ] || rbad="$rbad $f"
  else
    cmp -s $tmp/rp $tmp/ra || rbad="$rbad $f"
  fi
  if [ -n "$BLESS" ]; then
    if [ -n "$got" ]; then mkdir -p "$(dirname "$p")"; printf '%s\n' "$got" >"$p"; else rm -f "$p"; fi
    want=$got
  fi
  if [ "$want" != "$got" ]; then
    echo "FAIL front end $f"
    echo "  expected: $want"
    echo "  eiderc: $got"
    fail=1
    fbad=1
  fi
done
[ -z "$rbad" ] || fail=1
tally n fbad rbad
fi
if part dumps; then
for f in compiler/tests/lex_ok/*.ei; do
  g="${f%.ei}.tokens"
  if [ -n "$BLESS" ]; then $new lex "$f" > "$g"; fi
  if $new lex "$f" | cmp -s - "$g"; then echo "ok   lex_ok $f"; else echo "FAIL lex_ok $f"; $new lex "$f" | diff "$g" - | head -10; fail=1; fi
done
for f in compiler/tests/parse_ok/*.ei; do
  g="${f%.ei}.ast"
  if [ -n "$BLESS" ]; then $new parse "$f" > "$g"; fi
  if $new parse "$f" | cmp -s - "$g"; then echo "ok   parse_ok $f"; else echo "FAIL parse_ok $f"; $new parse "$f" | diff "$g" - | head -10; fail=1; fi
done
# recover: every syntax error at once (see the top)
for f in compiler/tests/recover/*.src; do
  g="${f%.src}.recover"
  $new parse --all-errors "$f" >$tmp/recover 2>&1
  if [ -n "$BLESS" ]; then cp $tmp/recover "$g"; fi
  if cmp -s $tmp/recover "$g"; then echo "ok   recover $f"; else echo "FAIL recover $f"; diff "$g" $tmp/recover | head -10; fail=1; fi
done
fi
if part ir; then
for f in compiler/tests/ir/*.ei; do
  g="${f%.ei}.ir"
  if [ -n "$BLESS" ]; then $new ir "$f" > "$g"; fi
  if $new ir "$f" | cmp -s - "$g"; then echo "ok   ir $f"; else echo "FAIL ir $f"; $new ir "$f" | diff "$g" - | head -10; fail=1; fi
done

fi

# check: `check --json` against the recorded results
if part check; then
# usage: check_set <must-be-in-scope: 0|1> <name> files...; tallies <name>_total, _inscope, _agree, _outside
check_set() {
  strict=$1
  set=$2
  shift 2
  total=0
  inscope=0
  agree=0
  outside=""
  for f in $(printf '%s\n' "$@" | sharded); do
    total=$((total + 1))
    # `// mode: wasm` (as the compile-fail runner reads it): check as a WebAssembly module
    wf=""
    if grep -q '// mode: wasm' "$f"; then wf=--wasm; fi
    $new check --json $wf "$f" 2>&1 | norm >$tmp/check
    got=$(cat $tmp/check)
    case "$got" in
      *'"error":"unsupported"'*)
        outside="$outside $(basename "$f")"
        if [ "$strict" = 1 ]; then echo "FAIL check $f is out of scope: $got"; fail=1; fi
        continue
        ;;
    esac
    inscope=$((inscope + 1))
    bless "$f" check.json $tmp/check
    want=$(want_of "$f" check.json)
    if [ "$want" = "$got" ]; then
      agree=$((agree + 1))
    else
      echo "FAIL check $f"
      echo "  expected: $want"
      echo "  eiderc: $got"
      fail=1
    fi
  done
  for v in total inscope agree outside; do eval "${set}_$v=\$$v"; tally ${set}_$v; done
}
check_set 0 checks tests/checks/fail/*.ei tests/checks/pass/*.ei
check_set 1 own compiler/tests/check/fail/*.ei compiler/tests/check/pass/*.ei
fi

# lowers: what `check` accepts, the backend lowers: `emit-llvm` of every check/pass file with a `main`
# (a check-only file does not show that its program can be built, #283)
if part lowers; then
ltotal=0
lok=0
for f in compiler/tests/check/pass/*.ei; do
  grep -q '^fn main' "$f" && ! grep -q '// mode: wasm' "$f" || continue
  ltotal=$((ltotal + 1))
  if $new emit-llvm "$f" >/dev/null 2>$tmp/lowers; then lok=$((lok + 1)); else echo "FAIL lowers: emit-llvm $f"; head -3 $tmp/lowers; fail=1; fi
done
if [ "$lok" = "$ltotal" ]; then v="ok  "; else v="FAIL"; fi
echo "$v lowers: $lok/$ltotal accepted programs of compiler/tests/check/pass give LLVM IR"

fi

# multi: programs with several independent errors (compiler/tests/check/multi): everything
# `check --json` and `check` print, against the recorded results (X.check.json, X.check.err: every
# diagnostic in order, the summary, the --max-errors note); a first line `// args: <options>`
# adds options
if part multi; then
mtotal=0
magree=0
for f in compiler/tests/check/multi/*.ei; do
  mtotal=$((mtotal + 1))
  args=$(sed -n '1s|^// args: ||p' "$f")
  $new check --json $args "$f" 2>&1 | norm >$tmp/m_json
  $new check $args "$f" 2>&1 | norm >$tmp/m_err
  bless "$f" check.json $tmp/m_json
  bless "$f" check.err $tmp/m_err
  ok=1
  for k in check.json check.err; do
    p=$(recorded "$f" $k)
    if [ ! -f "$p" ] || ! cmp -s "$p" "$tmp/m_${k#check.}"; then
      echo "FAIL multi $f ($k)"
      if [ -f "$p" ]; then diff "$p" "$tmp/m_${k#check.}" | head -10; else echo "  (no recorded file $p)"; fi
      ok=0
      fail=1
    fi
  done
  [ $ok = 1 ] && magree=$((magree + 1))
done
if [ "$magree" = "$mtotal" ]; then echo "ok   multi: $magree/$mtotal programs with several errors report them all (compiler/tests/check/multi)"; else echo "FAIL multi: $magree/$mtotal programs with several errors agree"; fi

fi

# run: `run` / `test` (stdout, stderr, exit code) against the recorded results
if part run; then
# ASan/TSan need runtime libraries that may not be installed; UBSan in trap mode needs none
# The probe uses setjmp/longjmp, which traps and the test driver rely on: a sanitizer that cannot follow them (TSan
# on glibc 2.4x here: "can't find longjmp buf") would fail every trapping program, so it is skipped with the others.
sans="undefined"
sanprobe="address thread"
# EIDER_SANITIZERS=0 (verify.sh's release scope): no sanitizer or leak passes, which qualification runs
[ "${EIDER_SANITIZERS:-1}" = 0 ] && { sans=; sanprobe=; }
[ -z "$TC_PROGRAMS" ] || sanprobe=
printf '#include <setjmp.h>\nstatic jmp_buf j;\nstatic void jump(void) { longjmp(j, 1); }\nint main(void) { if (setjmp(j) == 0) jump(); return 0; }\n' >$tmp/probe.c
for s in $sanprobe; do
  if ${CC:-cc} -fsanitize=$s -o $tmp/probe $tmp/probe.c 2>/dev/null && $tmp/probe >/dev/null 2>&1; then
    sans="$sans $s"
  else
    [ $shard = 1 ] && echo "     skip $s sanitizer: its runtime library is not installed, or it cannot run a program that uses longjmp"
  fi
done
. scripts/test-passes.sh
# passed: the test $f $cmd is done; when all of it passed, remember that. (`was`: the state before it; $fail is this test's alone)
passed() {
  set -- $was
  [ $fail = 0 ] && [ -n "$pass" ] && { echo "$((rsan - $2)) $((rleak - $3))" >"$pass.$$" && mv "$pass.$$" "$pass"; }
  [ "$1" = 0 ] || fail=1
}
rtotal=0
rscope=0
ragree=0
rexpected=0
rsan=0
rsan_ok=0
rleak=0
rleak_ok=0
routside=""
rkept=0
for f in $(ls tests/run/*.ei compiler/tests/run/*.ei | sharded); do
  rtotal=$((rtotal + 1))
  unknown=1   # until its graph was made, or `check` said that eiderc supports it
  ok=1
  for cmd in run test; do
    if [ $cmd = test ] && ! has_tests "$f"; then continue; fi
    # did exactly this program pass, with these tools and this expected output? (scripts/test-passes.sh)
    pass=$(pass_key "$f" $cmd)
    if grep -q "internal error\|runtime error" $tmp/graph.said 2>/dev/null; then echo "FAIL run: eiderc graph $f: $(head -3 $tmp/graph.said)"; fail=1; rm -f $tmp/graph.said; fi
    [ -n "$pass" ] && unknown=
    if [ -n "$pass" ] && [ -f "$pass" ]; then
      read -r n1 n2 <"$pass"; rsan=$((rsan + n1)); rsan_ok=$((rsan_ok + n1)); rleak=$((rleak + n2)); rleak_ok=$((rleak_ok + n2)); rkept=$((rkept + 1))
      continue
    fi
    if [ -n "$unknown" ]; then
      case "$($new check --json "$f" 2>&1)" in *'"error":"unsupported"'*) ok=unsupported; break ;; esac
      unknown=
    fi
    was="$fail $rsan $rleak"; fail=0
    exp=""
    case "$f" in compiler/tests/run/*) exp="${f%.ei}.out" ;; esac
    [ $cmd = test ] && exp="${exp%.out}.test.out"
    outcome env EIDER_CFLAGS=-Werror EIDER_TEST_ALL=1 EIDER_KEPT=check $new $cmd "$f"
    cp $tmp/out $tmp/got
    if [ -n "$exp" ] && [ -f "$exp" ]; then
      # a regression for a deliberate fix: hand-written expected output, not the recorded results'
      { cat "$exp"; echo "--- stderr"; echo "--- exit 0"; } >$tmp/want
    else
      bless "$f" $cmd $tmp/got
      if [ -f "$(recorded "$f" $cmd)" ]; then cp "$(recorded "$f" $cmd)" $tmp/want; else echo "(no recorded file $(recorded "$f" $cmd))" >$tmp/want; fi
    fi
    if ! cmp -s $tmp/want $tmp/got; then
      echo "FAIL run: eiderc $cmd $f"
      diff $tmp/want $tmp/got | head -10
      ok=0
      fail=1
    fi
    # the same program at -O2 under each available sanitizer; the UBSan one also counts its allocations: none may
    # be left when the program ends normally
    for s in $sans; do
      # `// nosan: thread` in a test: not under that sanitizer (TSan runs out of stack inside
      # its own runtime before a stack overflow reaches the runtime's guard; core/RUNTIME.md)
      case " $(sed -n 's|^// nosan: ||p' "$f") " in *" $s "*) continue ;; esac
      rsan=$((rsan + 1))
      flags="-Werror -O2 -fsanitize=$s -DEI_RT_CHECK_INVARIANTS"
      [ $s = undefined ] && flags="$flags -fsanitize-undefined-trap-on-error -DEI_RT_COUNT_ALLOCS"
      outcome env EIDER_TEST_ALL=1 EIDER_CFLAGS="$flags" $new $cmd "$f"
      if [ $s = undefined ]; then
        rleak=$((rleak + 1))
        leakline=$(grep '^eider: outstanding allocations: ' $tmp/e)
        if grep -q '^--- exit 0$' $tmp/out && [ "$leakline" != "eider: outstanding allocations: 0" ]; then
          echo "FAIL leaks: eiderc $cmd $f: ${leakline:-no allocation report}"
          fail=1
        else
          rleak_ok=$((rleak_ok + 1))
        fi
        grep -v '^eider: outstanding allocations: ' $tmp/out >$tmp/out2; mv $tmp/out2 $tmp/out
      fi
      if cmp -s $tmp/got $tmp/out; then
        rsan_ok=$((rsan_ok + 1))
      else
        echo "FAIL sanitize ($s): eiderc $cmd $f"
        diff $tmp/got $tmp/out | head -10
        # (what it said, when the program's own missing output fills those lines)
        sed -n '/^--- stderr/,$p' $tmp/out | head -12 | sed 's/^/    /'
        fail=1
      fi
    done
    passed
  done
  [ $ok = unsupported ] && { routside="$routside $(basename "$f")"; continue; }
  rscope=$((rscope + 1))
  if [ $ok = 1 ]; then
    ragree=$((ragree + 1))
    case "$f" in compiler/tests/run/*) [ -f "${f%.ei}.out" ] && rexpected=$((rexpected + 1)) ;; esac
  fi
done
tally rtotal rscope ragree rexpected rsan rsan_ok rleak rleak_ok rkept routside sans
fi

# determinism: the same input gives byte-identical LLVM IR, also from another directory; and profile-off: that IR,
# the one without --test and the compiler's have no trace of the profiler (docs/runtime.md "Profiler": zero cost)
if part determinism; then
det=$(pwd)/target/determinism.$shard
rm -rf $det
mkdir -p $det/a $det/b/tests
cp -R tests/run $det/a/run
# compiler/tests/run is in package eiderc: the copy is too (module names come from the package)
cp compiler/eider.toml $det/b/eider.toml
cp -R compiler/tests/run $det/b/tests/run
dtotal=0
dok=0
pototal=0
pook=0
# no_profiler <file> <what>: calls nothing of the profiler and declares none of its globals (the compiler's string
# constants name it: only calls and globals count)
no_profiler() {
  pototal=$((pototal + 1))
  if grep -q '^define' "$1" && ! grep -q '^ *\(%[A-Za-z0-9_.]* = \)\{0,1\}call [^"]*@ei_prof\|^@ei_prof' "$1"; then
    pook=$((pook + 1))
  else
    echo "FAIL profile-off: emit-llvm $2 has the profiler in it (or failed)"
    grep -m3 'ei_prof' "$1"
    fail=1
  fi
}
for f in $(ls tests/run/*.ei compiler/tests/run/*.ei | sharded); do
  runs_here "$f" || continue
  dtotal=$((dtotal + 1))
  case "$f" in tests/*) dir=tests ;; *) dir=compiler/tests ;; esac
  case "$f" in tests/*) copy=$det/a ;; *) copy=$det/b/tests ;; esac
  rel="run/$(basename "$f")"
  (cd $dir && "$anew" emit-llvm "$rel" --test) >$tmp/c1 2>&1
  (cd $copy && "$anew" emit-llvm "$rel" --test) >$tmp/c3 2>&1
  no_profiler $tmp/c1 "$f --test"
  $new emit-llvm "$f" >$tmp/p1 2>&1
  no_profiler $tmp/p1 "$f"
  if cmp -s $tmp/c1 $tmp/c3; then
    dok=$((dok + 1))
  else
    echo "FAIL determinism: emit-llvm $f"
    diff $tmp/c1 $tmp/c3 | head -10
    fail=1
  fi
done
if [ $shard = 1 ]; then $new emit-llvm compiler/main.ei >$tmp/p1 2>&1; no_profiler $tmp/p1 compiler/main.ei; fi
tally dtotal dok pototal pook
rm -rf $det
fi
if part names; then
# the C name clash check stops lowering loudly (exit 3 and both names)
$new emit-llvm compiler/tests/lower/clash.ei >$tmp/o 2>$tmp/e
code=$?
if [ $code = 3 ] && grep -q 'C name clash: `f_Sq__area` names both `Sq__area` and `Sq.area`' $tmp/e; then
  echo "ok   names: a C name clash is an internal error (compiler/tests/lower/clash.ei)"
else
  echo "FAIL names: compiler/tests/lower/clash.ei exited $code: $(cat $tmp/e)"
  fail=1
fi

fi
if part export; then
# export: `eiderc build --lib`, its header, and checking as a library
if out=$(EIDER=$new sh tests/export/run.sh 2>&1); then echo "$out (eiderc)"; else echo "FAIL tests/export with eiderc: $out"; fail=1; fi
if out=$(sh compiler/tests/export/run.sh $new 2>&1); then echo "$out"; else echo "$out"; fail=1; fi
lagree=0
ltotal=0
for f in tests/export/mathlib.ei compiler/tests/export/shapes.ei compiler/tests/export/nested.ei tests/run/ffi.ei tests/checks/pass/pass_import_and_ffi.ei; do
  ltotal=$((ltotal + 1))
  $new check --lib --json "$f" 2>&1 | norm >$tmp/l_got
  bless "$f" check-lib.json $tmp/l_got
  want=$(want_of "$f" check-lib.json)
  got=$(cat $tmp/l_got)
  if [ "$want" != "$got" ]; then
    echo "FAIL check --lib $f"
    echo "  expected: $want"
    echo "  eiderc: $got"
    fail=1
    continue
  fi
  # nested.ei: the recorded header lacked the inner record's typedef, so there is no
  # recorded results for it (compiler/tests/export/run.sh compiles eiderc's)
  case "$f" in tests/export/*|*/shapes.ei)
    $new emit-header "$f" 2>&1 | norm >$tmp/h_got
    bless "$f" emit-header $tmp/h_got
    if ! cmp -s "$(recorded "$f" emit-header)" $tmp/h_got; then
      echo "FAIL emit-header $f"
      fail=1
      continue
    fi
  esac
  lagree=$((lagree + 1))
done
if [ "$lagree" = "$ltotal" ]; then v="ok  "; else v="FAIL"; fi
echo "$v export: $lagree/$ltotal files agree on check --lib and emit-header"

fi
if part wasm; then
# wasm: `check --wasm` and `emit-header --wasm` (the .d.ts and the loader) equal the
# recorded results; core/wasm and the emitted C compile as strict freestanding C; and, when clang
# has the wasm32 target and wasm-ld and node are installed, `build --wasm` modules behave
# as recorded (compiler/tests/wasm/run.sh; it skips with the reason otherwise)
wagree=0
wtotal=0
for f in tests/wasm/*.ei compiler/tests/wasm/*.ei compiler/tests/wasm/check/*.ei; do
  wtotal=$((wtotal + 1))
  $new check --wasm --json "$f" 2>&1 | norm >$tmp/w_got
  $new emit-header --wasm "$f" 2>&1 | norm >$tmp/h_got
  bless "$f" check-wasm.json $tmp/w_got
  bless "$f" emit-header-wasm $tmp/h_got
  want=$(want_of "$f" check-wasm.json)
  got=$(cat $tmp/w_got)
  if [ "$want" != "$got" ] || ! cmp -s "$(recorded "$f" emit-header-wasm)" $tmp/h_got; then
    echo "FAIL check --wasm / emit-header --wasm $f"
    fail=1
    continue
  fi
  wagree=$((wagree + 1))
done
if [ "$wagree" = "$wtotal" ]; then v="ok  "; else v="FAIL"; fi
echo "$v wasm: $wagree/$wtotal files agree on check --wasm and emit-header --wasm"
if out=$(sh compiler/tests/wasm/run.sh $new 2>&1); then echo "$out"; else echo "$out"; fail=1; fi
fi
if part sandbox; then
# the runtime capability sandbox (tests/sandbox/run.sh; it skips with the reason where the kernel refuses a filter)
if out=$(EIDERC=$new sh tests/sandbox/run.sh 2>&1); then echo "$out"; else echo "$out"; fail=1; fi
fi
if part unit; then
# unit: compiler modules driven by a program in compiler/tests/unit, compared with the .out
# (hand-checked: sha256.out against FIPS 180-4 and sha256sum)
for f in compiler/tests/unit/*.ei; do
  outcome env EIDER_CFLAGS=-Werror $new run "$f"
  { cat "${f%.ei}.out"; echo "--- stderr"; echo "--- exit 0"; } >$tmp/want
  if cmp -s $tmp/want $tmp/out; then echo "ok   unit $f"; else echo "FAIL unit $f"; diff $tmp/want $tmp/out | head -10; fail=1; fi
done

fi
if part ide; then
# ide: the IDE analysis against its goldens. They say nothing about what is inside std and core, or a line added
# there would change them: a name defined there is shown with its file instead of its number, as the dump itself
# does for the prelude.
own='$1 ~ /^<root>\// { next }
  /^[a-z]/ { part = $1 }
  part == "symbols" && $4 ~ /^<root>\// { split($4, a, ":"); file[$1] = a[1]; next }
  part == "refs" && $3 in file { sub(" -> " $3 " ", " -> " file[$3] " ") }
  { print }'
for f in compiler/tests/ide/*.ei; do
  g="${f%.ei}.ide"
  ov=$(sed -n 's|^// overlay: \([^ ]*\) \([^ ]*\)$|--overlay \1 \2|p' "$f")
  # (absolute, so toolchain files are <root>/... however $new is spelled)
  $anew ide "$f" $ov 2>&1 | norm | awk "$own" >$tmp/ide
  if [ -n "$BLESS" ]; then cp $tmp/ide "$g"; fi
  if cmp -s $tmp/ide "$g"; then echo "ok   ide $f"; else echo "FAIL ide $f"; diff "$g" $tmp/ide | head -10; fail=1; fi
done

fi
if part packages; then
# packages: package-qualified modules and bare imports in the multi-package layout of
# compiler/tests/pkgs (docs/compiler.md, "C8.3: packages and modules"). Each file starting
# `// pkgtest: <run|check|ide>` gives X.out (stdout, stderr, exit; `ide`: its dump), with
# git dependencies from the store compiler/tests/pkgs/home. The program's LLVM IR is the same
# from a copy of the layout at another path.
pk_total=0
pk_ok=0
for f in $(grep -rl '^// pkgtest: ' compiler/tests/pkgs --include='*.ei' | sort); do
  pk_total=$((pk_total + 1))
  how=$(sed -n '1s|^// pkgtest: ||p' "$f")
  if [ "$how" = ide ]; then
    EIDER_HOME=$(pwd)/compiler/tests/pkgs/home $new ide "$f" 2>&1 | norm >$tmp/out
  else
    outcome env EIDER_HOME=$(pwd)/compiler/tests/pkgs/home EIDER_CFLAGS=-Werror $new $how "$f"
  fi
  g="${f%.ei}.out"
  if [ -n "$BLESS" ]; then cp $tmp/out "$g"; fi
  if cmp -s $tmp/out "$g"; then pk_ok=$((pk_ok + 1)); else echo "FAIL packages $f"; diff "$g" $tmp/out | head -10; fail=1; fi
done
# a file in no package (copied out of compiler/, which is package eiderc)
mkdir -p target/pkgloose
cp compiler/tests/pkgs/loose.src target/pkgloose/loose.ei
pk_total=$((pk_total + 1))
outcome $new check target/pkgloose/loose.ei
if [ -n "$BLESS" ]; then cp $tmp/out compiler/tests/pkgs/loose.out; fi
if cmp -s $tmp/out compiler/tests/pkgs/loose.out; then pk_ok=$((pk_ok + 1)); else echo "FAIL packages compiler/tests/pkgs/loose.src"; diff compiler/tests/pkgs/loose.out $tmp/out | head -10; fail=1; fi
pkc=target/pkgcopy
rm -rf $pkc
mkdir -p $pkc
cp -R compiler/tests/pkgs $pkc/pkgs
(cd compiler/tests/pkgs/app && EIDER_HOME=$(pwd)/../home "$anew" emit-llvm main.ei) >$tmp/c1 2>&1
(cd $pkc/pkgs/app && EIDER_HOME=$(pwd)/../home "$anew" emit-llvm main.ei) >$tmp/c2 2>&1
if cmp -s $tmp/c1 $tmp/c2 && grep -q 'f_util__0geo__name' $tmp/c1; then pk_ok=$((pk_ok + 1)); else echo "FAIL packages: emit-llvm of compiler/tests/pkgs/app/main.ei differs from a copy's (or lacks the package names)"; diff $tmp/c1 $tmp/c2 | head -10; fail=1; fi
pk_total=$((pk_total + 1))
# a package's C code (native.ei): a changed header compiles what includes it again; a flag that could run other code and a pattern
# that nothing matches are errors; an object alone can't have it
pkn() { (cd $pkc/pkgs/app && EIDER_HOME=$(pwd)/../home "$anew" "$@" 2>&1); }
sed 's/CFFI_ADD 0/CFFI_ADD 5/' compiler/tests/pkgs/cffi/c/include/cffi.h >$pkc/pkgs/cffi/c/include/cffi.h
pkn run grants_ok.ei | tail -1 >$tmp/c1
pkn build grants_ok.ei --object | grep -o "this package has C code" >>$tmp/c1
sed 's/"-DCFFI_STEP=2"/"-fplugin=x.so"/' compiler/tests/pkgs/cffi/eider.toml >$pkc/pkgs/cffi/eider.toml
pkn run grants_ok.ei | grep -o "the flag .* is not allowed" >>$tmp/c1
sed 's#"c/\*.c"#"d/*.c"#' compiler/tests/pkgs/cffi/eider.toml >$pkc/pkgs/cffi/eider.toml
pkn run grants_ok.ei | grep -o "no file matches .*" >>$tmp/c1
printf '%s\n' 15101 "this package has C code" 'the flag `-fplugin=x.so` is not allowed' 'no file matches `d/*.c` in `sources`' >$tmp/c2
if cmp -s $tmp/c1 $tmp/c2; then pk_ok=$((pk_ok + 1)); else echo "FAIL packages: a package's C code"; diff $tmp/c2 $tmp/c1; fail=1; fi
pk_total=$((pk_total + 1))
# the build program of a project (steps.ei, std/build): which steps run after which change, for run, test and build, also from
# another directory; its output isn't the program's; a failed step ends the build
bst=target/stepscopy
rm -rf $bst
cp -R compiler/tests/steps $bst
bs() { echo "== $1"; shift; (cd "${BS_IN:-$bst}" && "$anew" "$@") >$tmp/bo 2>$tmp/be; s=$?; { cat $tmp/bo; echo "-- stderr"; cat $tmp/be; echo "-- exit $s"; } | norm; }
{
  bs "first" run main.ei
  bs "nothing changed" run main.ei
  echo 'p {}' >>$bst/web/css/a.css; bs "a file changed" run main.ei
  echo 'q {}' >$bst/web/css/b.css; bs "a new file" run main.ei
  rm $bst/target/page.html; bs "its output is gone" run main.ei
  touch $bst/web/index.html; rm $bst/web/css/b.css; echo 'q {}' >$bst/web/css/b.css; bs "the same again" run main.ei
  echo 'r {}' >>$bst/web/css/b.css; bs "tests" test --all
  echo 's {}' >>$bst/web/css/b.css; BS_IN=.; bs "from elsewhere" build $bst/main.ei -o $bst/target/out; BS_IN=
  sed 's#"web/\*\*"#"wep/**"#' compiler/tests/steps/build.ei >$bst/build.ei; bs "a pattern without a file" run main.ei
  echo 'fn main() { panic("not a build program") }' >$bst/build.ei; bs "another program of that name" run main.ei
} >$tmp/bsout 2>&1
if [ -n "$BLESS" ]; then cp $tmp/bsout compiler/tests/steps.out; fi
if cmp -s $tmp/bsout compiler/tests/steps.out; then pk_ok=$((pk_ok + 1)); else echo "FAIL packages: the build program"; diff compiler/tests/steps.out $tmp/bsout | head -40; fail=1; fi
pk_total=$((pk_total + 1))
if [ "$pk_ok" = "$pk_total" ]; then v="ok  "; else v="FAIL"; fi
echo "$v packages: $pk_ok/$pk_total multi-package cases (compiler/tests/pkgs) give their .out, and the same LLVM IR from a copy"
fi
if part coverage; then
# coverage: `test --coverage --lcov` (cover.ei, docs/compiler.md "C8.77") gives the recorded report and
# tracefile for a file whose tests run threads (the shared counters) and for a package (one merged report over
# the files' runs); `.out` is the report, then the lcov file
cv_ok=1
mkdir -p target/cov
outcome $new test compiler/tests/cover/threads.ei --coverage --lcov $(pwd)/target/cov/threads.info
{ cat $tmp/out; norm <target/cov/threads.info; } >$tmp/covt
if [ -n "$BLESS" ]; then cp $tmp/covt compiler/tests/cover/threads.out; fi
cmp -s $tmp/covt compiler/tests/cover/threads.out || { echo "FAIL coverage threads.ei"; diff compiler/tests/cover/threads.out $tmp/covt | head -10; cv_ok=0; fail=1; }
(cd compiler/tests/cover/pkg && "$anew" test --coverage --lcov $(pwd)/../../../../target/cov/pkg.info) >$tmp/o 2>$tmp/e
cv_code=$?
{ cat $tmp/o; echo "--- stderr"; cat $tmp/e; echo "--- exit $cv_code"; norm <target/cov/pkg.info; } | norm >$tmp/covp
if [ -n "$BLESS" ]; then cp $tmp/covp compiler/tests/cover/pkg.out; fi
cmp -s $tmp/covp compiler/tests/cover/pkg.out || { echo "FAIL coverage pkg"; diff compiler/tests/cover/pkg.out $tmp/covp | head -10; cv_ok=0; fail=1; }
# the program without --coverage has no probes
$new emit-llvm compiler/tests/cover/threads.ei --test >$tmp/o 2>&1
grep -q ei_cov_hit $tmp/o && { echo "FAIL coverage: emit-llvm without --coverage mentions ei_cov_hit"; cv_ok=0; fail=1; }
# per function (#30): `--coverage-functions` prints the lines run of each function (generic instances as one
# function, a closure's lines in the function it is written in) and the tracefile has FN/FNDA records;
# `--coverage-min` fails the run (exit 1, a line on stderr) when the total is below it, for a file and for
# a package's one report (also with --jobs), and passes at the total itself; `--filter` reaches every file of a
# package run; a bad percentage is a usage error
outcome $new test compiler/tests/cover/fns.ei --coverage-functions --coverage-min 90 --lcov $(pwd)/target/cov/fns.info
{ cat $tmp/out; norm <target/cov/fns.info; } >$tmp/covf
if [ -n "$BLESS" ]; then cp $tmp/covf compiler/tests/cover/fns.out; fi
cmp -s $tmp/covf compiler/tests/cover/fns.out || { echo "FAIL coverage fns.ei"; diff compiler/tests/cover/fns.out $tmp/covf | head -10; cv_ok=0; fail=1; }
: >$tmp/covq
for opts in "--coverage-functions --coverage-min 60" "--coverage-min 63.7 --jobs 2" "--coverage-functions --filter twice"; do
  (cd compiler/tests/cover/pkg && "$anew" test $opts) >$tmp/o 2>$tmp/e
  cv_code=$?
  { echo "\$ eiderc test $opts"; cat $tmp/o; echo "--- stderr"; cat $tmp/e; echo "--- exit $cv_code"; } | norm >>$tmp/covq
done
if [ -n "$BLESS" ]; then cp $tmp/covq compiler/tests/cover/pkg-fns.out; fi
cmp -s $tmp/covq compiler/tests/cover/pkg-fns.out || { echo "FAIL coverage pkg (functions, minimum)"; diff compiler/tests/cover/pkg-fns.out $tmp/covq | head -10; cv_ok=0; fail=1; }
for bad in "" x 100.1 7.25 -1; do
  $new test compiler/tests/cover/fns.ei --coverage-min $bad >/dev/null 2>$tmp/e
  [ $? = 2 ] && grep -q -e '--coverage-min' $tmp/e || { echo "FAIL coverage: --coverage-min '$bad' is not a usage error"; cv_ok=0; fail=1; }
done
$new build compiler/tests/cover/fns.ei --coverage-functions >/dev/null 2>&1
[ $? = 2 ] || { echo "FAIL coverage: build --coverage-functions is not a usage error"; cv_ok=0; fail=1; }
if [ $cv_ok = 1 ]; then v="ok  "; else v="FAIL"; fi
echo "$v coverage: test --coverage and --lcov (a file with threads, a package) give the recorded report and tracefile; --coverage-functions and --coverage-min theirs"
fi
if part testopts; then
# test options (#30; docs/compiler.md "C8.58"): `--filter NAME` runs the tests whose name has NAME and counts
# the others, `--bench` makes `testing.bench` run as often as it says (the time is written N), `--fuzz N`
# sets the generated inputs of `testing.fuzz`, whose failure names the input; compiler/tests/driver/testopts.out
# has the runs. Then a failed property test again by the replay code it printed, `--seed` and `--failed` (C8.137)
to_ok=1
: >$tmp/topts
for opts in --all --failed "--filter alpha" "--filter alpha --all" "--filter alpha --bench" "--filter beta --fuzz 2" "--filter gamma --seed 8" --replay "--replay 00000000-p0000000000000000-00"; do
  [ "$opts" = --replay ] && opts="--replay $(sed -n 's/.*gamma.*//; s/.* --replay //p' $tmp/out)"
  outcome $new test compiler/tests/driver/testopts.ei $opts
  { echo "\$ eiderc test testopts.ei $opts"; sed 's/[0-9][0-9]* ns\/run/N ns\/run/; s|std/testing\.ei:[0-9]*|std/testing.ei:N|' $tmp/out; } >>$tmp/topts
done
if [ -n "$BLESS" ]; then cp $tmp/topts compiler/tests/driver/testopts.out; fi
cmp -s $tmp/topts compiler/tests/driver/testopts.out || { echo "FAIL test options"; diff compiler/tests/driver/testopts.out $tmp/topts | head -10; to_ok=0; fail=1; }
if [ $to_ok = 1 ]; then v="ok  "; else v="FAIL"; fi
echo "$v test options: test --filter, --bench, --fuzz N, --seed, --replay and --failed give the recorded runs (compiler/tests/driver/testopts.ei)"
fi
if part meaning; then
# meaning: std's, the packages' and the examples' tests (run by verify.sh with the seed, where
# `let` copies) give their .out with this compiler too, where `let` of a place is a reference
# (docs/compiler.md, "C8.6"); a difference is code that relied on the copy
m_ok=0; m_n=0; m_skip=
for f in $(for f in tests/std/*.ei packages/*/tests/*.ei examples/*/tests/*.ei; do [ -f "${f%.ei}.out" ] && echo "$f"; done | sharded); do
  case $TC_NO_STD$f in 1tests/std/*) continue ;; esac   # scripts/check-platform.sh runs them itself
  m_n=$((m_n + 1))
  in="${f%.ei}.in"; [ -f "$in" ] || in=/dev/null
  case $f in
    tests/std/*) got=$(EIDER_STD_TEST=set $new run "$f" <"$in" 2>&1; echo "exit $?") ;;
    *) got=$($new run "$f" </dev/null 2>&1) ;;
  esac
  # X.next.out: what this compiler prints where it deliberately differs from the seed (a
  # fix the seed doesn't have yet; it replaces X.out when the seed is regenerated)
  want="${f%.ei}.out"; [ -f "${f%.ei}.next.out" ] && want="${f%.ei}.next.out"
  if [ "$got" = "$(cat "$want")" ]; then m_ok=$((m_ok + 1))
  # a package test that loads a pinned library which isn't there (E0810 at .vendor/<name>)
  elif [ -n "$novendor" ] && printf '%s\n' "$got" | grep -q 'E0810.*/\.vendor/'; then m_n=$((m_n - 1)); m_skip="$m_skip $f"
  else echo "FAIL meaning: $f"; printf '%s\n' "$got" | diff "$want" - | head -10; fail=1; fi
done
tally m_ok m_n m_skip
fi
if part compile-fail; then
# compile-fail: `eiderc test --compile-fail` against the recorded runner output (the recorded results'
# <dir>.compile-fail: the output, then `--- exit <code>`)
for d in compiler/tests/check compiler/tests/suite; do
  $new test --compile-fail $d >$tmp/cf_o 2>&1
  gcode=$?
  { norm <$tmp/cf_o; echo "--- exit $gcode"; } >$tmp/cf_got
  [ -n "$BLESS" ] && cp $tmp/cf_got $O/$d.compile-fail
  if [ $d = compiler/tests/check ] && [ $gcode != 0 ]; then
    # its own cases must all pass, whatever is recorded: BLESS=1 would record a failing one as expected
    echo "FAIL compile-fail: test --compile-fail $d has failing cases (exit $gcode)"
    grep '^  FAIL' $tmp/cf_got | head -10
    fail=1
  elif cmp -s $O/$d.compile-fail $tmp/cf_got; then
    echo "ok   compile-fail: test --compile-fail $d equals the recorded results ($(grep 'error-code coverage' $tmp/cf_got))"
  else
    echo "FAIL compile-fail: test --compile-fail $d (exit $gcode)"
    diff $O/$d.compile-fail $tmp/cf_got | head -10
    fail=1
  fi
done
fi
if part compile-fail-checks; then
# tests/checks: files eiderc can't check (`unsupported`) are `skip`; every other line is the
# recorded results'
$new test --compile-fail tests/checks >$tmp/cf_o 2>&1
gcode=$?
norm <$tmp/cf_o >$tmp/cf_got
[ -n "$BLESS" ] && { cat $tmp/cf_got; echo "--- exit $gcode"; } >$O/tests/checks.compile-fail
sed '$d' $O/tests/checks.compile-fail >$tmp/cf_want
grep '^  skip ' $tmp/cf_got | awk '{print "  ok   " $2 " "}' >$tmp/cf_skipped
grep -v -F -f $tmp/cf_skipped $tmp/cf_want | grep -v 'passed, .* failed; error-code coverage' | grep -v '^codes without' >$tmp/cf_w
grep -v '^  skip ' $tmp/cf_got | grep -v 'skipped (not yet supported by eiderc)' | grep -v 'passed, .* failed; error-code coverage' | grep -v '^codes without' >$tmp/cf_g
# the skipped-count line is followed by a blank line of its own
uniq $tmp/cf_w >$tmp/cf_w2
uniq $tmp/cf_g >$tmp/cf_g2
summary=$(grep 'error-code coverage' $tmp/cf_got)
if [ $gcode = 0 ] && cmp -s $tmp/cf_w2 $tmp/cf_g2 && echo "$summary" | grep -q ' 0 failed'; then
  echo "ok   compile-fail: tests/checks: $summary; skipped:$(grep '^  skip ' $tmp/cf_got | awk '{printf " %s", $2}')"
  grep '^codes without' $tmp/cf_got | sed 's/^/     /'
else
  echo "FAIL compile-fail: tests/checks (exit $gcode): $summary"
  diff $tmp/cf_w2 $tmp/cf_g2 | head -10
  fail=1
fi

fi
if part profile; then
# profile: programs built with --profile write the profile they should
# (compiler/tests/profile/*.ei; docs/runtime.md "Profile format"). `fnid NAME FILE` is the id of
# function NAME in profile FILE, `at TEXT SRC` the line of TEXT in source SRC; a check is a
# grep of the profile.
pdir=$(pwd)/target/proftest
rm -rf $pdir
mkdir -p $pdir
fnid() { sed -n "s/^{\"t\":\"fn\",\"id\":\([0-9]*\),\"name\":\"$1\",.*/\1/p" "$2" | head -1; }
at() { grep -n -F "$1" "$2" | head -1 | cut -d: -f1; }
pfail=0
pcheck() { if ! grep -q -- "$1" "$2"; then echo "FAIL profile: $3 (no \`$1\` in $2)"; pfail=1; fi; }
pbuild() { EIDER_CACHE=off $new build compiler/tests/profile/$1.ei --profile -o $pdir/$1 >$pdir/$1.build 2>&1 || { echo "FAIL profile: build $1"; cat $pdir/$1.build; pfail=1; }; }
for t in cow conc tasks cpu ref_trap; do pbuild $t; done
# memory events
(cd $pdir && EIDER_PROF=$pdir/cow.prof ./cow >cow.out 2>&1)
src=compiler/tests/profile/cow.ei
p=$pdir/cow.prof
pcheck '"clean_exit":true' $p "cow: main returned"
# (edit is straight-line code that calls nothing, so it has no frame of its own: its
# unshares count for main, at the call)
pcheck "\"kind\":\"cow\",\"fn\":$(fnid main $p),\"line\":$(at 'kept.push(edit(d))' $src),\"n\":50," $p "cow: 50 unshares by edit, at main's call"
pcheck "\"kind\":\"copy\",\"fn\":$(fnid snap $p),\"line\":$(at 't += d.copy()' $src),\"n\":30," $p "cow: 30 .copy() in snap"
pcheck "\"kind\":\"grow\",\"fn\":$(fnid fill $p),\"line\":$(at 'l.push(i)' $src)," $p "cow: List growth in fill"
pcheck "\"kind\":\"rehash\",\"fn\":$(fnid index $p),\"line\":$(at 'm.insert(i' $src)," $p "cow: Map rehashes in index"
pcheck "\"kind\":\"drop\",\"fn\":$(fnid guarded $p),\"line\":$(at 'let g = Guard(i)' $src),\"n\":20," $p "cow: 20 Drop calls in guarded"
pcheck '"live":0,"live_n":0' $p "cow: nothing live at the end"
# waits and labels on threads
(cd $pdir && EIDER_TASKS=threads EIDER_PROF=$pdir/conc.prof ./conc >conc.out 2>&1)
p=$pdir/conc.prof
src=compiler/tests/profile/conc.ei
pcheck "\"kind\":\"lock\",\"fn\":$(fnid bump $p),\"line\":$(at 'm.update(' $src)," $p "conc: lock waits in bump"
pcheck "\"kind\":\"recv\",\"fn\":$(fnid main $p),\"line\":$(at 'c.recv()' $src)," $p "conc: receive waits in main"
pcheck "\"kind\":\"spawn\",\"fn\":$(fnid main $p),\"line\":$(at 'ts.push(spawn(' $src),\"n\":8," $p "conc: 8 spawns"
pcheck '"key":"work","value":"bump"' $p "conc: the label"
# (9 threads: main and 8 spawns; main ends too, since it runs on a runtime thread: ei_main)
pcheck '"threads_started":9,"threads_exited":9' $p "conc: threads"
grep -q '^320$' $pdir/conc.out || { echo "FAIL profile: conc output"; pfail=1; }
# tasks: the waits of tasks (descriptor, timer, join) and the tasks where they were spawned
(cd $pdir && EIDER_PROF=$pdir/tasks.prof ./tasks >tasks.out 2>&1)
p=$pdir/tasks.prof
src=compiler/tests/profile/tasks.ei
pcheck "\"kind\":\"task\",\"fn\":$(fnid main $p),\"line\":$(at 'ts.push(spawn(' $src),\"n\":20," $p "tasks: 20 tasks, counted where they were spawned"
pcheck '"kind":"sleep",' $p "tasks: timer waits"
pcheck '"kind":"fd",' $p "tasks: descriptor waits"
pcheck '"kind":"join",' $p "tasks: join waits"
grep -q '^210$' $pdir/tasks.out || { echo "FAIL profile: tasks output"; pfail=1; }
# cpu samples, labels, a snapshot and the file at exit
(cd $pdir && EIDER_PROF=$pdir/cpu.prof EIDER_PROF_HZ=500 ./cpu >cpu.out 2>&1)
p=$pdir/cpu.prof
pcheck '"reason":"exit"' $p "cpu: the profile at exit"
hot=$(fnid hot $p)
pcheck "\"kind\":\"cpu\",\"label\":1,.*\[$hot,[0-9]*\]\]}" $p "cpu: samples in hot under its label"
pcheck '"key":"phase","value":"hot"' $p "cpu: the label"
grep -q '^snapshot$' $pdir/cpu.out || { echo "FAIL profile: cpu snapshot ($(cat $pdir/cpu.out))"; pfail=1; }
# EIDER_PROF=off: no file
(cd $pdir && EIDER_PROF=off ./cpu >off.out 2>&1)
grep -q '^false$' $pdir/off.out || { echo "FAIL profile: EIDER_PROF=off still profiles"; pfail=1; }
# a trap still writes the profile, with the Ref conflict
(cd $pdir && EIDER_PROF=$pdir/ref.prof ./ref_trap >ref.out 2>&1)
[ $? = 101 ] || { echo "FAIL profile: ref_trap exit"; pfail=1; }
pcheck '"kind":"ref",' $pdir/ref.prof "ref_trap: the conflict"
# under the sanitizers the toolchain has (ASan+UBSan, TSan), the waits program again
profsans="address,undefined thread"
[ "${EIDER_SANITIZERS:-1}" = 0 ] && profsans=
for san in $(echo $profsans); do
  printf '#include <setjmp.h>\nstatic jmp_buf j;\nstatic void jump(void) { longjmp(j, 1); }\nint main(void) { if (setjmp(j) == 0) jump(); return 0; }\n' > $pdir/probe.c
  ${CC:-cc} -fsanitize=$san -o $pdir/probe $pdir/probe.c 2>/dev/null && $pdir/probe >/dev/null 2>&1 || { echo "skip profile: no -fsanitize=$san"; continue; }
  for t in conc cow; do
    EIDER_CACHE=off EIDER_CFLAGS="-fsanitize=$san -fno-sanitize-recover=all -g" $new build compiler/tests/profile/$t.ei --profile -o $pdir/$t.san >$pdir/san.log 2>&1 || { echo "FAIL profile: build $t (-fsanitize=$san)"; pfail=1; continue; }
    (cd $pdir && TSAN_OPTIONS="halt_on_error=1 exitcode=66" EIDER_PROF=$pdir/$t.san.prof ./$t.san >$t.san.out 2>&1) || { echo "FAIL profile: $t under -fsanitize=$san"; head -20 $pdir/$t.san.out; pfail=1; }
  done
done
if [ $pfail = 0 ]; then echo "ok   profile: --profile programs record CPU, labels, allocation, copy-on-write, .copy(), growth, Drop, lock, channel, thread and Ref events at their sites (also under the sanitizers)"; else fail=1; fi

fi
if part frontend; then
# front-end time (#262): the compiler's own front end and IR, the largest program here. A checker that
# copies its tables (the cause of #8, which made a large program take minutes) shows as system time
# far above user time, so that is what is bounded, not the wall clock of a loaded machine.
ft=$( ($new emit-llvm compiler/main.ei >/dev/null 2>&1; times) | tail -1 )
fsecs() { echo "$1" | awk '{ split($0, a, "m"); sub(/s$/, "", a[2]); printf "%d", a[1] * 60 + a[2] }'; }
fu=$(fsecs "${ft%% *}"); fsy=$(fsecs "${ft##* }")
if [ "$fsy" -le $((fu * 2 + 5)) ] && [ "$fu" -le 120 ]; then
  echo "ok   front end: emit-llvm of the compiler takes ${fu}s user and ${fsy}s system (system time bounded by twice the user time + 5s, user by 120s)"
else
  echo "FAIL front end: emit-llvm compiler/main.ei took ${fu}s user and ${fsy}s system: system time should stay under twice the user time + 5s, user under 120s (#262)"; fail=1
fi

# sys.ARCH with a cross compiler as EIDER_LLVM_CC (#264): clang decides the machine, not the compiler's
# own. The release's arm64 binaries are built this way, and must say aarch64.
printf '#!/bin/sh\ncase "$1" in -dumpmachine) echo aarch64-unknown-linux-musl ;; *) exec ${CC:-cc} "$@" ;; esac\n' > $tmp/armcc
chmod +x $tmp/armcc
printf 'import core.sys\n\nfn main() uses io {\n    comptime if sys.ARCH == "aarch64" {\n        print("built for arm64")\n    } else {\n        print("built for another machine")\n    }\n}\n' > $tmp/arch.ei
if EIDER_LLVM_CC=$tmp/armcc $new emit-llvm $tmp/arch.ei 2>$tmp/e | grep -q 'built for arm64' && ! $new emit-llvm $tmp/arch.ei --target aarch64-linux-musl | grep -q 'another machine'; then
  echo "ok   sys.ARCH: follows EIDER_LLVM_CC's machine and --target"
else
  echo "FAIL sys.ARCH: EIDER_LLVM_CC=<an aarch64 compiler> or --target aarch64-linux-musl did not decide sys.ARCH (#264)"; cat $tmp/e; fail=1
fi
# a clang for Visual Studio can't link a program: said in one message, not in hundreds of linker errors; and without CC a
# program builds on every system, on Windows also with another compiler's `cc` first on the PATH (#343)
printf '#!/bin/sh\necho "clang version 22.1.0"\necho "Target: x86_64-pc-windows-msvc"\n' > $tmp/vscc
chmod +x $tmp/vscc
EIDER_LLVM_CC=$tmp/vscc $new build $tmp/arch.ei -o $tmp/arch.out 2>$tmp/e; c=$?
if [ $c = 3 ] && [ "$(wc -l < $tmp/e)" -eq 1 ] && grep -q 'is one for Visual Studio. `eider toolchain clang` gets it' $tmp/e && env -u CC $new run $tmp/arch.ei 2>$tmp/e | grep -q '^built for'; then
  echo "ok   the C compiler: a clang for Visual Studio is named with what to install, and a build without CC works"
else
  echo "FAIL the C compiler: a clang for Visual Studio (exit $c), or a build without CC (#343)"; cat $tmp/e; fail=1
fi

fi
if part cache; then
unset EIDER_CACHE_MAX   # (the limit of the cache the other parts share)
# cache: EIDER_CACHE=<dir> (driver.ei "Cache", build.ei; docs/compiler.md "C8.27: incremental
# builds"): unit objects (obj/), linked programs (bin/), hits and misses, what the keys cover,
# -j, concurrent builds into one cache, LRU eviction (trim, the automatic trim, clean, size)
cdir=$(pwd)/target/cachetest
rm -rf $cdir $cdir.*
cache_ok=1
cfail() { echo "FAIL cache: $1"; cache_ok=0; fail=1; }
# n <kind> [cache]: the files under <cache>/<kind>
n() { find "${2:-$cdir}/$1" -type f 2>/dev/null | wc -l | tr -d ' '; }
# units <name> <eiderc args...>: how many objects that build makes in an empty cache of its own
units() { u=$cdir.u.$1; shift; rm -rf $u; EIDER_CACHE=$u $new "$@" >/dev/null 2>&1; n obj $u; rm -rf $u; }
A2=$(units adt build tests/run/adt.ei -o $tmp/adt_u)
C2=$(units clo build tests/run/closures.ei -o $tmp/clo_u)
H2=$(units heap build tests/run/heap.ei -o $tmp/heap_u)
[ "$A2" -ge 3 ] || cfail "a build should make at least 3 objects (units and the core), not $A2"
EIDER_CACHE=$cdir $new build tests/run/adt.ei -o $tmp/adt1 || cfail "build"
[ "$(n obj)" = $A2 ] && [ "$(n bin)" = 1 ] || cfail "a first build should cache $A2 objects and 1 program, not $(n obj) and $(n bin)"
EIDER_CACHE=$cdir $new build tests/run/adt.ei -o $tmp/adt2 || cfail "second build"
[ "$(n obj)" = $A2 ] && [ "$(n bin)" = 1 ] || cfail "a second build of the same program compiled or linked again"
$tmp/adt2 >$tmp/o 2>&1
ran adt | cmp -s - $tmp/o || cfail "the binary copied out of the cache is wrong"
# another program: its own units are misses, the ones it shares (the core, std's) are hits
EIDER_CACHE=$cdir $new build tests/run/closures.ei -o $tmp/clo || cfail "build of a second program"
d=$(($(n obj) - A2))
[ $d -gt 0 ] && [ $d -lt $C2 ] && [ "$(n bin)" = 2 ] || cfail "a second program should add fewer than its $C2 objects (some are shared) and 1 program, not $d and $(($(n bin) - 1))"
n1=$(n obj)
EIDER_CACHE=$cdir $new run tests/run/adt.ei >$tmp/o 2>&1
ran adt | cmp -s - $tmp/o || cfail "run"
# -O0 for run: the -O level is in every unit's key, so all of adt's units again, and one program
[ "$(n obj)" = $((n1 + A2)) ] && [ "$(n bin)" = 3 ] || cfail "run should add $A2 objects and 1 program, not $(($(n obj) - n1)) and $(($(n bin) - 2))"
n1=$(n obj)
EIDER_CACHE=$cdir EIDER_CFLAGS=-DEI_RT_COUNT_ALLOCS $new run tests/run/adt.ei >$tmp/o 2>&1
grep -q '^eider: outstanding allocations: 0' $tmp/o || cfail "EIDER_CFLAGS is not part of the key (the counting runtime didn't run)"
# (a -D reaches the C units only, the core's two; clang gets EIDER_CFLAGS's -O, -g and
# sanitizer flags for the IR)
[ "$(n obj)" = $((n1 + 2)) ] || cfail "a new -D in EIDER_CFLAGS should compile the 2 C units again, not $(($(n obj) - n1))"
# a C library the program links (`-l` along an `-L` directory) is in the linked program's key by what
# it holds (#265): after the library is rebuilt with other code, the program is linked again
ldir=$tmp/linklib
mkdir -p $ldir
mklib() { echo "int answer(void) { return $1; }" >$ldir/a.c; ${CC:-cc} -c -o $ldir/a.o $ldir/a.c 2>/dev/null && rm -f $ldir/libanswer.a && ar rcs $ldir/libanswer.a $ldir/a.o; }
if mklib 1; then
  r1=$(EIDER_CACHE=$cdir.lib EIDER_CFLAGS="-L$ldir" $new run compiler/tests/driver/link_lib.ei -l answer 2>&1)
  mklib 2
  r2=$(EIDER_CACHE=$cdir.lib EIDER_CFLAGS="-L$ldir" $new run compiler/tests/driver/link_lib.ei -l answer 2>&1)
  [ "$r1" = 1 ] && [ "$r2" = 2 ] || cfail "a program linked with a rebuilt C library should run the new code (1 then 2), not '$r1' then '$r2'"
  nl=$(n bin $cdir.lib)
  r3=$(EIDER_CACHE=$cdir.lib EIDER_CFLAGS="-L$ldir" $new run compiler/tests/driver/link_lib.ei -l answer 2>&1)
  [ "$r3" = 2 ] && [ "$(n bin $cdir.lib)" = "$nl" ] || cfail "an unchanged C library should not link the program again"
else
  cfail "cannot build a C library with ${CC:-cc} and ar"
fi
rm -rf $cdir.lib
# -j 1 and -j 8 make the same program (the same cache entries)
EIDER_CACHE=$cdir.j1 $new build tests/run/adt.ei -o $tmp/adt_j1 -j 1 || cfail "build -j 1"
EIDER_CACHE=$cdir.j8 $new build tests/run/adt.ei -o $tmp/adt_j8 -j 8 || cfail "build -j 8"
cmp -s $tmp/adt_j1 $tmp/adt_j8 || cfail "-j 1 and -j 8 built different programs"
[ "$(cd $cdir.j1 && find obj bin -type f | sort)" = "$(cd $cdir.j8 && find obj bin -type f | sort)" ] || cfail "-j 1 and -j 8 made different cache entries"
EIDER_CACHE=off EIDER_JOBS=1 $new build tests/run/adt.ei -o $tmp/adt_off || cfail "build with the cache off"
$tmp/adt_off >$tmp/o 2>&1
ran adt | cmp -s - $tmp/o || cfail "the program built with the cache off is wrong"
rm -rf $cdir.j1 $cdir.j8
# twelve concurrent runs of a new program on that cache: the same entries as one run makes
cp -R $cdir $cdir.seq
EIDER_CACHE=$cdir.seq $new run tests/run/heap.ei >/dev/null 2>&1
for i in 1 2 3 4 5 6 7 8 9 10 11 12; do
  (EIDER_CACHE=$cdir $new run tests/run/heap.ei >$tmp/conc$i 2>&1; echo "exit $?" >>$tmp/conc$i) &
done
wait
{ ran heap; echo "exit 0"; } >$tmp/conc_want
for i in 1 2 3 4 5 6 7 8 9 10 11 12; do
  cmp -s $tmp/conc_want $tmp/conc$i || cfail "concurrent run $i: $(head -3 $tmp/conc$i)"
done
[ "$(cd $cdir && find obj bin -type f | sort)" = "$(cd $cdir.seq && find obj bin -type f | sort)" ] || cfail "12 concurrent runs made other entries than one run"
rm -rf $cdir.seq
# parallel builds of different programs (sharing units) into one empty cache: the same entries
# as building them one after the other
for t in adt closures heap order; do EIDER_CACHE=$cdir.one $new run tests/run/$t.ei >/dev/null 2>&1; done
pdir=$cdir.par
for t in adt closures heap order adt closures heap order; do
  (EIDER_CACHE=$pdir $new run tests/run/$t.ei >/dev/null 2>&1 || echo "$t exit $?" >>$tmp/par_fail) &
done
wait
[ ! -f $tmp/par_fail ] || cfail "a parallel build failed: $(cat $tmp/par_fail)"
rm -f $tmp/par_fail
for t in adt closures heap order; do
  EIDER_CACHE=$pdir $new run tests/run/$t.ei >$tmp/o 2>&1
  ran $t | cmp -s - $tmp/o || cfail "after parallel builds, $t gives the wrong output"
done
[ "$(cd $pdir && find obj bin -type f | sort)" = "$(cd $cdir.one && find obj bin -type f | sort)" ] || cfail "4 programs built in parallel made other entries than built one after the other"
[ -z "$(ls $pdir/tmp)" ] || cfail "parallel builds left work directories in $pdir/tmp"
rm -rf $pdir $cdir.one
[ -z "$(ls $cdir/tmp)" ] || cfail "work directories left in $cdir/tmp"
nb=$(n bin)
EIDER_CACHE=off $new run tests/run/adt.ei >/dev/null 2>&1
[ "$(n bin)" = $nb ] || cfail "EIDER_CACHE=off still used the cache"
# comptime evaluators go through the cache too (twice: built, then cache hits)
for i in 1 2; do
  EIDER_CACHE=$cdir $new run tests/run/comptime.ei >$tmp/o 2>&1
  ran comptime | cmp -s - $tmp/o || cfail "comptime with the cache (pass $i)"
done
# a changed program takes the place of the one before it (#395): ten edits leave one program, and the code they share
# with another program stays. What a program whose source is gone needed goes, and nothing else
edir=$tmp/edits; ecache=$cdir.edits
mkdir -p $edir
minute=$(date -d '1 minute ago' +%Y%m%d%H%M 2>/dev/null || date -v-1M +%Y%m%d%H%M)
ago=$(date -d '2 hours ago' +%Y%m%d%H%M 2>/dev/null || date -v-2H +%Y%m%d%H%M)   # (GNU date, or BSD's)
edit() { printf 'import util\nfn add(n: i64) -> i64 { n + %s }\nfn main() uses io { print(add(1) + util.twice(3)) }\n' $1 >$edir/main.ei; }
printf 'fn twice(n: i64) -> i64 { n * 2 }\n' >$edir/util.ei
printf 'import util\nfn main() uses io { print(util.twice(21)) }\n' >$edir/other.ei
EIDER_CACHE=$ecache $new run $edir/other.ei >$tmp/o 2>&1
for i in 1 2 3 4 5 6 7 8 9 10; do
  edit $i
  [ ! -d $ecache/bin ] || find $ecache/bin -type f -exec touch -t "$minute" {} +
  [ "$(EIDER_CACHE=$ecache $new run $edir/main.ei 2>&1)" = $((i + 7)) ] || cfail "edit $i ran the wrong program"
  [ $i != 1 ] || o1=$(n obj $ecache)
done
[ "$(n bin $ecache)" = 2 ] && [ "$(n man $ecache)" = 2 ] || cfail "ten edits of one of two programs should leave 2 programs, not $(n bin $ecache) (and $(n man $ecache) manifests)"
[ "$(n obj $ecache)" -le $((o1 + 9)) ] || cfail "each edit of one function should add one object at most: $o1 after the first, $(n obj $ecache) after ten"
# edited while others build and run it: each run gives the answer of one of the versions
for i in 1 2 3 4 5 6; do
  (for j in 1 2 3 4 5; do EIDER_CACHE=$ecache $new run $edir/main.ei >$tmp/ed$i.$j 2>&1 || echo "exit $?" >>$tmp/ed$i.$j; done) &
done
for i in 20 21 22 23 24 25 26 27; do printf 'import util\nfn add(n: i64) -> i64 { n + %s }\nfn main() uses io { print(add(1) + util.twice(3)) }\n' $i >$edir/next && mv $edir/next $edir/main.ei; EIDER_CACHE=$ecache $new build $edir/main.ei -o $tmp/edited >/dev/null 2>$tmp/o || cfail "a build during others: $(head -3 $tmp/o)"; done
wait
bad=$(cat $tmp/ed?.? | grep -vxE '17|2[7-9]|3[0-4]' | head -3)
[ -z "$bad" ] && [ "$(cat $tmp/ed?.? | wc -l | tr -d ' ')" = 30 ] || cfail "runs during edits: $bad"
rm -f $edir/main.ei
find $ecache -type f -exec touch -t "$ago" {} +
EIDER_CACHE=$ecache $new cache trim >/dev/null || cfail "trim after a source is gone"
[ "$(n bin $ecache)" = 1 ] && [ "$(n man $ecache)" = 1 ] || cfail "a program whose source is gone left $(n bin $ecache) programs and $(n man $ecache) manifests, not the other one's"
n1=$(n obj $ecache)
[ "$(EIDER_CACHE=$ecache $new run $edir/other.ei 2>&1)" = 42 ] && [ "$(n obj $ecache)" = $n1 ] && [ "$(n bin $ecache)" = 1 ] || cfail "the other program was built again"
rm -rf $ecache $edir
# eviction. `cache size` counts every kind
EIDER_CACHE=$cdir EIDER_CACHE_MAX=5G $new cache size >$tmp/o 2>&1 || cfail "cache size"
grep -q "^obj  *$(n obj) files" $tmp/o && grep -q "^bin  *$(n bin) files" $tmp/o && grep -q '^total .*(limit 5.0 GiB' $tmp/o || cfail "cache size: $(cat $tmp/o)"
# LRU: everything made two hours ago; then a build of closures.ei at -O2 uses (touches) its
# objects and its program; a trim to a tiny limit removes every other entry, never those
# (used within the grace period)
# (the manifests too: a hit marks its objects used when its manifest was last marked more than
# five minutes ago, manifest.ei)
find $cdir/obj $cdir/bin $cdir/man -type f -exec touch -t "$ago" {} +
EIDER_CACHE=$cdir $new build tests/run/closures.ei -o $tmp/clo2 || cfail "build before the trim"
EIDER_CACHE=$cdir EIDER_CACHE_MAX=1 $new cache trim >$tmp/o 2>&1 || cfail "cache trim: $(cat $tmp/o)"
[ "$(n obj)" = $C2 ] && [ "$(n bin)" = 1 ] || cfail "trim should keep the $C2 objects and 1 program used recently, not $(n obj) and $(n bin)"
EIDER_CACHE=$cdir $new build tests/run/closures.ei -o $tmp/clo3 && cmp -s $tmp/clo2 $tmp/clo3 || cfail "the build after the trim (a hit) differs"
[ "$(n obj)" = $C2 ] && [ "$(n bin)" = 1 ] || cfail "the entries kept by trim were not hits"
# the limit is applied after a build that added entries, at most every 15 minutes (the stamp)
EIDER_CACHE=$cdir $new build tests/run/adt.ei -o $tmp/adt3 || cfail "build to fill"
find $cdir/obj $cdir/bin $cdir/man -type f -exec touch -t "$ago" {} +
rm -f $cdir/trimmed
EIDER_CACHE=$cdir EIDER_CACHE_MAX=1 $new build tests/run/heap.ei -o $tmp/m1 || cfail "build with the automatic trim"
[ "$(n obj)" = $H2 ] && [ "$(n bin)" = 1 ] || cfail "the automatic trim should leave the $H2 objects and 1 program of the last build, not $(n obj) and $(n bin)"
find $cdir/obj $cdir/bin $cdir/man -type f -exec touch -t "$ago" {} +
EIDER_CACHE=$cdir EIDER_CACHE_MAX=1 $new build tests/run/adt.ei -o $tmp/adt4 || cfail "build after a recent trim"
[ "$(n bin)" = 2 ] || cfail "a build within 15 minutes of the last trim trimmed again"
EIDER_CACHE=$cdir EIDER_CACHE_MAX=12Q $new cache trim >/dev/null 2>&1 && cfail "a bad EIDER_CACHE_MAX was accepted"
EIDER_CACHE=$cdir $new cache clean >$tmp/o 2>&1 || cfail "cache clean"
[ "$(n obj)" = 0 ] && [ "$(n bin)" = 0 ] && [ "$(n man)" = 0 ] || cfail "clean left entries"
EIDER_CACHE=$cdir $new cache size | grep -q '^total  *0 files' || cfail "size after clean"
EIDER_CACHE=off $new cache size >/dev/null 2>&1 && cfail "cache size with the cache off should fail"
rm -rf $cdir $cdir.*
[ $cache_ok = 1 ] && echo "ok   cache: objects and programs, hits and misses, keys (flags, -O level), -j, 12 concurrent runs, parallel builds into one cache, comptime evaluators, EIDER_CACHE=off, LRU trim, automatic trim, clean, size"

fi
if part manifest; then
# manifest: the program manifest (tests/manifest/run.sh; docs/compiler.md "C8.118")
for g in $(printf '%s\n' variables inputs options cache kept | sharded); do sh tests/manifest/run.sh "$anew" $g 2>&1 || fail=1; done

fi
if part doc; then
# doc: `eiderc doc` (doc.ei) of the fixture package compiler/tests/doc/shapes as JSON, as text,
# with --private, and of one file, against the goldens (BLESS=1 rewrites them; review them by
# hand); core (with the prelude), std and every package under packages/ give JSON with no
# warning; an unreadable target exits 2
d_ok=1
for v in "json:--json" "txt:" "private.json:--json --private"; do
  ext=${v%%:*}
  $new doc ${v#*:} compiler/tests/doc/shapes 2>&1 | norm >$tmp/doc
  [ -n "$BLESS" ] && cp $tmp/doc compiler/tests/doc/shapes.$ext
  cmp -s $tmp/doc compiler/tests/doc/shapes.$ext || { echo "FAIL doc: eiderc doc ${v#*:} compiler/tests/doc/shapes"; diff compiler/tests/doc/shapes.$ext $tmp/doc | head -10; d_ok=0; }
done
$new doc --json compiler/tests/doc/shapes/util/geo.ei 2>&1 | norm >$tmp/doc
[ -n "$BLESS" ] && cp $tmp/doc compiler/tests/doc/geo.json
cmp -s $tmp/doc compiler/tests/doc/geo.json || { echo "FAIL doc: eiderc doc --json compiler/tests/doc/shapes/util/geo.ei"; diff compiler/tests/doc/geo.json $tmp/doc | head -10; d_ok=0; }
for p in core std packages/*/; do
  case $p in packages/*) [ -f "${p}eider.toml" ] || continue ;; esac  # leftovers of removed packages
  needs_vendor "${p%/}" && { echo "skip doc: eiderc doc --json $p $novendor"; continue; }
  $new doc --json "$p" >$tmp/doc 2>$tmp/doc_err || { echo "FAIL doc: eiderc doc --json $p exits $?"; d_ok=0; }
  [ -s $tmp/doc_err ] && { echo "FAIL doc: eiderc doc --json $p warns"; head -5 $tmp/doc_err; d_ok=0; }
done
$new doc --json core | grep -q '^{"package":"core","path":"prelude"' || { echo "FAIL doc: core has no prelude module"; d_ok=0; }
$new doc compiler/tests/doc/no-such-dir >/dev/null 2>&1
[ $? = 2 ] || { echo "FAIL doc: a missing target does not exit 2"; d_ok=0; }
if [ $d_ok = 1 ]; then echo "ok   doc: eiderc doc of compiler/tests/doc (JSON, text, --private, one file) equals the goldens; core, std and packages/* document without warnings"; else fail=1; fi

fi
if part usage; then
# usage: --help lists every command; unknown options and commands are errors
$new --help >$tmp/o 2>&1
code=$?
uok=1
[ $code = 0 ] || uok=0
for c in check emit-llvm emit-header build "build --lib" "build --wasm" run test "test --compile-fail" lex parse ir caps ide doc help version; do
  grep -q "^  eiderc $c " $tmp/o || { echo "FAIL usage: --help does not list \`$c\`"; uok=0; }
done
$new check --no-such-flag tests/run/adt.ei >/dev/null 2>&1
[ $? = 2 ] || { echo "FAIL usage: an unknown option is not an error"; uok=0; }
$new frobnicate tests/run/adt.ei >/dev/null 2>&1
[ $? = 2 ] || { echo "FAIL usage: an unknown command is not an error"; uok=0; }
$new check tests/run/adt.ei extra.ei >/dev/null 2>&1
[ $? = 2 ] || { echo "FAIL usage: a stray argument is not an error"; uok=0; }
# -j N (build.ei's job runner) and `cache size|clean|trim`
for bad in "-j" "-j 0" "-j x"; do
  $new build tests/run/adt.ei $bad >/dev/null 2>&1
  [ $? = 2 ] || { echo "FAIL usage: \`build $bad\` is not a usage error"; uok=0; }
done
for bad in "" "frob"; do
  $new cache $bad >/dev/null 2>&1
  [ $? = 2 ] || { echo "FAIL usage: \`cache $bad\` is not a usage error"; uok=0; }
done
# the version (docs/site/tooling/releases.md): VERSION, through core/version.ei
want="eiderc $(tr -d ' \n' < VERSION)"
for v in --version version; do
  got=$($new $v 2>&1)
  [ $? = 0 ] && [ "$got" = "$want" ] || { echo "FAIL usage: \`eiderc $v\` prints \`$got\`, not \`$want\`"; uok=0; }
done
head -1 $tmp/o | grep -q "^$want " || { echo "FAIL usage: --help does not start with \`$want\`"; uok=0; }
# the whole --help text is the recorded results' (tests/expected/compiler/main.help, the version written
# <VERSION>): every option and environment variable (WASM_CC too) is listed
sed "1s/^$want /eiderc <VERSION> /" $tmp/o >$tmp/help
bless compiler/main.ei help $tmp/help
want_of compiler/main.ei help | cmp -s - $tmp/help || { echo "FAIL usage: --help differs from the recorded results"; want_of compiler/main.ei help | diff - $tmp/help | head -10; uok=0; }
# `run <file> [--] args...`: the program gets every argument after the file; after `--` also
# the ones that look like options (driver.run); with another command they are an error
printf '1: [a]\n2: [-b]\n3: [c d]\n4: [--release]\n5: [--]\nargs: 5\n' >$tmp/args_want
EIDER_CACHE=off $new run compiler/tests/driver/args.ei a -- -b "c d" --release -- >$tmp/args_got 2>&1
cmp -s $tmp/args_want $tmp/args_got || { echo "FAIL usage: run args.ei a -- ... gives:"; head -5 $tmp/args_got; uok=0; }
printf '1: [x]\n2: [y]\nargs: 2\n' >$tmp/args_want
EIDER_CACHE=off $new run compiler/tests/driver/args.ei --release x y >$tmp/args_got 2>&1
cmp -s $tmp/args_want $tmp/args_got || { echo "FAIL usage: run --release args.ei x y gives:"; head -5 $tmp/args_got; uok=0; }
# a script (its first line starts with `#!`, #332) gets every argument, as the system starts it
{ echo '#!/usr/bin/env -S eider run'; cat compiler/tests/driver/args.ei; } >$tmp/script.ei
printf '1: [--release]\n2: [x]\nscript: 2\n1: [--json]\nscript: 1\n' >$tmp/args_want
{ EIDER_CACHE=off $new run $tmp/script.ei --release x; EIDER_CACHE=off $new run $tmp/script.ei -- --json; } >$tmp/args_got 2>&1
cmp -s $tmp/args_want $tmp/args_got || { echo "FAIL usage: run of a script gives:"; head -5 $tmp/args_got; uok=0; }
$new check compiler/tests/driver/args.ei -- x >/dev/null 2>&1
[ $? = 2 ] || { echo "FAIL usage: program arguments to check are not an error"; uok=0; }
# the toolchain root (toolchain.ei, shared by the driver and resolve): an eiderc two levels
# below the root (<root>/bin/x/eiderc) finds the prelude, std and the core without EIDER_ROOT
tc=$(pwd)/target/tctest
rm -rf $tc
mkdir -p $tc/bin/x
cp $new $tc/bin/x/eiderc
ln -s "$(pwd)/core" $tc/core
ln -s "$(pwd)/std" $tc/std
targs=$(pwd)/compiler/tests/driver/args.ei
(unset EIDER_ROOT; cd $tc && EIDER_CACHE=off ./bin/x/eiderc run "$targs" deep) >$tmp/tc_got 2>&1
printf '1: [deep]\nargs: 1\n' | cmp -s - $tmp/tc_got || { echo "FAIL usage: an eiderc at <root>/bin/x/eiderc gives:"; head -5 $tmp/tc_got; uok=0; }
rm -rf $tc
# a module with no `main` (#140): `check` and `test` take it; `build` and `run` still want a main;
# `test` with no file runs every module's tests of the package in the current directory
pk=$(pwd)/target/pkgtest
newabs=$(cd "$(dirname "$new")" && pwd)/$(basename "$new")
rm -rf $pk
mkdir -p $pk/tests $pk/target $pk/examples
printf '[package]\nname = "pk"\nversion = "0.1.0"\neider = "0.14"\n' >$pk/eider.toml
printf 'fn double(n: i32) -> i32 { n * 2 }\n\ntest "double" {\n    assert double(4) == 8\n}\n' >$pk/lib.ei
printf 'import pk.lib\n\ntest "uses the lib" {\n    assert lib.double(3) == 6\n}\n' >$pk/tests/more_test.ei
printf 'test "skipped: examples/ is not run" {\n    assert 1 == 2\n}\n' >$pk/examples/e.ei
printf 'test "skipped: target/ is not run" {\n    assert 1 == 2\n}\n' >$pk/target/t.ei
(cd $pk && EIDER_CACHE=off $newabs check lib.ei) >$tmp/pk_got 2>&1
[ "$(cat $tmp/pk_got)" = ok ] || { echo "FAIL usage: check of a module with no main gives:"; head -3 $tmp/pk_got; uok=0; }
(cd $pk && EIDER_CACHE=off $newabs test lib.ei) >$tmp/pk_got 2>&1
[ $? = 0 ] && grep -q "^1 tests, 0 failed" $tmp/pk_got || { echo "FAIL usage: test of a module with no main gives:"; head -5 $tmp/pk_got; uok=0; }
(cd $pk && EIDER_CACHE=off $newabs test) >$tmp/pk_got 2>&1
[ $? = 0 ] && grep -q "^2 files, 3 tests, 0 failed" $tmp/pk_got && ! grep -q skipped $tmp/pk_got || { echo "FAIL usage: test in a package gives:"; head -12 $tmp/pk_got; uok=0; }
# `run` and `build` with no file take the package's `main` (#313), and say what is missing without one
(cd $pk && EIDER_CACHE=off $newabs run) >$tmp/pk_got 2>&1
[ $? = 2 ] && grep -q "eider.toml names no program for .run.: add .main = " $tmp/pk_got || { echo "FAIL usage: run in a package with no main gives:"; head -3 $tmp/pk_got; uok=0; }
printf 'main = "app.ei"\n' >>$pk/eider.toml
sed 's/^fn main/import pk.lib\n\nfn main/' $targs >$pk/app.ei
# (the program has the package's name, built now or from the cache, #348)
(cd $pk && EIDER_CACHE=target/c $newabs run -- -b c && EIDER_CACHE=target/c $newabs run && EIDER_CACHE=off $newabs build && ./app x) >$tmp/pk_got 2>&1
printf '1: [-b]\n2: [c]\npk: 2\npk: 0\n1: [x]\napp: 1\n' | cmp -s - $tmp/pk_got || { echo "FAIL usage: run and build in a package give:"; head -5 $tmp/pk_got; uok=0; }
# a setting that nothing reads is named, with its line, and is no error (#347)
cp $pk/eider.toml $tmp/pk.toml
printf 'verison = "1"\nmain = "app.ei"\n[dependancies]\nx = "1"\ny = 2\n[deps.geom]\nuse = ["io"]\n[lints]\nunused_item = "warn"\n' >>$pk/eider.toml
(cd $pk && EIDER_CACHE=off $newabs check lib.ei) >$tmp/pk_got 2>&1
[ $? = 0 ] && [ "$(grep -A1 'nothing reads' $tmp/pk_got | grep -c 'eider.toml:[0-9]*:1$')" = 3 ] && grep -q 'did you mean .version.?' $tmp/pk_got && grep -q '^ok$' $tmp/pk_got || { echo "FAIL usage: check with unknown settings gives:"; cat $tmp/pk_got; uok=0; }
cp $tmp/pk.toml $pk/eider.toml
# `check` and `lint` with no file take the module named like the package, or without one the program
(cd $pk && EIDER_CACHE=off $newabs check && EIDER_CACHE=off $newabs lint && cp lib.ei pk.ei && echo 'fn bad() -> i32 { "" }' >>pk.ei && EIDER_CACHE=off $newabs check) >$tmp/pk_got 2>&1
[ $? = 1 ] && grep -q '^ok$' $tmp/pk_got && grep -q -- '--> pk.ei' $tmp/pk_got || { echo "FAIL usage: check and lint with no file give:"; head -5 $tmp/pk_got; uok=0; }
rm -f $pk/app $pk/app.ei $pk/pk.ei
(cd $pk/tests && EIDER_CACHE=off $newabs run) >$tmp/pk_got 2>&1
[ $? = 2 ] && grep -q ".run. with no file runs the package in this directory: there is no eider.toml here" $tmp/pk_got || { echo "FAIL usage: run with no file and no package gives:"; head -3 $tmp/pk_got; uok=0; }
(cd $pk && EIDER_CACHE=off $newabs run lib.ei) >$tmp/pk_got 2>&1
[ $? != 0 ] && grep -q "no .main. function" $tmp/pk_got || { echo "FAIL usage: run of a module with no main gives:"; head -3 $tmp/pk_got; uok=0; }
# `test --jobs N` (#255): the files run at once and are reported in the order of the files, as without it;
# each has a TMPDIR of its own; a failing file still fails the run
(cd $pk && EIDER_CACHE=off $newabs test) >$tmp/pk_seq 2>&1
printf 'import std.env\nimport std.fs\n\ntest "own TMPDIR" {\n    let t = env.get("TMPDIR".bytes()).unwrap()\n    assert fs.is_dir(t)\n    assert !fs.exists(fs.join(t.copy(), "mark".bytes()))\n    let z = fs.write(fs.join(t, "mark".bytes()), "x".bytes())\n}\n' >$pk/tests/tmp_a_test.ei
cp $pk/tests/tmp_a_test.ei $pk/tests/tmp_b_test.ei
(cd $pk && EIDER_CACHE=off $newabs test --jobs 3) >$tmp/pk_got 2>&1
[ $? = 0 ] && grep -q "^4 files, 5 tests, 0 failed" $tmp/pk_got && [ "$(grep '^== ' $tmp/pk_got | tr '\n' ' ')" = "== lib.ei == tests/more_test.ei == tests/tmp_a_test.ei == tests/tmp_b_test.ei " ] || { echo "FAIL usage: test --jobs 3 in a package gives:"; head -20 $tmp/pk_got; uok=0; }
rm -f $pk/tests/tmp_a_test.ei $pk/tests/tmp_b_test.ei
(cd $pk && EIDER_CACHE=off $newabs test --jobs 2) >$tmp/pk_got 2>&1
cmp -s $tmp/pk_seq $tmp/pk_got || { echo "FAIL usage: test --jobs 2 prints something else than test:"; diff $tmp/pk_seq $tmp/pk_got | head -10; uok=0; }
printf 'test "fails" {\n    assert 1 == 2\n}\n' >$pk/tests/bad_test.ei
(cd $pk && EIDER_CACHE=off $newabs test --jobs 2) >$tmp/pk_got 2>&1
[ $? = 1 ] && grep -q "^3 files, 4 tests, 1 failed" $tmp/pk_got || { echo "FAIL usage: test --jobs 2 with a failing file gives:"; head -20 $tmp/pk_got; uok=0; }
# a run leaves out the tests that passed before and that no change reaches (C8.139): in a module, and a program of tests/ with
# its expected output beside it; what reads a file always runs, other expected output is another test, a failure is never kept
rm -f $pk/tests/bad_test.ei
# half.ei: a lock without a thread is no reason to run again
printf 'fn half(n: i32) -> i32 { n / 2 }\n\ntest "half" {\n    let m = Mutex.new(half(4))\n    assert m.get() == 2\n}\n' >$pk/half.ei
printf 'import pk.half\nimport pk.lib\n\nfn shown() -> i32 { lib.double(half.half(8)) }\n\nfn main() uses io { print(shown()) }\n' >$pk/tests/whole_test.ei
echo 8 >$pk/tests/whole_test.out
printf 'import std.fs\n\nfn main() uses io, fs { print(fs.exists("eider.toml".bytes())) }\n' >$pk/tests/reads_test.ei
echo true >$pk/tests/reads_test.out
pk_test() { # <what> <exit code> <the last line> [option]
  (cd $pk && EIDER_CACHE=$pk/target/cache $newabs test $4) >$tmp/pk_got 2>&1
  [ $? = $2 ] && grep -qx "$3" $tmp/pk_got || { echo "FAIL usage: test $4 ($1) gives:"; head -40 $tmp/pk_got; uok=0; }
}
pk_test "the first run" 0 "5 files, 6 tests, 0 failed"
pk_test "nothing changed" 0 "5 files, 6 tests, 0 failed, 5 unchanged"
# what another compiler built and passed says nothing about this one
if [ "$(uname)" = Linux ]; then
  was=$newabs; cp "$was" $tmp/other && echo >>$tmp/other; newabs="$(cd $tmp && pwd)/other"
  pk_test "another compiler" 0 "5 files, 6 tests, 0 failed"
  newabs=$was
fi
pk_test "every test" 0 "5 files, 6 tests, 0 failed" --all
# a line more above a test changes nothing, but for one that catches a trap, whose text has the line
printf 'import pk.lib\n\ntest "caught" {\n    let xs: List[i32] = List.new()\n    assert Task.catch(|| -> i32 { xs[lib.double(1) as usize] }).is_err()\n}\n' >$pk/tests/caught_test.ei
pk_test "a test that catches a trap" 0 "6 files, 8 tests, 0 failed, 5 unchanged"
for f in $pk/lib.ei $pk/half.ei $pk/tests/*.ei; do { echo "// a line"; cat $f; } >$tmp/pk_line; cp $tmp/pk_line $f; done
pk_test "a line added to every file" 0 "6 files, 8 tests, 0 failed, 6 unchanged"
# --uses: the tests that can reach a function, of the modules too; none is run
(cd $pk && $newabs test --uses lib.double) >$tmp/pk_got 2>&1
printf 'lib.ei: double\ntests/caught_test.ei: double\ntests/caught_test.ei: caught\ntests/more_test.ei: double\ntests/more_test.ei: uses the lib\ntests/whole_test.ei: whole_test\n' | cmp -s - $tmp/pk_got || { echo "FAIL usage: test --uses gives:"; cat $tmp/pk_got; uok=0; }
(cd $pk && $newabs test --uses nothing) >$tmp/pk_got 2>&1
[ $? = 1 ] && grep -q "there is no function .nothing. in the code" $tmp/pk_got || { echo "FAIL usage: test --uses with an unknown name gives:"; cat $tmp/pk_got; uok=0; }
rm -f $pk/tests/caught_test.ei
# the hash tree (C8.140): code that no test uses is checked and runs none; a new function runs the tests that use its module
cp $pk/half.ei $tmp/pk_half
printf '\nfn spare() -> i32 { 1 }\n' >>$pk/half.ei
pk_test "a new function" 0 "5 files, 6 tests, 0 failed, 3 unchanged"
sed -i.old 's/{ 1 }/{ 2 }/' $pk/half.ei
pk_test "code that no test uses" 0 "5 files, 6 tests, 0 failed, 5 unchanged"
sed -i.old 's/{ 2 }$/{ true }/' $pk/half.ei
(cd $pk && EIDER_CACHE=$pk/target/cache $newabs test half.ei) >$tmp/pk_got 2>&1
[ $? = 1 ] && grep -q 'E0401' $tmp/pk_got || { echo "FAIL usage: test after an error in code that no test uses gives:"; head -5 $tmp/pk_got; uok=0; }
cp $tmp/pk_half $pk/half.ei
sed -i.old 's/n \* 2/2 * n/' $pk/lib.ei
pk_test "lib.ei changed" 0 "5 files, 6 tests, 0 failed, 1 unchanged"
echo 9 >$pk/tests/whole_test.out
pk_test "other output expected" 1 "5 files, 6 tests, 1 failed, 4 unchanged"
grep -q "line 1 is not what tests/whole_test.out has" $tmp/pk_got || { echo "FAIL usage: a program's wrong output is reported as:"; cat $tmp/pk_got; uok=0; }
pk_test "still wrong" 1 "5 files, 6 tests, 1 failed, 4 unchanged"
# a constant is computed without what its module can't see (an attribute, here); but it sees an impl in another module than its type, and adding one runs the tests that use the type
printf 'type P = { x: i32 }\n\ntrait Size { fn size(self) -> i32 }\n\nfn of[T: Size](v: T) -> i32 { v.size() }\n\nconst FOUR: i32 = comptime of(P(2))\n\ntest "same" { assert P(1) == P(1) }\n' >$pk/sized.ei
printf 'import pk.sized\n\nimpl sized.Size for sized.P { fn size(self) -> i32 { self.x * 2 } }\n' >$pk/impls.ei
printf 'import pk.impls\nimport pk.sized\n\nattr mark { on: bool = false }\n\n@[mark(on)]\nfn four() -> i32 { 4 }\n\ntest "four" { assert sized.FOUR == four() }\n' >$pk/tests/sized_test.ei
pk_test "an impl elsewhere" 0 "2 tests, 0 failed" tests/sized_test.ei
pk_test "an impl elsewhere, again" 0 "2 tests, 0 failed, 2 unchanged" tests/sized_test.ei
printf '\nimpl Eq for sized.P { fn eq(self, o: sized.P) -> bool { false } }\n' >>$pk/impls.ei
pk_test "a new impl elsewhere" 1 "2 tests, 1 failed" tests/sized_test.ei
# what a test says it depends on (C8.143): it is left out while its code and that are the same, and only then
mkdir $pk/data && echo a >$pk/data/a.txt
cat >$pk/tests/inputs_test.ei <<'EI'
import std.fs
import std.proc
import std.testing

test "a folder" {
    testing.input("data")
    assert fs.list("data".bytes()).unwrap().len() > 0
}

test "a program and a setting" {
    testing.program("pk_tool")
    let v = testing.setting("PK_SETTING")
    assert proc.run(List["pk_tool".bytes()]).is_ok() || v.is_some()
}

test "its own files" {
    testing.no_inputs()
    let d = testing.temp_dir("pk").unwrap()
    testing.remove_dir(d)
}

test "says nothing" { assert fs.exists("data".bytes()) }

test "recorded" { testing.recorded("shown.txt", "one\ntwo\n") }
EI
pk_in() { pk_test "$1" $2 "$3" "$4 tests/inputs_test.ei"; }
pk_path=$PATH; PATH="$pk/bin:$PATH"; PK_SETTING=1; export PK_SETTING
pk_in "nothing recorded yet" 1 "5 tests, 1 failed"
grep -q 'cannot read shown.txt: .*eider test --update' $tmp/pk_got || { echo "FAIL usage: a missing recorded file gives:"; cat $tmp/pk_got; uok=0; }
pk_in "record it" 0 "5 tests, 0 failed" --update
[ "$(cat $pk/shown.txt)" = "one
two" ] || { echo "FAIL usage: test --update wrote:"; cat $pk/shown.txt; uok=0; }
pk_in "with inputs" 0 "5 tests, 0 failed"
pk_in "the same inputs" 0 "5 tests, 0 failed, 4 unchanged"
echo b >$pk/data/b.txt
pk_in "a new file in a folder" 0 "5 tests, 0 failed, 3 unchanged"
PK_SETTING=2
pk_in "another setting" 0 "5 tests, 0 failed, 3 unchanged"
mkdir $pk/bin && printf '#!/bin/sh\n' >$pk/bin/pk_tool && chmod +x $pk/bin/pk_tool
pk_in "a program that is there now" 0 "5 tests, 0 failed, 3 unchanged"
pk_in "all the same again" 0 "5 tests, 0 failed, 4 unchanged"
echo three >>$pk/shown.txt
pk_in "another recorded text" 1 "5 tests, 1 failed, 3 unchanged"
grep -q -- '^ *+ three' $tmp/pk_got || { echo "FAIL usage: a text that is not the recorded one gives:"; cat $tmp/pk_got; uok=0; }
rm -rf $pk/tests/inputs_test.ei $pk/data $pk/bin $pk/shown.txt
PATH=$pk_path; unset PK_SETTING
# the same for a program with its expected output beside it
printf 'import std.fs\nimport std.testing\n\nfn main() uses io, fs {\n    testing.input("eider.toml")\n    print(fs.exists("eider.toml".bytes()))\n}\n' >$pk/tests/reads_test.ei
echo no >$pk/tests/reads_test.out
pk_test "a program's output is written" 0 "1 tests, 0 failed" "--update tests/reads_test.ei"
[ "$(cat $pk/tests/reads_test.out)" = true ] || { echo "FAIL usage: test --update wrote to reads_test.out:"; cat $pk/tests/reads_test.out; uok=0; }
pk_test "a program with an input" 0 "1 tests, 0 failed" tests/reads_test.ei
pk_test "a program with the same input" 0 "1 tests, 0 failed, 1 unchanged" tests/reads_test.ei
echo '# more' >>$pk/eider.toml
pk_test "a program with another input" 0 "1 tests, 0 failed" tests/reads_test.ei
# a test with a case for each file of a folder: which cases ran is what they wrote
mkdir -p $pk/calc/more $pk/ran
for i in 1 2 3; do echo $i >$pk/calc/$i.txt; done; echo 4 >$pk/calc/more/4.txt
cat >$pk/tests/cases_test.ei <<'EI'
import std.fs
import std.strings
import std.testing

test "doubled" {
    testing.cases("calc", ".txt", |c: testing.Case| {
        let name = strings.replace(c.path, "/", "_")
        let _ = fs.write("ran/{name}".bytes(), List.new())
        c.recorded(c.beside(".out"), "{c.text()}{c.text()}")
    })
}
EI
pk_cases() { # <what> <exit code> <the last line> <the cases that ran> [option]
  rm -f $pk/ran/*; pk_test "$1" $2 "$3" "$5 tests/cases_test.ei"
  [ "$(cd $pk/ran && echo *)" = "$4" ] || { echo "FAIL usage: test with cases ($1) ran: $(cd $pk/ran && echo *)"; uok=0; }
}
pk_cases "nothing recorded" 1 "1 tests, 1 failed" "calc_1.txt calc_2.txt calc_3.txt calc_more_4.txt"
[ "$(grep -c '^FAIL calc/.*cannot read calc/.*\.out' $tmp/pk_got)" = 4 ] && grep -q '4 of 4 cases failed (one alone: .eider test --case calc/1.txt.)' $tmp/pk_got || { echo "FAIL usage: failed cases give:"; cat $tmp/pk_got; uok=0; }
pk_cases "record them" 0 "1 tests, 0 failed" "calc_1.txt calc_2.txt calc_3.txt calc_more_4.txt" --update
pk_cases "one of them" 0 "1 tests, 0 failed" "calc_more_4.txt" "--case more/4"
pk_cases "all of them" 0 "1 tests, 0 failed" "calc_1.txt calc_2.txt calc_3.txt calc_more_4.txt"
pk_cases "nothing changed" 0 "1 tests, 0 failed, 1 unchanged" "*"
echo 5 >$pk/calc/5.txt; printf '5\n5\n' >$pk/calc/5.out
pk_cases "a new file" 0 "1 tests, 0 failed" "calc_5.txt"
pk_cases "nothing changed after it" 0 "1 tests, 0 failed, 1 unchanged" "*"
echo 6 >$pk/calc/2.out
pk_cases "another expected output" 1 "1 tests, 1 failed" "calc_2.txt"
grep -q '1 of 5 cases failed, 4 unchanged' $tmp/pk_got || { echo "FAIL usage: one failed case gives:"; cat $tmp/pk_got; uok=0; }
pk_cases "right again" 0 "1 tests, 0 failed" "calc_2.txt" --update
rm -rf $pk/calc $pk/ran $pk/tests/cases_test.ei
# a test that reads a file which it does not name: a warning, and it runs every time
mkdir -p $pk/data && echo 1 >$pk/data/a.txt && echo 2 >$pk/data/b.txt
cat >$pk/tests/names_test.ei <<'EI'
import std.fs
import std.testing

test "two files" {
    testing.input("data/a.txt")
    let _ = fs.mkdir_all("made".bytes())
    let _ = fs.write("made/own.txt".bytes(), "x".bytes())
    let _ = fs.read("made/own.txt".bytes())
    let _ = fs.read("data/none.txt".bytes())
    let _ = fs.read("./data/a.txt".bytes())
    let _ = fs.remove_all("made".bytes())
    assert fs.read_text("data/b.txt".bytes()).is_ok()
}

test "a folder" {
    testing.input("data")
    assert fs.list("data".bytes()).unwrap().len() == 2
    assert fs.read_text("data/b.txt".bytes()).is_ok()
}
EI
pk_names() { # <what> <the last line> <how often it warns>
  pk_test "$1" 0 "$2" tests/names_test.ei
  [ "$(grep -c 'warning: the test "' $tmp/pk_got)" = $3 ] || { echo "FAIL usage: test ($1) gives:"; cat $tmp/pk_got; uok=0; }
}
pk_names "a file that is not named" "2 tests, 0 failed" 1
[ "$(grep 'testing.input' $tmp/pk_got)" = '    testing.input("data/b.txt")' ] && grep -q 'the test "two files" reads' $tmp/pk_got || { echo "FAIL usage: a file that is not named gives:"; cat $tmp/pk_got; uok=0; }
pk_names "it runs again" "2 tests, 0 failed, 1 unchanged" 1
sed -i.bak 's|testing.input("data/a.txt")|testing.input("data/a.txt"); testing.input("data/b.txt")|' $pk/tests/names_test.ei && rm -f $pk/tests/names_test.ei.bak
pk_names "now it is named" "2 tests, 0 failed, 1 unchanged" 0
pk_names "nothing changed" "2 tests, 0 failed, 2 unchanged" 0
# the same for a program with its expected output
printf 'import std.fs\nimport std.testing\n\nfn main() uses io, fs {\n    testing.input("data/a.txt")\n    print(fs.read("data/b.txt".bytes()).is_ok())\n}\n' >$pk/tests/names_test.ei
echo true >$pk/tests/names_test.out
pk_names "a program that does not name a file" "1 tests, 0 failed" 1
pk_names "the program runs again" "1 tests, 0 failed" 1
rm -rf $pk/data $pk/tests/names_test.ei $pk/tests/names_test.out
(cd $pk && $newabs test --jobs 0) >/dev/null 2>&1
[ $? = 2 ] || { echo "FAIL usage: test --jobs 0 is not a usage error"; uok=0; }
(cd $pk && $newabs check --jobs 2 lib.ei) >/dev/null 2>&1
[ $? = 2 ] || { echo "FAIL usage: check --jobs is not a usage error"; uok=0; }
rm -rf $pk
# build -o into a directory that does not exist yet: it is created
printf 'fn main() uses io {\n    print("made")\n}\n' >$tmp/outdir.ei
rm -rf $tmp/outdir_d
$newabs build $tmp/outdir.ei -o $tmp/outdir_d/a/b/prog >$tmp/outdir_out 2>&1 && [ "$($tmp/outdir_d/a/b/prog)" = made ] || { echo "FAIL usage: build -o <new dir>/prog gives:"; cat $tmp/outdir_out; uok=0; }
rm -rf $tmp/outdir_d
# interpret (#117): `main` run by the IR interpreter, no C compiler; a trap is exit 101
printf 'type Shape = | Circle(r: i64) | Rect(w: i64, h: i64)\nfn area(s: Shape) -> i64 {\n    match s {\n        Circle(r) => 3 * r * r\n        Rect(w, h) => w * h\n    }\n}\nfn main() uses io {\n    let xs: List[Shape] = List[Circle(2), Rect(3, 4)]\n    for x in xs { print(area(x)) }\n    print("n={xs.len()}")\n    let ys: List[i64] = List[1, 2]\n    print(ys[5])\n}\n' >$tmp/interp.ei
CC=/nonexistent $newabs interpret $tmp/interp.ei >$tmp/interp_out 2>$tmp/interp_err
[ $? = 101 ] && [ "$(cat $tmp/interp_out)" = "12
12
n=2" ] && grep -q '^eider: runtime error: index out of bounds' $tmp/interp_err || { echo "FAIL usage: interpret gives:"; cat $tmp/interp_out $tmp/interp_err; uok=0; }
# --sanitize and --race (#25): the program is built with the sanitizer (its runtime is in the
# binary), a bad list or a command that can't take them is a usage error
sa=$(pwd)/target/sanitest
rm -rf $sa
mkdir -p $sa
printf 'fn main() uses io {\n    print("hi")\n}\n' >$sa/p.ei
for fl in --sanitize --race --sanitize=thread; do
  EIDER_CACHE=off $newabs build $fl $sa/p.ei -o $sa/p >$tmp/san_got 2>&1
  rc=$?
  # Windows has no ThreadSanitizer: a usage error that says so
  if [ $rc = 2 ] && [ "$fl" != --sanitize ] && grep -q "is not available on Windows" $tmp/san_got; then continue; fi
  if [ $rc != 0 ]; then echo "FAIL usage: build $fl gives:"; head -5 $tmp/san_got; uok=0; continue; fi
  case $fl in --race|--sanitize=thread) want=__tsan_init ;; *) want=__asan_init ;; esac
  grep -aq $want $sa/p || { echo "FAIL usage: build $fl: no $want in the binary"; uok=0; }
done
EIDER_CACHE=off $newabs run --sanitize $sa/p.ei >$tmp/san_got 2>&1
[ "$(cat $tmp/san_got)" = hi ] || { echo "FAIL usage: run --sanitize gives:"; head -5 $tmp/san_got; uok=0; }
for bad in "--sanitize=bogus" "--sanitize=thread,address" "--sanitize --race"; do
  $newabs build $bad $sa/p.ei >/dev/null 2>&1
  [ $? = 2 ] || { echo "FAIL usage: build $bad is not a usage error"; uok=0; }
done
$newabs check --sanitize $sa/p.ei >/dev/null 2>&1
[ $? = 2 ] || { echo "FAIL usage: check --sanitize is not a usage error"; uok=0; }
rm -rf $sa
# `build --object` (#263): only the program's object; linked by hand with the C core it runs. For a
# `-linux-gnu` target it is the way to build (without it: a usage error); `--object` goes with build only.
# A cross build this machine can't link stops before the front end, naming cross.md.
ob=$tmp/object
mkdir -p $ob
if EIDER_CACHE=off $newabs build --object tests/run/adt.ei -o $ob/adt.o >$ob/log 2>&1 \
  && ${CC:-cc} -std=c11 -O2 -pthread -I core -c -o $ob/rt.o core/eider_rt.c 2>>$ob/log \
  && ${CC:-cc} -std=c11 -O2 -pthread -I core -c -o $ob/core.o core/eider_core.c 2>>$ob/log \
  && ${CC:-cc} -pthread -o $ob/adt $ob/adt.o $ob/rt.o $ob/core.o -lm 2>>$ob/log; then
  $ob/adt >$tmp/o 2>&1; ran adt | cmp -s - $tmp/o || { echo "FAIL usage: a program linked by hand from build --object gives the wrong output"; uok=0; }
else
  echo "FAIL usage: build --object, then a link with the C core:"; head -5 $ob/log; uok=0
fi
if EIDER_CACHE=off $newabs build --object --target aarch64-linux-gnu tests/run/adt.ei -o $ob/a64.o >$ob/log 2>&1; then
  # an ELF relocatable (e_type 1) for AArch64 (e_machine 183 = b7)
  [ "$(od -A n -t x1 -j 16 -N 4 $ob/a64.o | tr -d ' ')" = 0100b700 ] || { echo "FAIL usage: build --object --target aarch64-linux-gnu is not an AArch64 object"; uok=0; }
else
  echo "FAIL usage: build --object --target aarch64-linux-gnu:"; head -5 $ob/log; uok=0
fi
$newabs build --target aarch64-linux-gnu tests/run/adt.ei -o $ob/x >$ob/log 2>&1
[ $? = 2 ] && grep -q -- '--object' $ob/log || { echo "FAIL usage: a -linux-gnu target without --object is not a usage error that names --object"; uok=0; }
$newabs run --object tests/run/adt.ei >/dev/null 2>&1
[ $? = 2 ] || { echo "FAIL usage: run --object is not a usage error"; uok=0; }
CC=$ob/no-such-cc $newabs build --target aarch64-linux-musl $ob/no-such-file.ei -o $ob/x >$ob/log 2>&1
[ $? = 1 ] && grep -q "can't build a program for aarch64-linux-musl" $ob/log && grep -q 'cross.md' $ob/log || { echo "FAIL usage: a cross build without a C compiler for the target should stop first, naming cross.md:"; head -3 $ob/log; uok=0; }
rm -rf $ob
if [ $uok = 1 ]; then echo "ok   usage: --help lists every command and equals the recorded results; unknown options, commands and stray arguments exit 2; --version is VERSION; run passes program arguments; an eiderc below <root>/bin finds the toolchain; build --object links by hand and cross-compiles; a cross build that can't link stops first"; else fail=1; fi
fi
[ -n "$part" ] && exit $fail

# ---- the driver: every part (and shard) a process, at most $TEST_JOBS at once
want=${only:-$PARTS}
J=${TEST_JOBS:-$(nproc 2>/dev/null || echo 4)}
green=
if [ -z "$BLESS$only" ]; then
  green=$(sh scripts/green.sh key recorded "$new")
  if sh scripts/green.sh show "$green"; then exit 0; fi
fi
R=$(mktemp -d)
trap 'rm -rf "$R" target/runtest/.objects' EXIT
rm -rf target/runtest
mkdir -p target/runtest
# the parts with the most work first, so the short ones fill in behind them
for p in manifest sandbox run usage cache profile export wasm check meaning determinism $PARTS; do
  case " $want " in *" $p "*) ;; *) continue ;; esac
  case " $queued " in *" $p "*) continue ;; esac
  queued="$queued $p"
  k=1
  # (more shards than jobs, so that one slow file does not hold up the end)
  case $SHARDED in *" $p "*) [ "$J" -gt 1 ] && k=$J; [ $p = run ] && [ "$J" -gt 1 ] && k=$((J * 3)) ;; esac
  i=1
  while [ $i -le $k ]; do echo "$p $i $k"; i=$((i + 1)); done
done >$R/queue
cat >$R/one <<'EOF'
a=$(date +%s)
sh scripts/test-compiler.sh --part $2 $3 $4 >$1/$2.$3.out 2>&1
echo $? >$1/$2.$3.rc
echo "$(($(date +%s) - a))s $2 $3/$4" >>$1/times
EOF
export TC_NEW="$new" TC_NOVENDOR="$novendor"
# the compile cache, kept from run to run (scripts/test-cache.sh): a program whose LLVM IR, flags and C compiler did not
# change is not compiled again; it still runs. The parts that test the cache, or need it off, set EIDER_CACHE themselves
EIDER_CACHE=$(sh scripts/test-cache.sh "$(pwd)/target/runtest/.objects"); export EIDER_CACHE
EIDER_CACHE_MAX=${EIDER_CACHE_MAX:-1G}; export EIDER_CACHE_MAX
TC_TOOLS=$(sh scripts/test-passes.sh tools); export TC_TOOLS
xargs -P "$J" -L1 sh $R/one $R <$R/queue
fail=0
for p in $PARTS; do
  case " $want " in *" $p "*) ;; *) continue ;; esac
  { grep "^$p " $R/queue | while read -r p i k; do
      cat $R/$p.$i.out
      # a part that stopped without saying why (a shell error, a signal) is a failure too
      rc=$(cat $R/$p.$i.rc 2>/dev/null || echo "no result")
      [ "$rc" = 0 ] || grep -q '^FAIL\|^  FAIL' $R/$p.$i.out || echo "FAIL $p (part $i of $k) exited $rc without a FAIL line"
      [ "$rc" = 0 ] || echo "$p $i" >>$R/failed
    done
    summary $p; } >$R/part
  cat $R/part
  grep -q '^FAIL' $R/part && fail=1
done
[ -f $R/failed ] && fail=1
[ -n "$times" ] && sort -rn $R/times >&2
[ $fail = 0 ] && [ -n "$green" ] && { for p in $PARTS; do grep "^$p " $R/queue | while read -r p i k; do cat $R/$p.$i.out; done; summary $p; done; } | sh scripts/green.sh write "$green" recorded "$new"
exit $fail
