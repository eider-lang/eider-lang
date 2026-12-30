#!/bin/sh
# The part of hm-release.sh that runs INSIDE the release machine, as root; the steps run as the user `dev` in /home/dev/run.
#   setup                    packages, Lean, the C libraries for cross builds (sysroots.sh), clang, PostgreSQL
#   clone <branch> <commit>  eider-lang from the bundle that was sent, the siblings' <branch> from GitHub (main where there is none)
#   seed                     the fixed point from the seed; only when the seed can't build these sources any more,
#                            a new one, as a commit in seed.bundle
#   ci-seed <checkout> <directory>   setup and seed in one, in a fedora:44 container on GitHub (seed.yml); a new seed.bundle and the
#                            record of what passed go to the directory
#   ci-part <checkout> <directory> <unit>...   setup and `qualify.sh part` in one, in such a container (linux.yml); the records go to
#                            the directory, and those that are there already count
#   ci-ship <checkout> <directory>   setup and `ship` in one, in such a container (linux.yml): the directory has what the run's other jobs
#                            made; the release's files go to <directory>.release/assets, its notes to <directory>.release/notes.md
#   tools                    the crypto backends, and check-tools.sh: every sibling's tests, the one share of the tests GitHub doesn't have
#   qualify                  scripts/qualify.sh: the record that a release needs. What GitHub's jobs passed (`native`) is not run again
#   records                  take the records in native/ (hm-release.sh native) into target/green
#   ship <version> [--native=<directory>]   scripts/ship.sh --unsigned --dry-run: every leg and the assets, publishing nothing
# Every step writes log/<step>.log and a line in log/STATUS; `start <step>` runs one detached, `status` reads them.
R=/home/dev/run; L=$R/log
say() { echo "$(date -u +%H:%M:%S) $*" >> $L/STATUS; }
limits() {
  # /proc and not sysctl: a fresh machine has no sysctl. Why each one: vm-job.sh. They are gone after a restart of the machine.
  echo 1048576 > /proc/sys/vm/max_map_count; echo 4194304 > /proc/sys/kernel/pid_max
  echo 1000000 > /proc/sys/kernel/threads-max; echo 1 > /proc/sys/vm/overcommit_memory
  ip link set lo up 2>/dev/null; ulimit -n 1048576; ulimit -u 1000000
}
fetch() { curl -fsSL --retry 3 -o "$2" "$1" && echo "$3  $2" | sha256sum -c -; }   # url file sha256
base() { # what `seed` needs: the packages of the list given, the user
  set -e
  dnf -y -q --setopt=install_weak_deps=False install $(cat "$1") sudo
  id dev >/dev/null 2>&1 || useradd -m -u 10001 dev
  mkdir -p $R/h $R/src; chown -R dev:dev /home/dev
}
sysroots() { sh "$1" /opt/sysroots; ln -sf qemu-aarch64-static /usr/bin/qemu-aarch64; }
lean() {
  [ -x /opt/lean/bin/lean ] || {
    fetch https://github.com/leanprover/lean4/releases/download/v4.36.0/lean-4.36.0-linux.tar.zst /var/tmp/lean.tar.zst 2b7ab1ed8b92d2e6abfaf41344823b510064dbc9c0260cac73eb496ab2dea6eb
    mkdir -p /opt/lean; tar --zstd -xf /var/tmp/lean.tar.zst -C /opt/lean --strip-components=1; }
  rm -rf /var/tmp/*.tar.*
}
setup() {
  set -e
  base /root/packages.txt
  sysroots /root/sysroots.sh; lean
  clang --version | head -1; /opt/lean/bin/lean --version; ld.lld --version; cbmc --version; postgres --version
}
# ---- the steps that run as dev
env_() {
  export HOME=$R/h USER=dev EIDER_SIBLINGS=$R/src PATH=/usr/bin:/bin:/usr/sbin:/opt/lean/bin
  export EIDER_SYSROOT=/opt/sysroots/x86_64-linux-musl EIDER_SYSROOT_AARCH64=/opt/sysroots/aarch64-linux-musl EIDER_GLIBC_SYSROOT_AARCH64=/opt/sysroots/aarch64-linux-gnu
  export EIDER_TEST_CACHE=$R/test-cache   # outside the checkout: it stays when a new commit is sent (scripts/test-cache.sh)
  export EIDER_CLANG_FETCH=1 VERIFY_JOBS=${VERIFY_JOBS:-4}
}
run() { # name command...: log/<name>.log, a line in STATUS; the command's status
  n=$1; shift; "$@" > "$L/$n.log" 2>&1; rc=$?
  say "  $n exit=$rc fails=$(grep -a -c '^ *FAIL' "$L/$n.log") skips=$(grep -a -c '^ *skip' "$L/$n.log") $(tail -n 1 "$L/$n.log" | cut -c1-120)"; return $rc
}
siblings() { # the repositories that are released together, to src/: the branch of the version's series (0.12), or main where there is none
  s=$(sed 's/\.[0-9]*$//' $R/eider-lang/VERSION); cd $R || return 1
  sib=$(sed -n 's/^SIBLINGS="\(.*\)"/\1/p' eider-lang/scripts/version.sh); [ -n "$sib" ] || { echo "no SIBLINGS in version.sh"; return 1; }
  for r in $sib; do
    git clone -q --branch "$s" https://github.com/eider-lang/$r.git src/$r 2>/dev/null || git clone -q https://github.com/eider-lang/$r.git src/$r || { echo "cannot clone $r"; return 1; }
    echo "$r $(cat src/$r/VERSION) $(git -C src/$r log -1 --format=%h) $(git -C src/$r branch --show-current)"
  done
  (cd src/tree-sitter-eider && npm install --no-audit --no-fund)
}
clone() { # branch commit
  mkdir -p $R/src; cd $R || return 1
  # what passed stays known: a record is for its inputs, not for a checkout (scripts/green.sh)
  rm -rf green; [ ! -d eider-lang/target/green ] || mv eider-lang/target/green green
  rm -rf eider-lang src/*; git clone -q $R/eider-lang.bundle eider-lang || return 1
  (cd eider-lang && git remote set-url origin https://github.com/eider-lang/eider-lang.git && git -c advice.detachedHead=false checkout -q -B "$1" "$2" && git fetch -q origin main) || return 1
  siblings || return 1
  [ ! -d green ] || { mkdir -p eider-lang/target && mv green eider-lang/target/green; }
  cd eider-lang && git config user.name klxdev && git config user.email 7481925+klxdev@users.noreply.github.com
  sh scripts/fetch-awslc.sh && sh scripts/vendor.sh fetch && sh scripts/previous.sh fetch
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
seed() {
  cd $R/eider-lang || return 1
  run from-seed sh scripts/selfhost.sh --from-seed && return 0
  seed_too_old && new_seed
}
ci_clone() { # checkout: as dev, to $R/eider-lang
  cd $R && git clone -q "$1" eider-lang && cd eider-lang && git remote set-url origin https://github.com/eider-lang/eider-lang.git && git fetch -q origin main
}
ci_seed() { # checkout
  ci_clone "$1" || return 1
  git config user.name klxdev && git config user.email 7481925+klxdev@users.noreply.github.com
  run previous sh scripts/previous.sh fetch || return 1
  if run from-seed sh scripts/selfhost.sh --from-seed; then echo no > $R/made; return 0; fi
  seed_too_old && new_seed && echo yes > $R/made
}
BACKENDS="awslc awslc-fips boringssl libressl"
backends() { for b in $BACKENDS; do run crypto-$b sh scripts/crypto-build.sh $b || return 1; done; }
ci_part() { # checkout unit...: which of the setup a unit needs is in ci-part below
  ci_clone "$1" || return 1; shift
  # the records of the runs before, kept with the compile cache: what passed with the same inputs is not run again (scripts/green.sh)
  export EIDER_GREEN_DIR=$EIDER_TEST_CACHE/green; mkdir -p $EIDER_GREEN_DIR
  cp $R/green/*.ok $EIDER_GREEN_DIR/ 2>/dev/null; touch $R/began
  # the crypto backends take minutes to build: only when a unit that links them must run
  export GREEN_BACKENDS="$BACKENDS" VERIFY_SCOPE=qualify EIDER_SANITIZERS=1; b=   # (as qualify.sh sets them)
  case " $* " in *" tool-"*) run siblings siblings && cd $R/eider-lang || return 1 ;; esac
  for u in "$@"; do case $u in crypto | eider | pkg | tool-*) sh scripts/green.sh show "$(sh scripts/green.sh key $u)" > /dev/null || b=1 ;; esac; done
  run previous sh scripts/previous.sh fetch || return 1
  [ -z "$b" ] || { run awslc sh scripts/fetch-awslc.sh && backends; } || return 1
  run part sh scripts/qualify.sh part "$@"; rc=$?
  mkdir -p target/green; find $EIDER_GREEN_DIR -name '*.ok' -newer $R/began -exec cp {} target/green/ \;   # those this run made or used
  find $EIDER_GREEN_DIR -type f -mtime +30 -exec rm {} \;
  return $rc
}
ci_ship() { # checkout: everything of a release but the signatures, from what the other jobs of the run built and passed
  ci_clone "$1" && run siblings siblings && cd $R/eider-lang || return 1
  run fetch sh -c 'sh scripts/previous.sh fetch && sh scripts/fetch-awslc.sh && sh scripts/vendor.sh fetch' || return 1
  mkdir -p target/green; cp $R/green/*.ok target/green/ || return 1
  export GREEN_BACKENDS="$BACKENDS"   # as in the jobs, or their records are for other inputs
  run ship sh scripts/ship.sh "$(cat VERSION)" --unsigned --dry-run --native=$R/native
}
tools() { cd $R/eider-lang && backends && run check-tools sh scripts/check-tools.sh; }
records() { [ -d $R/native ] || return 0; mkdir -p $R/eider-lang/target/green; find $R/native -name '*.ok' -exec cp {} $R/eider-lang/target/green/ \;; ls $R/eider-lang/target/green | grep -c 'ok$'; }
qualify() { # with every crypto backend: one that isn't built is a skipped check
  cd $R/eider-lang && backends && sh scripts/qualify.sh
}
ship() { v=$1; shift; cd $R/eider-lang && sh scripts/ship.sh "$v" --unsigned --dry-run "$@"; }
case $1 in
start) shift; mkdir -p $L; setsid nohup sh /root/hm-guest.sh root "$@" > /dev/null 2>&1 < /dev/null & sleep 1; echo "started: $*" ;;
status) cat $L/STATUS 2>/dev/null; echo "-- running: $(pgrep -af 'hm-guest.sh as_dev|hm-guest.sh root' | sed 's/.*hm-guest.sh [a-z_]* //' | sort -u | tr '\n' ' ')"; df -h /home | tail -n 1; cat /proc/loadavg ;;
root) # as root: the settings, then the step
  shift; limits; b=$(cat /proc/sys/kernel/random/boot_id); mkdir -p $R
  # The machine can stop in the middle of a step. What was being written then is empty or cut, and a build cache with such files
  # gives link errors that look like bugs: after a restart the steps begin with a new one.
  if [ -f $R/boot ] && [ "$(cat $R/boot)" != "$b" ] && [ -d $R/h/.cache ]; then
    mkdir -p "$R/cache-before-$b"
    [ ! -d $R/h/.cache/eider ] || mv $R/h/.cache/eider "$R/cache-before-$b/"
    [ ! -d $R/test-cache ] || mv $R/test-cache "$R/cache-before-$b/"
    say "the machine was restarted: the build caches are set aside in cache-before-$b"
  fi
  echo "$b" > $R/boot; say "START $*"
  if [ "$1" = setup ]; then (setup) > $L/setup.log 2>&1; rc=$?; say "END setup exit=$rc"; exit $rc; fi
  cp /root/hm-guest.sh $R/hm-guest.sh; [ "$1" != clone ] || cp /root/eider-lang.bundle $R/; chown dev:dev $R $R/hm-guest.sh $R/*.bundle 2>/dev/null; chown -R dev:dev $L
  # setpriv, not runuser: runuser's PAM resets the limits
  setpriv --reuid=dev --regid=dev --init-groups sh $R/hm-guest.sh as_dev "$@"; rc=$?; say "END $* exit=$rc"; exit $rc ;;
ci-seed | ci-part | ci-ship) # as root in the container
  step=$1 from=$2 to=$3 here=$(cd "$(dirname "$0")" && pwd); shift 3; mkdir -p $L "$to"
  ( base "$here/packages.txt"
    # (ci-ship runs none of their tests, but their versions are part of what a record is for)
    case "$step $* " in "ci-ship "* | *" driver "* | *" core "*) sysroots "$here/sysroots.sh" ;; esac
    case "$step $* " in "ci-ship "* | *" memsafe "*) lean ;; esac ) > $L/base.log 2>&1 || { tail -n 40 $L/base.log; exit 1; }
  git config --system --add safe.directory '*'   # the checkout is another user's
  mkdir -p $R/green; find "$to" -name '*.ok' -exec cp {} $R/green/ \;
  [ $step != ci-ship ] || cp -r "$to" $R/native
  limits; cp "$0" $R/hm-guest.sh; chown -R dev:dev $R
  setpriv --reuid=dev --regid=dev --init-groups sh $R/hm-guest.sh as_dev $(echo $step | tr - _) "$from" "$@"; rc=$?
  cat $L/STATUS; [ ! -f $L/part.log ] || cat $L/part.log
  cp $R/eider-lang/target/green/*.ok "$to/" 2>/dev/null   # of what passed, whatever else failed
  [ ! -f $L/ship.log ] || cat $L/ship.log
  [ $rc = 0 ] || exit $rc
  if [ $step = ci-ship ]; then v=$(cat $R/eider-lang/VERSION); t=$R/eider-lang/target/release; mkdir "$to.release" && cp -r $t/assets/v$v "$to.release/assets" && cp $t/notes-$v.md "$to.release/notes.md" || exit 1; fi
  if [ $step = ci-seed ]; then
    [ "$(cat $R/made)" = no ] || cp $R/seed.bundle "$to/"
    echo "made=$(cat $R/made)" | tee -a "${GITHUB_OUTPUT:-/dev/null}"
  fi ;;
as_dev) shift; env_; s=$1; shift; "$s" "$@" > $L/$s.log 2>&1 ;;
*) sed -n '2,/^[^#]/s/^# \{0,1\}//p' "$0"; exit 2 ;;
esac
