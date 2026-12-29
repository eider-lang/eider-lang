#!/bin/sh
# The part of hm-release.sh that runs INSIDE the release machine, as root; the steps run as the user `dev` in /home/dev/run.
#   setup                    packages, Lean, zig, the musl sysroots (as in Containerfile), PostgreSQL's podman
#   clone <branch> <commit>  eider-lang from the bundle that was sent, the siblings' <branch> from GitHub (main where there is none)
#   seed                     seed, recorded outputs and fixed point of this version; ends with a commit in seed.bundle
#   ci-seed <checkout> <directory>   setup and seed in one, in a fedora:44 container on GitHub (seed.yml): only when the seed of that
#                            checkout is not the one its sources make; seed.bundle goes to the directory
#   checks                   the crypto suite under the sanitizers, version.sh check, check-tools.sh (every sibling's tests)
#   san                      the safety suite, generated programs and the fuzzer under the sanitizers
#   qualify                  scripts/qualify.sh: the record that a release needs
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
base() { # what `seed` needs: the packages of the list given, the musl sysroots, the user
  set -e
  dnf -y -q --setopt=install_weak_deps=False install $(cat "$1") sudo
  mkdir -p /opt/musl-sysroot/usr /opt/musl-sysroot-aarch64 /var/tmp/a64
  ln -sfn /usr/x86_64-linux-musl/include /opt/musl-sysroot/usr/include; ln -sfn /usr/x86_64-linux-musl/lib64 /opt/musl-sysroot/usr/lib
  ln -sf qemu-aarch64-static /usr/bin/qemu-aarch64
  (cd /var/tmp/a64; dnf -y -q download --forcearch=aarch64 musl-devel musl-libc-static compiler-rt
   for f in *.rpm; do rpm2archive -n < "$f" | tar -x -C /opt/musl-sysroot-aarch64; done)
  rm -rf /var/tmp/a64
  id dev >/dev/null 2>&1 || useradd -m -u 10001 dev
  mkdir -p $R/h $R/src; chown -R dev:dev /home/dev
}
setup() {
  set -e
  base /root/packages.txt; dnf -y -q --setopt=install_weak_deps=False install podman
  [ -x /opt/lean/bin/lean ] || {
    fetch https://github.com/leanprover/lean4/releases/download/v4.36.0/lean-4.36.0-linux.tar.zst /var/tmp/lean.tar.zst 2b7ab1ed8b92d2e6abfaf41344823b510064dbc9c0260cac73eb496ab2dea6eb
    mkdir -p /opt/lean; tar --zstd -xf /var/tmp/lean.tar.zst -C /opt/lean --strip-components=1; }
  [ -x /opt/zig/zig ] || {
    fetch https://ziglang.org/download/0.13.0/zig-linux-x86_64-0.13.0.tar.xz /var/tmp/zig.tar.xz d45312e61ebcc48032b77bc4cf7fd6915c11fa16e4aad116b66c9468211230ea
    mkdir -p /opt/zig; tar -xJf /var/tmp/zig.tar.xz -C /opt/zig --strip-components=1; }
  rm -rf /var/tmp/*.tar.*
  clang --version | head -1; /opt/lean/bin/lean --version; /opt/zig/zig version; cbmc --version; podman --version
}
# ---- the steps that run as dev
env_() {
  export HOME=$R/h USER=dev EIDER_SIBLINGS=$R/src PATH=/usr/bin:/bin:/usr/sbin:/opt/lean/bin:/opt/zig
  export EIDER_SYSROOT=/opt/musl-sysroot EIDER_SYSROOT_AARCH64=/opt/musl-sysroot-aarch64 EIDER_CLANG_FETCH=1 ZIG=/opt/zig/zig VERIFY_JOBS=${VERIFY_JOBS:-4}
}
run() { # name command...: log/<name>.log, a line in STATUS; the command's status
  n=$1; shift; "$@" > "$L/$n.log" 2>&1; rc=$?
  say "  $n exit=$rc fails=$(grep -a -c '^ *FAIL' "$L/$n.log") skips=$(grep -a -c '^ *skip' "$L/$n.log") $(tail -n 1 "$L/$n.log" | cut -c1-120)"; return $rc
}
clone() { # branch commit
  mkdir -p $R/src; cd $R || return 1
  rm -rf eider-lang src/*; git clone -q $R/eider-lang.bundle eider-lang || return 1
  (cd eider-lang && git remote set-url origin https://github.com/eider-lang/eider-lang.git && git -c advice.detachedHead=false checkout -q -B "$1" "$2" && git fetch -q origin main) || return 1
  sib=$(sed -n 's/^SIBLINGS="\(.*\)"/\1/p' eider-lang/scripts/version.sh); [ -n "$sib" ] || { echo "no SIBLINGS in version.sh"; return 1; }
  for r in $sib; do
    git clone -q --branch "$1" https://github.com/eider-lang/$r.git src/$r 2>/dev/null || git clone -q https://github.com/eider-lang/$r.git src/$r || { echo "cannot clone $r"; return 1; }
    echo "$r $(cat src/$r/VERSION) $(git -C src/$r log -1 --format=%h) $(git -C src/$r branch --show-current)"
  done
  (cd src/tree-sitter-eider && npm install --no-audit --no-fund) || return 1
  cd eider-lang && git config user.name klxdev && git config user.email 7481925+klxdev@users.noreply.github.com
  sh scripts/fetch-awslc.sh && sh scripts/vendor.sh fetch
}
minor_bump() { # the committed seed refuses a tree that needs a newer minor version (E0811): seed/README.md
  o=target/selfhost; mkdir -p $o
  cc -O2 -o $o/wasm2c seed/wasm2c.c && $o/wasm2c seed/eiderc.wasm -o $o/stage0.c && cc -std=c11 -O1 -w -pthread -o $o/stage0 $o/stage0.c core/eider_core.c || return 1
  t="core/eider.toml std/eider.toml compiler/eider.toml"
  for f in $t; do cp $f $f.keep; sed -i '/^eider = /d' $f; done
  EIDER_ROOT=$PWD EIDER_CACHE=off $o/stage0 build compiler/main.ei -o $o/bump; rc=$?
  for f in $t; do mv $f.keep $f; done; [ $rc = 0 ] || return 1
  EIDER_ROOT=$PWD EIDER_CACHE=off $o/bump build --wasm-core compiler/main.ei -o seed/eiderc.wasm
}
seed() {
  cd $R/eider-lang || return 1; v=$(cat VERSION)
  for b in awslc boringssl awslc-fips libressl; do run crypto-$b sh scripts/crypto-build.sh $b || return 1; done
  # the version that the committed seed was made for, against this one
  old=$(git show origin/main:VERSION); [ "${old%.*}" = "${v%.*}" ] || run minor-bump minor_bump || return 1
  run seed-1 sh scripts/selfhost.sh --seed    # its test leg fails until the recorded outputs name this version
  run bless env BLESS=1 EIDERC=$PWD/target/selfhost/stage2 sh scripts/test-compiler.sh || return 1
  run seed-2 sh scripts/selfhost.sh --seed || return 1
  run from-seed sh scripts/selfhost.sh --from-seed || return 1
  git add -A seed tests compiler/tests && git commit -qm "Seed and recorded outputs for $v" || return 1
  [ -z "$(git status --porcelain)" ] || { git status --short; return 1; }
  git bundle create -q $R/seed.bundle HEAD~1..HEAD && git log -1 --stat --format=%H
}
ci_seed() { # checkout: as dev, in $R/eider-lang
  cd $R || return 1
  git clone -q "$1" eider-lang && cd eider-lang || return 1
  git remote set-url origin https://github.com/eider-lang/eider-lang.git && git fetch -q origin main || return 1
  git config user.name klxdev && git config user.email 7481925+klxdev@users.noreply.github.com
  run sources sh -c 'sh scripts/fetch-awslc.sh && sh scripts/vendor.sh fetch' || return 1
  if run is-current sh scripts/selfhost.sh --from-seed && grep -q 'byte for byte.*ok' $L/is-current.log; then echo no > $R/made; return 0; fi
  seed && echo yes > $R/made
}
prepare() { # the crypto backends and the compiler of a tree whose seed is committed
  cd $R/eider-lang || return 1
  for b in awslc boringssl awslc-fips libressl; do run crypto-$b sh scripts/crypto-build.sh $b || return 1; done
  run from-seed sh scripts/selfhost.sh --from-seed
}
checks() {
  cd $R/eider-lang || return 1; bad=0
  run crypto-san sh tests/crypto/run.sh --san || bad=1
  run version sh scripts/version.sh check || bad=1
  run tools sh scripts/check-tools.sh || bad=1
  return $bad
}
san() {
  cd $R/eider-lang || return 1; E=$PWD/target/selfhost/stage2; [ -x $E ] || run stages sh scripts/selfhost.sh || return 1; T=$(mktemp -d)
  run safety sh tests/safety/run.sh $E > /dev/null; echo "safety $?" > $T/r.safety
  s9() { # the copy-elision programs under one sanitizer
    fl="-Werror -O2 -fsanitize=$1 -DEI_RT_CHECK_INVARIANTS"; [ $1 = undefined ] && fl="$fl -fsanitize-undefined-trap-on-error"; bad=0
    for f in tests/safety/run/s9_*.ei compiler/tests/ir/lend.ei; do
      ASAN_OPTIONS=detect_leaks=0 EIDER_CACHE=off EIDER_CFLAGS="$fl" $E run $f > $T/o.$1 2>&1
      if [ -f ${f%.ei}.out ]; then cmp -s $T/o.$1 ${f%.ei}.out || { bad=1; echo "FAIL $1 $f"; head -5 $T/o.$1; }
      elif grep -q "Sanitizer\|runtime error:" $T/o.$1; then bad=1; echo "FAIL $1 $f"; fi
    done; echo "s9-$1 $bad" > $T/r.s9-$1
  }
  gen() { # 200 generated programs
    bad=0; mkdir -p $T/d$1; $E build tests/safety/diff/$1.ei -o $T/$1 || bad=1
    for i in $(seq 1 200); do $T/$1 $i 16 > $T/d$1/p.ei
      EIDER_CACHE=off EIDER_CFLAGS="-O2 -fsanitize=address,undefined -fno-sanitize-recover=undefined -DEI_RT_CHECK_INVARIANTS" $E run $T/d$1/p.ei > $T/po$1 2>&1
      grep -qx done $T/po$1 || { bad=1; echo "FAIL $1 seed $i"; tail -3 $T/po$1; }; done; echo "$1 $bad" > $T/r.$1
  }
  s9 address & s9 undefined & s9 thread & gen gen4 & gen gen5 &
  (run fuzz env SAN=1 SEED=1 EIDERC=$E sh scripts/fuzz-check.sh 1000; echo "fuzz $?" > $T/r.fuzz) & wait
  cat $T/r.*; [ "$(cat $T/r.* | wc -l)" = 7 ] && ! grep -qv ' 0$' $T/r.*
}
qualify() { # with every crypto backend: one that isn't built is a skipped check
  cd $R/eider-lang || return 1
  for b in awslc boringssl awslc-fips libressl; do run crypto-$b sh scripts/crypto-build.sh $b || return 1; done
  sh scripts/qualify.sh
}
ship() { v=$1; shift; cd $R/eider-lang && sh scripts/ship.sh "$v" --unsigned --dry-run "$@"; }
case $1 in
start) shift; mkdir -p $L; setsid nohup sh /root/hm-guest.sh root "$@" > /dev/null 2>&1 < /dev/null & sleep 1; echo "started: $*" ;;
status) cat $L/STATUS 2>/dev/null; echo "-- running: $(pgrep -af 'hm-guest.sh as_dev|hm-guest.sh root' | sed 's/.*hm-guest.sh [a-z_]* //' | sort -u | tr '\n' ' ')"; df -h /home | tail -n 1; cat /proc/loadavg ;;
root) # as root: the settings, then the step
  shift; limits; b=$(cat /proc/sys/kernel/random/boot_id); mkdir -p $R
  # The machine can stop in the middle of a step. What was being written then is empty or cut, and a build cache with such files
  # gives link errors that look like bugs: after a restart the steps begin with a new one.
  # (eiderc's, and Zig's: an empty object in that one was an undefined symbol in tests/core for aarch64)
  if [ -f $R/boot ] && [ "$(cat $R/boot)" != "$b" ] && [ -d $R/h/.cache ]; then
    mkdir -p "$R/cache-before-$b"
    for c in eider zig; do [ ! -d $R/h/.cache/$c ] || mv $R/h/.cache/$c "$R/cache-before-$b/"; done
    say "the machine was restarted: the build caches are set aside in cache-before-$b"
  fi
  echo "$b" > $R/boot; say "START $*"
  if [ "$1" = setup ]; then (setup) > $L/setup.log 2>&1; rc=$?; say "END setup exit=$rc"; exit $rc; fi
  cp /root/hm-guest.sh $R/hm-guest.sh; [ "$1" != clone ] || cp /root/eider-lang.bundle $R/; chown dev:dev $R $R/hm-guest.sh $R/*.bundle 2>/dev/null; chown -R dev:dev $L
  # setpriv, not runuser: runuser's PAM resets the limits
  setpriv --reuid=dev --regid=dev --init-groups sh $R/hm-guest.sh as_dev "$@"; rc=$?; say "END $* exit=$rc"; exit $rc ;;
ci-seed) # as root in the container
  mkdir -p $L "$3"; (base "$(dirname "$0")/packages.txt") > $L/base.log 2>&1 || { tail -n 40 $L/base.log; exit 1; }
  git config --system --add safe.directory '*'   # the checkout is another user's
  limits; cp "$0" $R/hm-guest.sh; chown -R dev:dev $R
  setpriv --reuid=dev --regid=dev --init-groups sh $R/hm-guest.sh as_dev ci_seed "$2"; rc=$?
  cat $L/STATUS; [ $rc = 0 ] || exit $rc
  [ "$(cat $R/made)" = no ] || cp $R/seed.bundle "$3/"
  echo "made=$(cat $R/made)" | tee -a "${GITHUB_OUTPUT:-/dev/null}" ;;
as_dev) shift; env_; s=$1; shift; "$s" "$@" > $L/$s.log 2>&1 ;;
*) sed -n '2,/^[^#]/s/^# \{0,1\}//p' "$0"; exit 2 ;;
esac
