#!/bin/sh
# The directory of the compile cache that the tests use (docs/site/tooling/releases.md, "What a test run repeats").
#   sh scripts/test-cache.sh <directory>   prints it: the kept one, or <directory>, which the caller makes for one run and removes
# The kept one is $EIDER_TEST_CACHE (default target/test-cache). Its entries are found by their content (the LLVM IR, every flag, the
# C compiler's version; docs/compiler.md, "The cache key and layout"), so a changed program is compiled again and an unchanged one is not.
# Every test still runs. VERIFY_ALL=1 begins with nothing: that run also shows whether an old entry hid something.
cd "$(dirname "$0")/.." || exit 1
if [ "${VERIFY_ALL:-0}" = 1 ]; then echo "$1"; else echo "${EIDER_TEST_CACHE:-$(pwd)/target/test-cache}"; fi
