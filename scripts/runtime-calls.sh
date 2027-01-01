#!/bin/sh
# The system calls that the runtime itself makes on Linux: a program in a sandbox of its own that ends at an unknown call has to
# know of a new one before it updates. docs/runtime-calls.txt has them, each with the version that brought it.
#
#   sh scripts/runtime-calls.sh          the list has what the C sources call, and nothing else; and the calls that came with this
#                                        VERSION are named in its section of CHANGELOG.md, in a line that begins `- System calls:`
#   sh scripts/runtime-calls.sh list [<checkout>]    what the C sources call, one name in a line
#
# Found by name: `syscall(SYS_x`, and C library functions that are named as a call in the sandbox's table (core/platform/linux/sandbox.inc)
# or in $library below. Which call the C library makes for a function is its own matter (`open` is `openat`).
cd "$(dirname "$0")/.." || exit 1
root=$PWD
library="_exit accept4 closedir copy_file_range dlopen execvp fdopendir fopen freeaddrinfo freeifaddrs getaddrinfo getifaddrs getnameinfo getpwnam getpwuid if_nametoindex mkdtemp mkstemp opendir posix_fallocate posix_openpt posix_spawn posix_spawnp pread pthread_create pthread_kill pthread_sigmask pwrite raise readdir realpath recv remove sem_wait send sigaction sigprocmask sigwait statvfs sysconf tcgetattr tcgetpgrp tcsetattr usleep waitpid"
list() { # checkout
  { grep -o 'S([a-z0-9_]*,' "$root/core/platform/linux/sandbox.inc" | sed -e 's/^S(//' -e 's/,$//'; printf '%s\n' $library
    # and every name the kernel has, where its header is: a call that is in neither list yet
    printf '#include <sys/syscall.h>\n' | ${CC:-cc} -E -dM - 2>/dev/null | sed -n 's/^#define __NR_\([a-z0-9_]*\) .*/\1/p'; } | sort -u > "$T/names"
  # (without comments and strings: their words are no calls)
  for f in "$1"/core/eider_core.c "$1"/core/eider_core_ext.h "$1"/core/eider_rt.c "$1"/core/eider_prof.c "$1"/core/platform/linux/*.inc "$1"/core/platform/posix/*.inc; do
    [ ! -f "$f" ] || cat "$f"
  done | tr -d '\r' | awk '# (what is for macOS alone is no call on Linux)
      /^ *# *if/ { d++; if (!s && $0 ~ /^ *# *if defined\(__APPLE__\) *$/) s = d }
      s == d && /^ *# *(elif|else)/ { s = 0 }
      !s
      /^ *# *endif/ { if (s == d) s = 0; d-- }' | sed -e "s/'\\\\\{0,1\}\"'//g" -e 's/\\"//g' -e 's/"[^"]*"//g' |
    awk '{ out = ""
           while ($0 != "") {
             if (c) { i = index($0, "*/"); if (!i) break; $0 = substr($0, i + 2); c = 0; continue }
             i = index($0, "/*"); j = index($0, "//")
             if (j && (!i || j < i)) { out = out substr($0, 1, j - 1); break }
             if (!i) { out = out $0; break }
             out = out substr($0, 1, i - 1) " "; $0 = substr($0, i + 2); c = 1
           }
           print out }' > "$T/code"
  { grep -o 'SYS_[a-z0-9_]*' "$T/code" | sed 's/^SYS_//'
    grep -o 'syscall(SB_NR_[A-Z_]*' "$T/code" | sed -e 's/.*SB_NR_//' -e 's/^SECCOMP$/seccomp/' -e 's/^LL_CREATE$/landlock_create_ruleset/' \
      -e 's/^LL_ADD$/landlock_add_rule/' -e 's/^LL_RESTRICT$/landlock_restrict_self/'
    awk '{ gsub(/ *\(/, "("); gsub(/[^A-Za-z0-9_.>]/, "&\n"); print }' "$T/code" | sed -n 's/^\([a-z_][a-z0-9_]*\)($/\1/p' | sort -u | grep -Fx -f "$T/names"
  } | sort -u
}
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
LC_ALL=C; export LC_ALL
if [ "$1" = list ]; then list "${2:-.}"; exit; fi
known=docs/runtime-calls.txt version=$(tr -d ' \r\n' < VERSION) bad=0
list . > "$T/now"
tr -d '\r' < $known | sed -e '/^#/d' -e '/^$/d' > "$T/table"
awk '{ print $1 }' "$T/table" | sort > "$T/known"
new=$(comm -13 "$T/known" "$T/now" | tr '\n' ' ') gone=$(comm -23 "$T/known" "$T/now" | tr '\n' ' ')
[ -z "$new" ] || { echo "FAIL runtime calls: not in $known: $new(add each with $version, and a line \`- System calls: ...\` in CHANGELOG.md)"; bad=1; }
[ -z "$gone" ] || { echo "FAIL runtime calls: in $known, but no longer made: $gone(remove them)"; bad=1; }
said=$(tr -d '\r' < CHANGELOG.md | awk -v v="## $version" '$0 == v { on = 1; next } /^## / { on = 0 } on' | awk '/^- / { on = /^- System calls:/ } on' | tr '\n' ' ')
for n in $(awk -v v="$version" '$2 == v { print $1 }' "$T/table"); do
  case "$said" in *"\`$n\`"*) ;; *) echo "FAIL runtime calls: \`$n\` is new in $version, and CHANGELOG.md has no line \`- System calls:\` there that names it"; bad=1 ;; esac
done
[ $bad = 0 ] && echo "ok   runtime calls: the $(wc -l < "$T/now" | tr -d ' ') that the core's C sources make on Linux are in $known"
exit $bad
