#!/bin/sh
# One job of a release's Linux work, as root in a fresh Fedora 44 container (README.md): GitHub's workflows run it, and so can you.
#   seed <checkout> <directory>             the compiler from the seed and from the previous release: both must give the same one. Only
#                                           when the seed can't build these sources any more, a new one, as a commit in seed.bundle
#   part <checkout> <directory> <unit>...   some units of the qualification (scripts/qualify.sh part). The records of what passed go to
#                                           the directory, and those that are there already count. The unit `package` makes the
#                                           Linux packages and installs them as a user does: to <directory>.package
#   files <checkout> <directory>            the release's files (scripts/ship.sh), from what the run's other jobs left in the directory:
#                                           the packages and every record. They go to <directory>.release
# It installs what the job needs (packages.txt, the C libraries for cross builds, Lean), clones the checkout to /home/dev/run and works
# there as the user `dev`. Every step has a log in /home/dev/run/log, and a line in STATUS there.
R=/home/dev/run; L=$R/log
say() { echo "$(date -u +%H:%M:%S) $*" >> $L/STATUS; }
limits() {
  # What the suites need and a fresh machine lacks. /proc and not sysctl: a container has no sysctl.
  # max_map_count: ThreadSanitizer programs with many tasks fail with ENOMEM without it. 1024 descriptors are too few for the servers' tests
  echo 1048576 > /proc/sys/vm/max_map_count; echo 4194304 > /proc/sys/kernel/pid_max
  echo 1000000 > /proc/sys/kernel/threads-max; echo 1 > /proc/sys/vm/overcommit_memory
  ip link set lo up 2>/dev/null; ulimit -n 1048576; ulimit -u 1000000
}
fetch() { curl -fsSL --retry 3 --retry-all-errors --connect-timeout 20 --speed-limit 1000 --speed-time 60 -o "$2" "$1" && echo "$3  $2" | sha256sum -c -; }   # url file sha256
# Fedora's packages, from the ones GitHub keeps for a week (linux.yml) when they are there: its mirrors take from one minute to twelve
packages() {
  o="-y -q --setopt=keepcache=True --setopt=install_weak_deps=False"
  { [ -f /var/cache/libdnf5/kept ] && dnf -C $o install "$@"; } || dnf $o install "$@"
}
base() { # what `seed` needs: the packages of the list given, the user
  packages $(cat "$1") sudo || return 1
  id dev >/dev/null 2>&1 || useradd -m -u 10001 dev || return 1
  mkdir -p $R/h $R/src; chown -R dev:dev /home/dev
}
sysroots() { sh "$1" /opt/sysroots && ln -sf qemu-aarch64-static /usr/bin/qemu-aarch64; }
lean() {
  [ -x /opt/lean/bin/lean ] ||
    { fetch https://github.com/leanprover/lean4/releases/download/v4.36.0/lean-4.36.0-linux.tar.zst /var/tmp/lean.tar.zst 2b7ab1ed8b92d2e6abfaf41344823b510064dbc9c0260cac73eb496ab2dea6eb &&
      mkdir -p /opt/lean && tar --zstd -xf /var/tmp/lean.tar.zst -C /opt/lean --strip-components=1 && rm /var/tmp/lean.tar.zst; }
}
# ---- the steps that run as dev
env_() {
  export HOME=$R/h USER=dev EIDER_SIBLINGS=$R/src PATH=/usr/bin:/bin:/usr/sbin:/opt/lean/bin:/opt/libtools/bin
  [ ! -d /opt/libtools/py ] || export PYTHON=/opt/libtools/py/bin/python   # what the libraries' tests talk to (libtools.sh)
  export EIDER_SYSROOT=/opt/sysroots/x86_64-linux-musl EIDER_SYSROOT_AARCH64=/opt/sysroots/aarch64-linux-musl EIDER_GLIBC_SYSROOT_AARCH64=/opt/sysroots/aarch64-linux-gnu
  export EIDER_TEST_CACHE=$R/test-cache   # outside the checkout: GitHub keeps it from run to run (scripts/test-cache.sh)
  export EIDER_CLANG_FETCH=1 VERIFY_JOBS=${VERIFY_JOBS:-4}
}
run() { # name command...: log/<name>.log, a line in STATUS; the command's status
  n=$1; shift; "$@" > "$L/$n.log" 2>&1; ran=$?   # (not `rc`: sh has no local variables, and `part` keeps its own in that)
  say "  $n exit=$ran fails=$(grep -a -c '^ *FAIL' "$L/$n.log") skips=$(grep -a -c '^ *skip' "$L/$n.log") $(tail -n 1 "$L/$n.log" | cut -c1-120)"; return $ran
}
siblings() { # the repositories that are released together, to src/: the branch of the version's series (0.13); where there is none, main when
  # it is at that series, else the last release of the series
  s=$(sed 's/\.[0-9]*$//' $R/eider-lang/VERSION); cd $R || return 1
  sib=$(sed -n 's/^SIBLINGS="\(.*\)"/\1/p' eider-lang/scripts/version.sh); [ -n "$sib" ] || { echo "no SIBLINGS in version.sh"; return 1; }
  for r in $sib; do
    git clone -q --branch "$s" https://github.com/eider-lang/$r.git src/$r 2>/dev/null || git clone -q https://github.com/eider-lang/$r.git src/$r || { echo "cannot clone $r"; return 1; }
    case $(cat src/$r/VERSION) in
      $s.*) ;;
      *) t=$(git -C src/$r tag -l "v$s.*" | sort -V | tail -1); [ -n "$t" ] && git -C src/$r checkout -q "$t" || { echo "$r has nothing for $s"; return 1; } ;;
    esac
    echo "$r $(cat src/$r/VERSION) $(git -C src/$r log -1 --format=%h) $(git -C src/$r branch --show-current)"
  done
  (cd src/tree-sitter-eider && npm install --no-audit --no-fund)
}
new_seed() { # for sources that the committed seed can't build (seed/README.md)
  v=$(cat VERSION)
  run new-seed sh scripts/selfhost.sh --seed || return 1
  run from-new-seed sh scripts/selfhost.sh --from-seed || return 1
  git add -A seed && git commit -qm "Seed for $v" || return 1
  [ -z "$(git status --porcelain)" ] || { git status --short; return 1; }
  git bundle create -q $R/seed.bundle HEAD~1..HEAD && git log -1 --stat --format=%H
}
# the seed can't build the sources: its own compile step failed. Any other failure is a bug, and a new seed would hide it
seed_too_old() { grep -q '^selfhost: the seed cannot build these sources' $L/from-seed.log; }
clone() { # checkout: as dev, to $R/eider-lang
  cd $R && git clone -q "$1" eider-lang && cd eider-lang && git remote set-url origin https://github.com/eider-lang/eider-lang.git && git fetch -q origin main
}
seed() { # checkout
  clone "$1" || return 1
  git config user.name klxdev && git config user.email 7481925+klxdev@users.noreply.github.com
  run previous sh scripts/previous.sh fetch || return 1
  if run from-seed sh scripts/selfhost.sh --from-seed; then
    echo no > $R/made
    # here and not only in the leg `driver`: a mistake that takes seconds to find stops the run before every other job begins
    run lint scripts/ei lint compiler/main.ei; return
  fi
  seed_too_old && new_seed && echo yes > $R/made
}
BACKENDS="awslc awslc-fips boringssl libressl"
backends() { for b in $BACKENDS; do run crypto-$b sh scripts/crypto-build.sh $b || return 1; done; }
part() { # checkout unit...: which of the setup a unit needs is at the end
  clone "$1" || return 1; shift
  # the records of the runs before, kept with the compile cache: what passed with the same inputs is not run again (scripts/green.sh)
  export EIDER_GREEN_DIR=$EIDER_TEST_CACHE/green; mkdir -p $EIDER_GREEN_DIR
  cp $R/green/*.ok $EIDER_GREEN_DIR/ 2>/dev/null; touch $R/began
  # the crypto backends take minutes to build: only when a unit that links them must run
  # and they are kept (linux.yml): crypto-build.sh makes again only what its own inputs changed
  [ ! -d $R/crypto ] || { mkdir -p target && mv $R/crypto target/crypto; } || return 1
  export GREEN_BACKENDS="$BACKENDS" VERIFY_SCOPE=qualify EIDER_SANITIZERS=1; b=   # (as qualify.sh sets them)
  case " $* " in *" tool-"* | *" misc "*) run siblings siblings && cd $R/eider-lang || return 1 ;; esac
  case " $* " in *" misc "*) run vendor sh scripts/vendor.sh fetch || return 1 ;; esac
  p=; case " $* " in *" package "*) p=1; n=$#; while [ $n -gt 0 ]; do u=$1; shift; n=$((n - 1)); [ $u = package ] || set -- "$@" $u; done ;; esac
  run previous sh scripts/previous.sh fetch || return 1   # (some keys need the compiler: scripts/ir-key.sh)
  for u in "$@"; do case $u in crypto | eider | pkg | tool-*) sh scripts/green.sh show "$(sh scripts/green.sh key $u)" > /dev/null || b=1 ;; esac; done
  if [ -n "$b" ]; then
    kept=; [ ! -d target/crypto ] || kept=1
    [ -n "$kept" ] || run awslc sh scripts/fetch-awslc.sh || return 1
    backends || return 1
    [ -n "$kept" ] || { mkdir $R/crypto && for d in target/crypto/*; do [ $d = target/crypto/fetch ] || cp -a $d $R/crypto/ || return 1; done; }
  fi
  run units sh scripts/qualify.sh part "$@"; rc=$?
  mkdir -p target/green; find $EIDER_GREEN_DIR -name '*.ok' -newer $R/began -exec cp {} target/green/ \;   # those this run made or used
  find $EIDER_GREEN_DIR -type f -mtime +30 -exec rm {} \;
  [ -z "$p" ] || package || rc=1
  return $rc
}
package() { # never taken from a record: the release needs the files (scripts/ship.sh)
  run package sh -c 'sh scripts/fetch-awslc.sh && sh scripts/vendor.sh fetch && sh scripts/release-native.sh' || return 1
  run install env CI=1 sh scripts/test-install.sh target/release/native || return 1
  { echo "installed: $(git rev-parse HEAD)"; echo "installed on $(uname -srm)"; grep '^ok\|^skip' $L/install.log; } > target/release/native/linux.install.txt
}
files() { # checkout: everything of a release but the signatures, from what the other jobs of the run built and passed
  clone "$1" && run siblings siblings && cd $R/eider-lang || return 1
  run fetch sh -c 'sh scripts/previous.sh fetch && sh scripts/fetch-awslc.sh && sh scripts/vendor.sh fetch' || return 1
  mkdir -p target/green; cp $R/green/*.ok target/green/ || return 1
  export GREEN_BACKENDS="$BACKENDS"   # as in the jobs, or their records are for other inputs
  # the tests ran in the other jobs: this only collects their records, and stops at one that is missing (scripts/verify.sh)
  run recorded env GREEN_RECORDED=1 sh scripts/qualify.sh || return 1
  run ship sh scripts/ship.sh "$(cat VERSION)" --native=$R/native
}
case $1 in
seed | part | files)
  step=$1 from=$2 to=$3 here=$(cd "$(dirname "$0")" && pwd); shift 3; mkdir -p $L "$to"
  # (each step says that it failed: `set -e` does nothing in front of a `||`)
  ( base "$here/packages.txt" || exit 1
    # (`files` runs none of their tests, but which programs there are, and their versions, are part of what a record is for)
    case "$step $* " in "files "* | *" driver "* | *" core "* | *" package "*) sysroots "$here/sysroots.sh" || exit 1 ;; esac
    case "$step $* " in "files "* | *" memsafe "*) lean || exit 1 ;; esac
    case "$step $* " in "files "* | "part "*" tool-"*) packages $(cat "$here/packages-libraries.txt") && sh "$here/libtools.sh" /opt/libtools || exit 1 ;; esac
    touch /var/cache/libdnf5/kept ) > $L/base.log 2>&1 || { tail -n 40 $L/base.log; exit 1; }
  git config --system --add safe.directory '*'   # the checkout is another user's
  mkdir -p $R/green; find "$to" -name '*.ok' -exec cp {} $R/green/ \;
  [ $step != files ] || cp -r "$to" $R/native
  limits; say "$step: the machine is set up"; cp "$0" $R/job.sh; chown -R dev:dev $R
  tail -n +1 -f $L/STATUS & shown=$!   # each step as it ends: a job that hangs says where
  setpriv --reuid=dev --regid=dev --init-groups sh $R/job.sh as_dev $step "$from" "$@"; rc=$?
  sleep 1; kill $shown; [ ! -f $L/units.log ] || cat $L/units.log
  cp $R/eider-lang/target/green/*.ok "$to/" 2>/dev/null   # of what passed, whatever else failed
  for f in package install recorded ship; do [ ! -f $L/$f.log ] || cat $L/$f.log; done
  [ $rc = 0 ] || exit $rc
  if [ $step = files ]; then v=$(cat $R/eider-lang/VERSION); t=$R/eider-lang/target/release; mkdir "$to.release" && cp -r $t/assets/v$v "$to.release/assets" && cp $t/notes-$v.md "$to.release/notes.md" || exit 1; fi
  n=$R/eider-lang/target/release/native; [ $step != part ] || [ ! -d $n ] || cp -r $n "$to.package" || exit 1
  if [ $step = seed ]; then
    [ "$(cat $R/made)" = no ] || cp $R/seed.bundle "$to/"
    echo "made=$(cat $R/made)" | tee -a "${GITHUB_OUTPUT:-/dev/null}"
  fi ;;
as_dev) shift; env_; s=$1; shift; "$s" "$@" > $L/$s.log 2>&1 ;;
*) sed -n '2,/^[^#]/s/^# \{0,1\}//p' "$0"; exit 2 ;;
esac
