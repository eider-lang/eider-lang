#!/bin/sh
# Whether a commit may be released as <version>, when several series (MAJOR.MINOR) get releases (docs/site/tooling/releases.md,
# "Release branches"; #373). Upgrading to the next series must never lose anything:
#
#   sh scripts/series.sh <repository> <commit> <version>
#
# - The newest series, main's or one that main moves to: the branch of the series before it has no commit that this one lacks.
# - An older series: the commit is on the branch of its series, and the newest release of main's series has it already. So a fix is
#   merged into the newer series and released there first.
# Prints `current` or `older`, or says what is wrong and exits 1. The repository is a clone with its branches (origin/...) and tags.
# scripts/publish.sh and scripts/publish-siblings.sh ask it, and the workflow "Publish release" before anybody is asked to approve.
[ $# = 3 ] || { sed -n '2,/^[^#]/s/^# \{0,1\}//p' "$0"; exit 2; }
d=$1 c=$2 v=$3
name=$(basename "$(git -C "$d" config remote.origin.url || echo "$d")" .git)
die() { echo "series: $name $v: $*" >&2; exit 1; }
has() { git -C "$d" merge-base --is-ancestor "$1" "$2"; }
branch() { git -C "$d" rev-parse -q --verify "refs/remotes/origin/$1" > /dev/null; }
case $v in *.*.*) s=${v%.*} ;; *) die "not a version" ;; esac
m=$(git -C "$d" show origin/main:VERSION | tr -d ' \n') || die "main has no VERSION"
m=${m%.*}
if [ "$(printf '%s\n%s\n' "$s" "$m" | sort -V | tail -1)" = "$s" ]; then
  before=${s%.*}.$((${s#*.} - 1))
  if branch "$before" && ! has "origin/$before" "$c"; then
    die "the branch $before has commits that this one lacks (merge it into $s first): $(git -C "$d" log --format='%h %s' "$c..origin/$before" | head -5 | paste -sd';' -)"
  fi
  echo current; exit 0
fi
branch "$s" || die "main is at $m, and there is no branch $s"
has "$c" "origin/$s" || die "$c is not on the branch $s"
newest=$(git -C "$d" tag -l "v$m.*" | sort -V | tail -1)
[ -n "$newest" ] || die "$m has no release yet"
has "$c" "$newest" || die "the newest release of $m, $newest, lacks $c: merge the branch $s into $m and release that first"
echo older
