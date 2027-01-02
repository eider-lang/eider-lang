# What the groups of tests/manifest share (run.sh says what they are): a toolchain and caches in a directory of
# their own, `both` and `ck`, and a program to build. Each group is `sh tests/manifest/<group>.sh <eiderc>`, from the
# checkout's root, and ends with `finish`.
eiderc=$1
root=$(pwd)
work=$(mktemp -d) || exit 1
trap 'rm -rf "$work"' EXIT
fail=0
nok=0

# a toolchain of our own, so that a std module can be edited
tc=$work/tc
mkdir -p "$tc" "$work/home"
cp -R "$root/core" "$root/std" "$root/VERSION" "$tc/"
printf 'fn word() -> str { "one" }\n' > "$tc/std/mtest.ei"
unset EIDER_CFLAGS EIDER_MANIFEST EIDER_LLVM_UNITS EIDER_LLVM_LTO EIDER_LLVM_FLOAT EIDER_LLVM_CC EIDER_SYSROOT EIDER_CRYPTO EIDER_JOBS EIDER_CACHE_MAX EIDER_TOOLCHAIN LIBRARY_PATH CPATH C_INCLUDE_PATH
export EIDER_ROOT=$tc HOME=$work/home EIDER_HOME=$work/home/.eider
C=$work/cache
R=$work/ref

same() { [ "$(cksum < "$1")" = "$(cksum < "$2")" ]; }
# ... two programs. Apple's linker makes the program's id (LC_UUID) from the paths of the objects too, and with -g the
# program names them: there it is everything else that has to be the same, so also not the signature, which covers both.
if [ "$(uname -s)" = Darwin ]; then
  bare() {
    cp "$1" "$work/bare" && strip -S "$work/bare" 2> /dev/null; codesign --remove-signature "$work/bare" 2> /dev/null
    perl -0777 -pe 'my ($n, $o) = (unpack("V", substr($_, 16, 4)), 32); for my $i (1 .. $n) { my ($c, $z) = unpack("VV", substr($_, $o, 8)); substr($_, $o + 8, 16) = "\0" x 16 if $c == 0x1b; $o += $z }' "$work/bare" | cksum
  }
  same_program() { [ "$(bare "$1")" = "$(bare "$2")" ]; }
else same_program() { same "$1" "$2"; }; fi
# the manifests in cache $1 (default $C), with their inodes
man() { find "${1:-$C}/man" -type f -exec ls -i {} + 2>/dev/null | sort; }
nman() { find "${1:-$C}/man" -type f 2>/dev/null | wc -l | tr -d ' '; }

# both <dir> <eiderc args...>: the command in <dir> with the manifest and as the reference; $ENVS
# (NAME=value words) is the environment of both. Sets `agree` (the two gave the same exit code,
# stdout, stderr and program `prog`) and `hit` (the first wrote no manifest).
ENVS=
both() {
  d=$1; shift
  rm -f "$d/prog" "$work/m.bin" "$work/r.bin"
  before=$(man)
  (cd "$d" && env $ENVS EIDER_CACHE="$C" "$eiderc" "$@" > "$work/m.out" 2> "$work/m.err"; echo $? > "$work/m.rc")
  after=$(man)
  [ -f "$d/prog" ] && mv "$d/prog" "$work/m.bin"
  (cd "$d" && env $ENVS EIDER_CACHE="$R" EIDER_MANIFEST=0 "$eiderc" "$@" > "$work/r.out" 2> "$work/r.err"; echo $? > "$work/r.rc")
  [ -f "$d/prog" ] && mv "$d/prog" "$work/r.bin"
  # (a message can name a file of the compiler's own temporary directory, which has the process's number)
  for txt in m.out m.err r.out r.err; do sed 's|[^ ]*/tmp/eiderc-[0-9]*-[0-9]*|eiderc-tmp|g' "$work/$txt" > "$work/norm" && cp "$work/norm" "$work/$txt"; done
  agree=1
  same "$work/m.rc" "$work/r.rc" && same "$work/m.out" "$work/r.out" && same "$work/m.err" "$work/r.err" || agree=0
  if [ -f "$work/m.bin" ] || [ -f "$work/r.bin" ]; then
    [ -f "$work/m.bin" ] && [ -f "$work/r.bin" ] && same_program "$work/m.bin" "$work/r.bin" || agree=0
  fi
  if [ "$before" = "$after" ]; then hit=1; else hit=0; fi
}
# ck <hit|miss|any> <what>: the last `both` agreed with its reference and was that
ck() {
  bad=
  [ $agree = 1 ] || bad="differs from the full build (exit $(cat "$work/m.rc") and $(cat "$work/r.rc"): $(head -2 "$work/m.err" | tr '\n' ' ') / $(head -2 "$work/r.err" | tr '\n' ' '))"
  case $1 in
    hit) [ $hit = 1 ] || bad="$bad should be served from the manifest, and was built" ;;
    miss) [ $hit = 0 ] || bad="$bad should be built, and no manifest was written" ;;
  esac
  if [ -n "$bad" ]; then echo "FAIL manifest: $2: $bad"; fail=1; else nok=$((nok + 1)); fi
}
# ran <text> <what>: the program the manifest build made prints <text> first
ran() {
  got=$("$work/m.bin" 2>&1 | head -1)
  [ "$got" = "$1" ] || { echo "FAIL manifest: $2: the program prints '$got', not '$1'"; fail=1; }
}
# ok <what>: an ok line while nothing has failed
ok() { [ $fail != 0 ] || echo "ok   manifest: $1"; }

# finish: the group's last line, and its exit code
finish() {
  [ $fail != 0 ] || echo "ok   manifest: $(basename "$0" .sh): $nok builds, each the same as the full build (exit code, stdout, stderr, program)"
  exit $fail
}

# a program of a few files, in no package
p=$work/p
mkdir -p "$p/data"
cat > "$p/main.ei" <<'EOF'
import util
import std.mtest

const Q: str = comptime embed("data/q.txt")

fn main() uses io {
    print(util.name())
    print(mtest.word())
    print(Q)
}
EOF
printf 'fn name() -> str { "util one" }\n' > "$p/util.ei"
printf 'select 1\n' > "$p/data/q.txt"
# ... and one with arguments and tests
printf 'import std.env\nimport std.io\n\nfn main() uses io {\n    let a = env.args()\n    for i in 1..a.len() { io.outln(a[i]) }\n    print(1.5 + (a.len() as f64))\n    env.exit(3)\n}\n\ntest "adds" {\n    assert(1 + 1 == 2)\n}\n\ntest "more: adds" {\n    assert(2 + 2 == 4)\n}\n' > "$p/args.ei"
