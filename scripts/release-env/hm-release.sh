#!/bin/sh
# Prepare and test a release on a machine of its own, made with Harbormaster's `hm` (docs: hm-release.md).
#
#   sh scripts/release-env/hm-release.sh new <machine>                 make the machine (Fedora 44, 8 vCPU, 16 GB, 60 GB) and set it up
#   sh scripts/release-env/hm-release.sh send <machine> [<branch>]     the committed state of this checkout, and the siblings' <branch> (default: this checkout's)
#   sh scripts/release-env/hm-release.sh run <machine> <step> [args]   start a step of hm-guest.sh in the background
#   sh scripts/release-env/hm-release.sh status <machine>              what ran, what failed, what runs now
#   sh scripts/release-env/hm-release.sh log <machine> <name> [lines]  the end of one log
#   sh scripts/release-env/hm-release.sh get <machine> <path> <file>   copy a file back (a path relative to the machine's /home/dev/run)
#   sh scripts/release-env/hm-release.sh native <machine> <directory> what a run of release.yml made (gh run download's directory), to /home/dev/run/native: the macOS and Windows packages, and the records of the Linux jobs
#
# Sign in first (`hm login`) and set HM_URL, or have the server in hm's configuration. The machine is the only one touched;
# remove it when the release is out (`hm rm -f <machine>`). No signing key ever goes to it: a release is signed by the
# Sign release workflow (docs/site/tooling/releases.md).
here=$(cd "$(dirname "$0")" && pwd -P); root=$(cd "$here/../.." && pwd -P)
HM=${HM:-hm}; R=/home/dev/run
h() { MSYS_NO_PATHCONV=1 "$HM" "$@"; }   # Git Bash on Windows rewrites /root/... in arguments otherwise
die() { echo "hm-release: $*" >&2; exit 1; }
[ $# -ge 2 ] || { sed -n '2,/^[^#]/s/^# \{0,1\}//p' "$0"; exit 2; }
command -v "$HM" >/dev/null 2>&1 || die "no hm on the PATH (HM=<path> names it)"
cmd=$1; vm=$2; shift 2
on() { h exec "$vm" -- sh -c "$1"; }
# scripts go over without carriage returns, whatever the checkout has
put() {
  t=$(mktemp) || exit 1; tr -d '\r' < "$1" > "$t"
  (cd "$(dirname "$t")" && h cp "$(basename "$t")" "$vm:$2" >/dev/null) || { rm -f "$t"; die "cannot copy $1"; }; rm -f "$t"
}
scripts() { for f in hm-guest.sh packages.txt sysroots.sh; do put "$here/$f" "/root/$f"; done; }
case $cmd in
new)
  h run --name "$vm" --size large --disk 60G --restart no docker.io/library/fedora:44 -- sleep infinity || exit 1
  scripts; on 'sh /root/hm-guest.sh start setup' ;;
send)
  b=${1:-$(git -C "$root" branch --show-current)}; [ -n "$b" ] || die "which branch?"
  [ -z "$(git -C "$root" status --porcelain)" ] || die "the tree is not clean: only what is committed is sent"
  scripts
  (cd "$root" && mkdir -p target && git bundle create -q target/hm-release.bundle HEAD origin/main && h cp target/hm-release.bundle "$vm:/root/eider-lang.bundle" >/dev/null) || die "cannot copy the bundle"
  on "sh /root/hm-guest.sh start clone $b $(git -C "$root" rev-parse HEAD)" ;;
run) [ $# -ge 1 ] || die "which step?"; scripts; on "sh /root/hm-guest.sh start $*" ;;
status) on 'sh /root/hm-guest.sh status' ;;
log) on "tail -n ${2:-40} $R/log/$1.log" ;;
get) (cd "$(dirname "$2")" && h cp "$vm:$R/$1" "$(basename "$2")") ;;
native)
  [ -d "$1" ] || die "no directory $1"
  on "rm -rf $R/native; mkdir -p $R/native"
  find "$1" -type f | while IFS= read -r f; do (cd "$(dirname "$f")" && h cp "$(basename "$f")" "$vm:$R/native/$(basename "$f")") || exit 1; done || die "cannot copy the packages"
  on "chown -R dev:dev $R/native; ls -l $R/native; sh /root/hm-guest.sh root records; tail -n 1 $R/log/records.log" ;;
*) die "unknown command $cmd" ;;
esac
