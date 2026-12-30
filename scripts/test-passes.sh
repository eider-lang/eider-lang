#!/bin/sh
# Which programs passed their test, so that a run repeats only those that a change reaches (docs/compiler.md, "C8.139: the graph, and unchanged tests").
#
#   sh scripts/test-passes.sh tools   the hash of what every test depends on besides its program: the C compilers, the C library, the
#                                     system, the C core, the compiler's driver (it links and starts the programs), the settings, and
#                                     the script that judges the result
#   . scripts/test-passes.sh          for scripts/test-compiler.sh: pass_key <file> run|test, with $new, $tmp, $sans, $TC_TOOLS, want_of
#
# A pass is a file in <compile cache>/pass, beside the objects and the graphs, named by the hash of the tools, the program's key
# (`eiderc graph`: every function, type and constant it can reach, as compiled), what the compiler said about it, and its expected
# output. So there is nothing to forget: another input is another name. Only passes are kept.
if [ "$1" = tools ]; then
  cd "$(dirname "$0")/.." || exit 1
  { for c in "${EIDER_LLVM_CC:-clang}" "${CC:-cc}"; do $c --version 2>&1; done
    ldd --version 2>&1 | head -1; uname -srm; [ "$(uname -s)" != Darwin ] || sw_vers
    env | grep '^EIDER_' | grep -vE '^EIDER_(CACHE|CACHE_MAX|TEST_CACHE|ROOT|HOME|JOBS|GREEN_DIR|SIBLINGS|TOOLCHAIN)=' | sort
    git ls-files -co --exclude-standard core compiler/driver.ei compiler/build.ei compiler/main.ei compiler/sanitize.ei compiler/toolchain.ei compiler/testlog.ei scripts/test-compiler.sh scripts/test-passes.sh |
      sort | while IFS= read -r p; do [ ! -f "$p" ] || echo "$p"; done | git hash-object --stdin-paths
  } | git hash-object --stdin
  exit
fi

# prints the file that says it passed (there or not); nothing when that can't be known
pass_key() {
  [ -z "$BLESS" ] && [ "${VERIFY_ALL:-0}" != 1 ] && [ -n "$TC_TOOLS" ] && [ "${EIDER_CACHE:-off}" != off ] || return 0
  m=; [ "$2" = test ] && m=--test
  # (EIDER_KEPT=check: and what its checks did can be done again, docs/compiler.md "C8.142")
  EIDER_KEPT=check $new graph "$1" $m >$tmp/graph 2>$tmp/graph.said || return 0
  # it can call what may give another result each time (a file, the clock, the network, a thread, C): it always runs
  grep -qx varies $tmp/graph || return 0
  o=${1%.ei}.out; [ "$2" = test ] && o=${1%.ei}.test.out
  k=$({ echo "$TC_TOOLS $2 $1 $sans"; sed -n 1p $tmp/graph; cat $tmp/graph.said; sed -n 's|^// nosan: ||p' "$1"
        [ -f "$o" ] && cat "$o"; echo "--"; want_of "$1" "$2"; } | git hash-object --stdin)
  mkdir -p "$EIDER_CACHE/pass" && echo "$EIDER_CACHE/pass/$k"
}
