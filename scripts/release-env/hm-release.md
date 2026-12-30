# Making a release, start to finish

What to do, in order, for a release of Eider on every platform. The rules behind it (versions, qualification, signing) are in
[releases.md](../../docs/site/tooling/releases.md); this is the procedure, so that it is not in one person's head or on one machine.

| Platform | Built and tested on |
|---|---|
| Linux x86_64, and arm64 cross-built | a machine of its own: Fedora 44, made for each release with Harbormaster's `hm` |
| the bootstrap, for all of them | GitHub, in a container, by the workflow `seed.yml`: the first job of `release.yml` |
| Linux's qualification | GitHub, in containers of the same Fedora, by `linux.yml`: ten jobs of `release.yml` |
| macOS arm64, Windows x86_64 | GitHub, by the workflow `release.yml`: the packages (`scripts/release-native.sh`) and their qualification (`scripts/check-platform.sh`) |

**Why Fedora 44:** ThreadSanitizer does not work with Fedora 45's glibc ([README.md](README.md)). An ordinary
development machine is usually newer. No `hm`?
Any Fedora 44 machine or VM will do: copy `hm-guest.sh`, `packages.txt`, `sysroots.sh` and a bundle of the branch (`eider-lang.bundle`) to `/root` and
run `sh /root/hm-guest.sh start <step>` there; or use hatchd or podman ([README.md](README.md)).

You need: `hm` signed in (`hm login`, with the server in `HM_URL`), `gh` signed in with write access, and the owner to approve the
signing run. **No machine in this process holds the release key**; it is only in GitHub's environment `release`.

## 1. Version and changelogs

On a branch `release-<major>.<minor>` in eider-lang and in every sibling (`SIBLINGS` in `scripts/version.sh`):

```sh
sh scripts/version.sh bump minor        # or patch; writes eider-lang and the siblings next to it
sh scripts/version.sh check-siblings
```

Write the `## <version>` section of each `CHANGELOG.md`. Then, in this order, because each needs the one before:

1. Commit the libraries and tag them **locally** `v<version>`; push their branches, not the tags.
2. `sh scripts/vendor.sh json v<version>`, the same for `markdown` and `toml`: `vendor.lock` names those commits.
3. Update the committed `eider.lock` files: `packages/{doc,eider,pkg}`, eider-analyzer, eider-profiler and the shopping example's
   `server`, `shared` and `shared-wasm`. `eider-pkg update` reads tags from GitHub; to use the local ones, point git at the checkouts
   with `url.file:///<dir>/<repo>.insteadOf=https://github.com/eider-lang/<repo>.git` (`GIT_CONFIG_COUNT` and friends, for that command
   only) and an empty `EIDER_HOME`. `eider-pkg` itself has to be built with the new version.
4. Commit eider-lang.

## 2. The bootstrap and the compilers

Push the branch. That starts `release.yml`, and it begins with these:

1. **Bootstrap: seed compiler** builds the compiler from the seed and from the previous release (`seed/previous.txt`), and requires the
   same one from both. Usually there is nothing to commit. Only when the seed can't build these sources does the job make a new one, and
   **Bootstrap: commit a new seed** puts it on the branch, as one commit on top of yours. That job may write, runs nothing of the
   repository, and accepts only changes to the seed.
2. **Compiler**, for each system by itself (`system.yml`): built once, by the previous release's eiderc for that system. That system's
   package and tests wait for it and take it from GitHub's cache; a run with the same sources does not build it again.

If there was a new seed, `git pull --ff-only` before going on: everything after it is built from that commit.

## 3. The Linux machine

```sh
H="sh scripts/release-env/hm-release.sh"; M=eider-release-<version>
$H new $M          # makes and sets up the machine
$H status $M       # wait for "END setup exit=0" (it has every step: when it began, how it ended)
$H send $M         # this commit, and the siblings' branches from GitHub
```

Without GitHub, `$H run $M seed` is the bootstrap check of step 2 on this machine, and a new seed that it had to make is fetched with `$H get $M seed.bundle target/seed.bundle && git fetch target/seed.bundle HEAD && git merge --ff-only FETCH_HEAD`.

## 4. Tests

Push a `release-*` branch when the commit is meant to be released. Every system runs on GitHub's own machines, macOS on both
versions 15 and 27 (`macos-15` and `xcode-27`); one for Apple silicon can take a while to become free.

To try a change on one system only: `-f only=linux`, `macos` or `windows`.

**macOS and Windows** are qualified by the run of `release.yml` that the push started, fifteen jobs beside the two packages. All
must be green: `ship` refuses packages whose system isn't qualified for this commit. In a red job, look for the lines that begin with
`NEW` at the end of the step "Qualification". Fix the cause; a difference that is right there goes into `scripts/platform-known.txt`
with its reason, and a failure only with an open issue ([releases.md](../../docs/site/tooling/releases.md), "Qualification on macOS
and Windows"). After a failure that was the machine's: `gh run rerun <run> --failed`.

**Linux** is qualified by ten more jobs of that run. Each leaves a record of what it passed, for exact inputs and tool versions, and the
machine takes them in step 5. Only the siblings' own tests are the machine's, and they can run meanwhile:

```sh
$H run $M tools         # the crypto backends, and check-tools.sh: every sibling's own tests
$H log $M check-tools   # the end of any log that status names
```

Without GitHub, `$H run $M qualify` runs all of it here, in about half an hour.

If the machine stops by itself (`status` cannot reach it, `hm ls` says `exited`), `hm start $M` and run the step again; the build
cache, which such a stop damages, is set aside first. It has happened during the siblings' tests and `qualify`, for a reason not known yet.

One at a time: two together make timing-sensitive tests fail. A fix means a new commit, so `send` it again and repeat: the
packages are for one exact commit; what passed on unchanged inputs stays recorded. When a step fails, find out why before running it again; a skipped check counts as a failure
unless the owner accepts it (`--allow-skipped-legs`, `--pending`), and then the release says so.

## 5. Assemble it without publishing

```sh
gh run download <run of release.yml> -R eider-lang/eider-lang -D target/native   # the packages; qualification-<machine>-<group> and records-linux-<job>
$H native $M target/native   # also puts the Linux records where the machine looks for them
$H run $M qualify            # the record that lets the release say "qualified": minutes, for what is recorded is not run again
$H run $M ship <version> --native=/home/dev/run/native
```

This is `ship.sh --unsigned --dry-run`: every release test, then every file, and an install from them. The packages and the records
have to be of the same commit, which `release.sh` and `ship.sh` check; `QUALIFICATION.txt` then has the records of every system.

## 6. Publish

1. Fast-forward `main` to the release branch in eider-lang and the siblings, and push the siblings' `v<version>` tags.
2. Tag eider-lang, push the tag, and create the release as a **draft** with the files of step 5 (`target/release/assets/v<version>`):
   `publish.sh` prints both commands at the end of its dry run.
3. `gh workflow run sign-release.yml --repo eider-lang/eider-lang --ref main -f version=<version>`. It waits for the owner:
   **approving that run publishes the release.** Nobody else does it, and no script does it for them.

## 7. Afterwards

- Install the published release on each platform with `install.sh` and run a program (`scripts/test-install.sh`).
- eider-alloy tests against a released Eider, so its version is merged and released now (its own `scripts/release.sh`). Until then `version.sh check-siblings` takes the series before a new `.0`.
- `sh scripts/previous.sh pin <version>` and commit `seed/previous.txt`: from now on this release builds the compiler.
- Remove the machine: `hm rm -f <machine>`, only the one made in step 3. Delete the temporary branches.
