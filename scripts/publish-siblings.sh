#!/bin/sh
# Releases the repositories that go with a release of eider-lang: the libraries, eider-lsp, tree-sitter-eider and eider-profiler.
#
#   sh scripts/publish-siblings.sh <QUALIFICATION.txt> <new, empty directory> [--dry-run]
#
# The record names the commit of each one that the release was tested with. For each:
# 0. scripts/series.sh says that it loses nothing of another series. When that commit comes after its `main`, as for a library that
#    needs the new release, `main` moves to it; for an older series `main` stays.
# 1. When its VERSION has no tag yet, that commit gets the tag v<VERSION>. A tag that is there stays as it is: commits after it wait for
#    the next version of that library.
# 2. When the registry (https://github.com/eider-lang/registry) does not have that version of the library, it is added.
# So it can run again after a failure, and does only what is left. The workflow "Publish release" runs it after the release is out.
# Needs git, python3 and an installed `eider` of the release's series; and SIBLINGS_TOKEN, a token that can write to the repositories
# (scripts/app-token.sh), but for --dry-run, which changes nothing anywhere.
record=$1 W=$2 dry=$3
[ -f "$record" ] && [ -n "$W" ] || { sed -n '2,/^[^#]/s/^# \{0,1\}//p' "$0"; exit 2; }
org=https://github.com/eider-lang
[ -n "$dry" ] || [ -n "$SIBLINGS_TOKEN" ] || { echo "publish-siblings: needs SIBLINGS_TOKEN" >&2; exit 1; }
to=https://x-access-token:$SIBLINGS_TOKEN@github.com/eider-lang   # for pushes alone
export GIT_TERMINAL_PROMPT=0
mkdir -p "$W/out" || exit 1
git clone -q $org/registry.git "$W/registry" || exit 1

one() { # name commit: a line to say, and `add` to $W/out/<name>.add when the registry lacks it
  d=$W/$1
  git clone -q --filter=blob:none "$org/$1.git" "$d" || return 1
  moved=
  v=$(git -C "$d" show "$2:VERSION" | tr -d ' \n')
  case $v in *[!0-9.]* | "") echo "FAIL $1: VERSION is \`$v\`"; return 1 ;; esac
  # what is out already is not asked about again
  kind=current
  [ "$(git -C "$d" rev-parse -q --verify "refs/tags/v$v^{commit}")" = "$2" ] && git -C "$d" merge-base --is-ancestor "$2" origin/main ||
    kind=$(sh scripts/series.sh "$d" "$2" "$v" 2>&1) || { echo "FAIL $1: $kind"; return 1; }
  if [ "$kind" = current ] && ! git -C "$d" merge-base --is-ancestor "$2" origin/main; then
    git -C "$d" merge-base --is-ancestor origin/main "$2" 2>/dev/null || { echo "FAIL $1: main has commits that $2, the tested one, lacks"; return 1; }
    [ -n "$dry" ] || git -C "$d" push -q "$to/$1.git" "$2:refs/heads/main" || { echo "FAIL $1: could not move main to $2"; return 1; }
    moved=", main moved to it"
  fi
  if git -C "$d" rev-parse -q --verify "refs/tags/v$v" > /dev/null; then
    if [ "$(git -C "$d" rev-parse "v$v^{commit}")" = "$2" ]; then said="v$v is out"; else said="v$v is out; there are commits after it"; fi
  else
    said="tagged v$v"
    if [ -z "$dry" ]; then
      git -C "$d" -c user.name="github-actions[bot]" -c user.email="41898282+github-actions[bot]@users.noreply.github.com" tag -a "v$v" "$2" -m "$1 $v" &&
        git -C "$d" push -q "$to/$1.git" "v$v" || { echo "FAIL $1: could not push the tag v$v"; return 1; }
    fi
  fi
  case $1 in eider-lsp | eider-profiler | tree-sitter-eider | eider-example-shopping-service) ;; # programs, not packages
  *) if ! grep -q "\"version\":\"$v\"" "$W/registry/packages/github.com/eider-lang/$1.jsonl" 2>/dev/null; then
      said="$said, added to the registry"; echo "$v" > "$W/out/$1.add"
    fi ;;
  esac
  echo "ok   $1: $said$moved"
}
grep -E '^(eider-[a-z-]+|tree-sitter-eider) [0-9a-f]{40}$' "$record" | grep -v '^eider-lang ' > "$W/list"
[ -s "$W/list" ] || { echo "publish-siblings: $record names no commits" >&2; exit 1; }
while read -r name commit; do (one "$name" "$commit" > "$W/out/$name" 2>&1 || touch "$W/bad") & done < "$W/list"
wait
cat $(cut -d' ' -f1 "$W/list" | sed "s|^|$W/out/|")
[ ! -e "$W/bad" ] || exit 1
[ -z "$dry" ] || { echo "publish-siblings: dry run: nothing was tagged or added"; exit 0; }

# every tag is there now, so the order in which packages that need each other are added doesn't matter
new=
for f in "$W"/out/*.add; do
  [ -e "$f" ] || continue
  n=$(basename "$f" .add); v=$(cat "$f"); new="$new, $n $v"
  python3 -I "$W/registry/registry.py" add "$org/$n.git" "$v" || touch "$W/bad"
done
[ ! -e "$W/bad" ] || { echo "publish-siblings: the registry is unchanged" >&2; exit 1; }
[ -n "$new" ] || { echo "publish-siblings: the registry has them all"; exit 0; }
cd "$W/registry" && git add packages &&
  git -c user.name="github-actions[bot]" -c user.email="41898282+github-actions[bot]@users.noreply.github.com" commit -q -m "Add ${new#, }" &&
  git push -q "$to/registry.git" HEAD:main && echo "publish-siblings: added to the registry: ${new#, }"
