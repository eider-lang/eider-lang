# Versions and releases

This page is for people who work on Eider or make its releases. To install or update Eider, see [The eider command](eider.md); what an
upgrade can break, and how a package says which Eider it needs, is in [Upgrading Eider](compatibility.md).

Eider has one version number, for the language and everything that ships with it. It lives
in `VERSION` at the root of eider-lang, as `MAJOR.MINOR.PATCH` (`0.1.0`).

## The rule

Every tool shipped with Eider has the language's MAJOR.MINOR, and they are released
together. Each tool has its own PATCH, so a tool can get a fix between releases without
the others changing.

Eider follows semantic versioning before 1.0: while MAJOR is 0, a MINOR release may break
compatibility (a language change, a std API change, a new compiler error for code that
compiled), and a PATCH release doesn't. So `0.1.x` tools work with every `0.1.y` toolchain,
and a `0.2` toolchain needs `0.2` tools.

| Component | Repository | Version | `--version` prints |
|---|---|---|---|
| the language, the compiler `eiderc` | eider-lang | `VERSION` | `eiderc 0.1.0` |
| core and std | eider-lang | `VERSION` | (programs: `import core.version`) |
| `eider-pkg`, the package manager | eider-lang (`packages/pkg`) | `VERSION` | `eider-pkg 0.1.0` |
| `eider-doc`, the docs generator | eider-lang (`packages/doc`) | `VERSION` | `eider-doc 0.1.0` |
| `eider`, the command ([eider](eider.md)) | eider-lang (`packages/eider`) | `VERSION` | `eider 0.1.0` |
| the language server | eider-lsp | its `VERSION` | `eider-lsp 0.1.0 (eider 0.1.0)` |
| the tree-sitter grammar | tree-sitter-eider | its `VERSION` | (no binary) |
| the profiler | eider-profiler | its `VERSION` | `eider-profiler 0.1.0` |

Library packages keep their own `version` in their `eider.toml`, and eider-pkg selects them
by that version. The libraries and frameworks in repositories of their own (eider-toml,
eider-json, eider-markdown, eider-logging, eider-command, eider-http, eider-rpc, eider-openapi, eider-compression, eider-tls, eider-postgres, eider-sql, eider-tracing, eider-kv, eider-auth, eider-template, eider-smithy, eider-aws) and the example service
(eider-example-shopping-service) follow the tools' rule
until 1.0: their MAJOR.MINOR is the toolchain's, their PATCH their own, so `scripts/version.sh
check-siblings` and `bump` treat them as siblings. A package you write needs only
`eider = "<MAJOR.MINOR>"`.

## The version in code

The compiler reads no file to know its version: `core/version.ei` is the Eider copy of
`VERSION`, compiled into eiderc, eider-pkg and eider-doc. A version bump is therefore an ordinary
source change. The seed (`seed/eiderc.wasm`) keeps the version of the sources it was made from.

Programs can use it too:

```eider
import core.version

fn main() uses io {
    print(version.VERSION)
    print(version.SERIES)
}
```

```output
0.13.1
0.13
```

`version.MAJOR`, `version.MINOR` and `version.PATCH` are the numbers.

## Packages say which toolchain they need

A package's `eider.toml` can say which toolchain it needs:

```toml
[package]
name = "warehouse"
version = "1.4.2"   # the package's own version
eider = "0.13"       # the toolchain it needs: exactly 0.13.x
```

| Form | Accepts |
|---|---|
| `eider = "0.13"` | exactly 0.13.x |
| `eider = ">=0.10"` | 0.10 and every later toolchain |
| `eider = ">=0.10, <0.12"` | from 0.10 up to, not including, 0.12 |
| `eider = ">=0.10.3"` | 0.10.3 and every later toolchain (a floor that names a patch) |
| `eider = ">=0.10.3, <0.12"` | from 0.10.3 up to, not including, 0.12 |

The plain form is one MAJOR.MINOR because a MINOR release may break compatibility before
1.0. A floor (`>=`) is for a package that should keep building as the toolchain moves: it
needs no edit and no new release when a MINOR arrives that does not break it. It is a claim
about toolchains not yet released, so when such a package fails to compile on a newer
toolchain the first error says that the package declares `>=X.Y` and names the toolchain. A
ceiling (`<A.B`) limits the claim to the releases the package was checked on. There are no
other operators.

A floor may name a patch (`>=X.Y.Z`), for a package that needs what a patch release added:
the toolchain's full version is then compared with it, so `">=0.10.3"` refuses 0.10.2 and
accepts 0.10.3, 0.10.4 and every later series. Only a floor may: the plain form is always
one MAJOR.MINOR (`"0.10.3"` is an error) and a ceiling is always `<A.B`. Toolchains 0.10.2
and older do not know the form and refuse it with E0811 ("not a toolchain version or
range"): still an error at the manifest line, which names the value.

The compiler checks the field on every build. A package whose `eider` does not accept the
running toolchain is error E0811:

```text
error[E0811]: package `newer` needs Eider 9.9 (`eider = "9.9"` in <dir>/lib/newer/eider.toml), but this toolchain is 0.13
  --> e0811_toolchain_series.ei:3:1
  |
3 | import lib.newer.newer
  | ^
  help: build it with an Eider 9.9.x toolchain, or port it to 0.13 and set `eider = "0.13"` in <dir>/lib/newer/eider.toml
```

`eider-pkg init` writes the field (the plain form, for the toolchain that ran it), and
eider-pkg checks its form (`"0.1"`, `">=0.1"` or `">=0.1, <0.3"`, the floor with or without
a patch; not `"0.1.0"`). `eider`
runs the newest installed toolchain the field accepts ([eider](eider.md)).
A package without it isn't checked. Every eider.toml in eider-lang has it, and so do the
sibling tools' manifests.

## Checking the versions

```sh
scripts/version.sh                   # every component's version
scripts/version.sh check             # this checkout's copies of VERSION agree
scripts/version.sh check-siblings    # each sibling's VERSION has this MAJOR.MINOR
```

`scripts/verify.sh` runs both. `check` holds these equal to `VERSION`: the constants in
`core/version.ei`; `version` in the eider.toml of core, std, compiler, packages/pkg and
packages/doc; and `eider` (the MAJOR.MINOR, or a range that accepts it) in the eider.toml of core, std, compiler,
packages/* and examples/*. `check-siblings` is part of the tools leg
(`scripts/check-tools.sh`): it reads eider-lsp's, tree-sitter-eider's and
eider-profiler's `VERSION` (from `EIDER_LSP`, `TREE_SITTER_EIDER`, `EIDER_PROFILER`,
default `../<name>` next to the checkout), fails when one has another MAJOR.MINOR, runs the
sibling's own `scripts/version.sh check` when it has one, and reports each component's
version on one line:

```text
ok   versions: eider-lang 0.1.0, eider-lsp 0.1.0, tree-sitter-eider 0.1.0, eider-profiler 0.1.0 (same MAJOR.MINOR)
```

A sibling that isn't there is named as absent, not failed.

## Bumping

```sh
scripts/version.sh bump minor                    # 0.1.3 -> 0.2.0, every component
scripts/version.sh bump major                    # 0.4.1 -> 1.0.0, every component
scripts/version.sh bump patch                    # eider-lang only: 0.1.0 -> 0.1.1
scripts/version.sh bump patch eider-lsp     # one sibling only
```

A MINOR or MAJOR bump moves every component to the new MAJOR.MINOR with PATCH 0, and
rewrites every `eider = "<old MAJOR.MINOR>"` in eider-lang and the siblings (a range is left
as written; `check` and `check-siblings` fail on a ceiling the new MAJOR.MINOR has reached). A PATCH bump
moves one component. The script writes `VERSION` and its copies (in a sibling, through the
sibling's `scripts/version.sh sync`) and commits nothing; it prints what comes next:

```sh
sh scripts/selfhost.sh --from-seed     # the previous release and the seed still build the compiler, the same one
```

then a section for the new version in each bumped repository's `CHANGELOG.md`, and a commit
in each.

A bump does the rest of the release prep itself (#205), in eider-lang and in every sibling
found:

- a sibling's own version: each `[package]` `version` that was its old `VERSION` in its
  eider.toml files, whether or not it has a `scripts/version.sh` (eider-profiler has none; the
  cli package of eider-rpc and of eider-openapi follow their repository);
- on a minor or major bump, the dependency pins: every `[deps.*]` table whose `git` is a
  sibling's repository (`eider-json`, `eider-http`, ...) gets that sibling's new `version`, in
  the siblings and the shopping example. A pin is a minimum version (eider-pkg), so a patch
  bump rewrites none;
- the series and version text: `eider = "<series>"` (also inside a quoted string of a test
  script), `this toolchain is <series>`, `port it to <series>`, `eider toolchain install
  <series>`, the `"toolchain"` of the `eiderc doc` goldens, the language server's session goldens
  (`serverInfo`), `eider add ... --version` lines for the libraries and the version/series
  output block of this page. Changelogs, `docs/decisions.md`, `docs/compiler.md`, the research
  and design notes and the seed are history and stay as they are.

It fails (exit 1, every place named) where it cannot finish: a sibling with no valid
`VERSION`, one whose own `version` line was not that `VERSION`, or text of the old series that
remains. `check` also fails while `vendor.lock` pins a release of another series. The commands
that need a commit come last, in the order to run them: a commit per
repository, `git tag` and `git push` for the libraries and the shopping example (the
tools' tags are printed by `release.sh`), `scripts/vendor.sh` for eider-toml, eider-json and
eider-markdown at their new commits, and `eider-pkg update` in each directory with an
`eider.lock`, whose pins name the new tags. Prose that names a released version ("built with
the published toolchain 0.7.0") is not rewritten.

A library's new tag gets its record in the registry (`python3 registry.py add <address> <version>` in a checkout of
[eider-lang/registry](https://github.com/eider-lang/registry)). Until then `eider add <name>` takes the version before it.

## Release branches

Each MAJOR.MINOR has a branch of that name, `0.13`, in eider-lang and in every repository that is released with it (`SIBLINGS` in
`scripts/version.sh`). Each feature or fix is pushed there by itself, and tested. `main` has the
code of the last release: merging the branch into it starts the next one ([Releasing](#releasing)).

A new MINOR starts as a new branch from the newest one, while that one still gets features and releases. What is new on the older branch is
merged into the newer one often, never the other way round.

| Branch | What it gets |
|---|---|
| the next MINOR, not released yet | everything, breaking changes too |
| the current one | features and fixes; when the next MINOR is out, only security fixes |
| the ones before | nothing |

A security fix for the series before the current one is released in this order, so that upgrading never loses a fix:

1. Push the fix to the older branch (`0.12`) with a new patch version, and merge that branch into the current one (`0.13`).
2. Release the current series, as always.
3. Run the workflow "Publish release" by hand from `main` with the older version (`0.12.10`). With `dry_run` it only tries.

`scripts/series.sh` checks this, for eider-lang and for each library: a release of the current series is refused while the older branch has a
commit that it lacks, and a release of an older series while the newest release lacks it. The older version is not GitHub's "latest", so
installers and the website stay on the newest one; `eider update` in a project on 0.12 finds it. A library that has no branch for the older
series is tested as it was last released for it.

## Releasing

Everything is built, tested, signed and published on GitHub's machines. No other machine is part of it, and none holds the release key.

1. **Prepare.** On the release branch, `VERSION` is the version to come (`scripts/version.sh bump patch` right after a release, or
   `bump minor` on a new branch) and `CHANGELOG.md` has its `## <version>` section, in eider-lang and in each sibling that changed. When
   the libraries that eider-lang vendors moved, `scripts/vendor.sh <name> v<version>` pins their new commits, and `eider-pkg update` the
   lock files.
2. **Build and test.** Every push to a release branch starts the workflow **Release build** (`release.yml`):

   | Job | What it does |
   |---|---|
   | Bootstrap | builds the compiler from the seed and from the previous release (`seed/previous.txt`), and requires the same one from both. Only when the seed can't build these sources, it makes a new one and puts it on the branch, as a commit of its own; `git pull` then |
   | Linux | the qualification and the libraries' own tests, side by side in Fedora 44 containers (`linux.yml`). The job `tools` also makes the Linux packages and installs them as a user does |
   | macOS 15, Windows | the qualification there, which also makes the package and installs it as a user does (`system.yml`) |
   | Release files | collects the packages and adds the other files of the release and the record of everything that passed (`scripts/ship.sh`): the artifact `release-assets` |

   Before a push, `sh scripts/before-push.sh` finds in about a minute what would fail there after many.

   macOS 27 is tested by a workflow of its own (`macos-27.yml`) that no release waits for, since GitHub has few machines with it.
   Before you approve a release, the summary of **Publish release** says how that ended.

   A run repeats only what changed since the last one ([below](#what-a-test-run-repeats)). A failure stops the release: fix it, and push
   again. A skipped check is a failure too. When it was the machine's fault, `gh run rerun <run> --failed`; GitHub also gives up on a job
   that got no machine for 15 minutes.
3. **Publish.** Merge the branch into `main`, in the libraries and tools that changed and then here: `git push origin 0.13:main`. That starts
   **Publish release** (`publish.yml`), which takes the files that the run for this commit made (it waits for a run that is still going)
   and waits for approval ([below](#publishing)). **Approving it publishes the release**, and then
   the siblings: each one with a new version gets its tag, at the commit that was tested, and the libraries' new versions go to the registry.
   When the version in `VERSION` is out already, a push to `main` publishes nothing.
4. **Afterwards**, on the branch: `sh scripts/previous.sh pin <version>` (from now on this release builds the compiler) and the bump of step 1.

To test any branch without releasing it: `gh workflow run release.yml --ref <branch>`, with `-f only=linux` (or `macos`, `windows`) for one system.

A release is published as a GitHub Release of eider-lang/eider-lang, tagged `v<version>`. The
repository is public, so anyone can download a release, with no GitHub token ([eider](eider.md#installing-eider)).

A verify run that ended ALL GREEN is remembered (`scripts/verify-stamp.sh`, `target/verify-green.*`) for the exact state it
ran on: the eider-lang commit, the commit of each library repository next to it (a dirty or absent one is part of the
state) and the versions of cc, clang, gcc, wasm-ld and node. `release.sh` reuses it instead of running verify again
when it matches; a dirty eider-lang tree has no state, so nothing is recorded or reused.
When a record is not reused the scripts say why in one line (`sh scripts/verify-stamp.sh why verify`): what was compared and the first part that differs, for example
`not reused: clang differs: recorded ..., now ...`. A verify run ends with a `not run (N):` list of every check
it skipped and the reason.
The release's own build is always from scratch.

### What a test run repeats

Each suite runs once in a verify run: the compiler leg (`scripts/test-compiler.sh`) has the programs of `tests/run` (with the
sanitizers), `tests/std`, `packages/*/tests`, `tests/export` and `tests/checks`; the other legs add only what it does not do.
Where a new test goes: [compiler.md](../../compiler.md), "Testing": an existing test is extended before one is added.

A later run repeats only what a change can affect. `scripts/green.sh` keeps a record for each unit that passed: a leg of
`verify.sh`, a library of `check-tools.sh`, a version of `clang-matrix.sh`, `selfhost.sh --from-seed`, and the compiler's
own tests for a given compiler binary. The record's key is a hash of the unit's inputs:

- every file of the checkout, committed or not, except those the unit is known not to read (the list is
  `ignored` in `scripts/green.sh`; a file nobody listed counts as an input of every unit);
- the versions of the compilers, linkers, node, Lean, CBMC and the C library, and the settings that change what is tested;
- for a library: its own checkout and those of the libraries it builds on.

The units that only run programs (`std`, `core`, `crypto` and `clang`, and their parts on macOS and Windows) depend on the checker only
through the programs it lets the compiler make. When a change is in the checker's files alone, and the IR and the messages of every program
in `tests/`, `examples/` and `packages/` are the same as before (`scripts/ir-key.sh`, a few seconds), their records still count. The
checker's own tests, the memory-safety tests and the fuzzing run after every change of the compiler.

The release number changes with every release, and matters to few tests. For the units that neither print nor compare it (`std`, `core`,
`crypto`, `clang`, the memory-safety tests and proofs, the fuzzing and the libraries) its last part is no input, and neither is the seed that
a release commits: the unit `seed` proves that it builds the same compiler. A new MAJOR.MINOR repeats everything.

Inside a unit that does run, the compile cache is kept from run to run (`target/test-cache`, or `EIDER_TEST_CACHE`; `scripts/test-cache.sh`),
and a program of the compiler's tests that passed as exactly the same compiled program is not run again
([compiler.md](../../compiler.md), "C8.139: the graph, and unchanged tests"). `VERIFY_ALL=1` begins with an empty cache and runs everything.

A unit with a record for the same key is not run: its `ok` lines are printed again with a line
`reused <unit>: ...` that names the commit and time of the run, and `QUALIFICATION.txt` has those lines too.
So:

| Changed | What runs |
|---|---|
| prose (`docs/`, `CHANGELOG.md`) | the legs `docs` and `misc` |
| one library | that library, the libraries that build on it, and `misc` when `vendor.lock` changes |
| a test of std | the legs `std` (the variants), `compiler` (the plain run), `driver`, `safety`, `sanfuzz` and `misc` (they read every `.ei` file), `seed`, the clang matrix |
| a C or shell file of `tests/core` or `tests/cbmc` | the legs `core` or `memsafe`, `docs` and `misc` |
| the compiler or std | everything but `memsafe` (proofs, CBMC) and the tests of the seed's translator (`seed/wasm2c.c`) |
| the C core | everything |
| the last part of the release number, or the seed file | the legs `compiler`, `driver`, `seed`, `docs` and `misc`, and the tests of `eider`, eider-pkg and eider-lsp |

Nothing is recorded for a unit that failed, skipped something, or whose files changed while it ran. What a run with
sanitizers passed also counts for a run without them, so the release tests don't repeat the
qualification's.

```sh
sh scripts/verify.sh                 # what the changes since the last green runs can affect
VERIFY_ALL=1 sh scripts/verify.sh    # everything, whatever is recorded
sh scripts/green.sh why std          # which inputs of a unit changed since it last passed
sh scripts/test-compiler.sh --only "run cache" --times     # some parts of the compiler's tests
```

The records are files in `target/green` (`$EIDER_GREEN_DIR` names another directory): copy it to a new
machine to keep them. GitHub's jobs keep them with the compile cache, one for each system and job, so a run there repeats only what
changed since the last run of the same branch or of `main`. When everything asked for passed before, nothing is built either.

What does run, runs in parallel: the legs (`$VERIFY_JOBS`), and inside them the parts of `test-compiler.sh`
(`$TEST_JOBS`), the libraries of `check-tools.sh` (`$TOOLS_JOBS`), the run tests (`$RUN_JOBS`), and the C core's and CBMC's checks
(`$CORE_JOBS`, `$CBMC_JOBS`).

### Publishing

The release key is the secret `EIDER_RELEASE_KEY` of the GitHub environment `release` of eider-lang/eider-lang (decision C937), which
only the branch `main` may use and which waits for its reviewer. The workflow **Publish release** (`.github/workflows/publish.yml`)
takes the artifact `release-assets` of a successful run of release.yml, on any branch, whose commit is on `main` now, checks out the commit that it was made
from, and runs `scripts/publish.sh`, which

- requires that commit to be on `main`, with this `VERSION`, and no other commit to have the tag;
- checks each file against `SHA256SUMS`, with no file unlisted, and that `RELEASE.toml` is for this commit;
- checks that the secret is the key of `packages/eider/release.pub`, signs `SHA256SUMS` and `QUALIFICATION.txt` with minisign in the
  legacy format, and verifies the signatures;
- installs the signed release with the release's own `eider`, which checks the signature as a user's does, and runs a program;
- tags the commit and creates the GitHub release with every file, its notes from the CHANGELOG section.

Then `scripts/publish-siblings.sh` tags the siblings at the commits that `QUALIFICATION.txt` names and adds the libraries' new versions to
the registry. When such a commit comes after the library's `main`, `main` moves to it first. Those are other repositories, which the workflow's own token can't write to. A GitHub App of the organization can: it is
installed on all repositories with the permission "Contents: write" alone, its ID is the variable `EIDER_APP_ID` and its private key the secret
`EIDER_APP_KEY` of the same environment, and `scripts/app-token.sh` gets a token for an hour from it. Without the secret the workflow only
says what it would tag. After a failure run the workflow again: what is out already stays as it is, and a draft that an interrupted upload left is made anew.

To repeat a release, or to try one: `gh workflow run publish.yml -f version=0.12.1`, and with `-f dry_run=true` it stops before the tag. The workflow uses no third-party action: git, gh and the runner distribution's minisign. Anyone
who can change the environment `release` or approve its runs can sign a release, so keep both with the owner.

### Release tests and qualification

A release tests that Eider works; qualification checks that it is safe. They run apart.

| | Release (`release.sh`, `VERIFY_SCOPE=release`) | Qualification (`scripts/qualify.sh`) |
|---|---|---|
| compiler | compile-fail suite, recorded results, determinism, LLVM, fmt, watch, cross, wasm, `tests/safety` | the recorded results' sanitizer and leak passes, 1,000 sanitizer fuzz mutants, the `tests/safety` TSan run |
| programs | the run tests (in the compiler leg with `$CC`, and with `clang`), std's, the packages' and the export tests | the run tests under UBSan, ASan and TSan (in the compiler leg) |
| core, std | functional tests (and UBSan in trap mode) | ASan, UBSan, TSan |
| seed, self-hosting | the seed and the previous release give the same compiler, `wasm2c` tests, fixed point | `wasm2c` and stage0 under sanitizers, seed fuzzing, the compiler's leak check (all in the leg `seed`) |
| libraries, tools | siblings, packages, pkg, docs, eider, crypto vectors | crypto vectors under ASan+UBSan |
| clang versions | `llvms`: the compile-fail suite and the run tests with the other version | the same compiler comes out, and all that depends on clang: the run tests at `-O2` too, libraries, wasm, std, packages |
| proofs | | Lean proofs, CBMC |

`scripts/qualify.sh` writes `target/qualification/<commit>.txt`; only a record that says `result: qualified`
supports the memory-safety claim, and `scripts/ship.sh` makes a release's files only with one. `release.sh` on its own, to try it, writes
`qualification = "pending"` to `RELEASE.toml`.

#### In parts

Qualification is split over jobs that run at the same time on GitHub (`.github/workflows/linux.yml`), each on a machine of its own, because two loads at once on one make timing-sensitive tests fail:

```sh
sh scripts/qualify.sh part safety sanfuzz        # legs of verify.sh, `clang-<N>`, `tool-<library>`
```

What a part passes leaves its records in `target/green` ([What a test run repeats](#what-a-test-run-repeats)), and each job uploads
them. The job that makes the release's files has all of them, so `scripts/qualify.sh` finds every unit passed there on the same inputs and
the same tools, and writes the qualification record in about a minute. A record that is missing or was made with another version of a tool
only means that its unit runs there. So nothing is taken on trust from a job's green mark, and no check runs twice.
`scripts/release-env/README.md` says how to run a part by hand.

### Qualification on macOS and Windows

`qualify.sh` runs on Linux. What it can't see is what differs elsewhere: another linker and ABI, another threads library, the
system calls of `core/platform/windows/`, `core/platform/macos/` and `core/platform/bsd/`. So each macOS and Windows target is qualified on its own system, by the workflow
"Release build", in groups that run at the same time (`scripts/check-platform.sh <group>`):

| Group | What |
|---|---|
| `safety` | the compile-fail suite, and all of `tests/safety`: the rules of the memory-safety specification, C overruns through FFI, the compile-time interpreter against compiled code, and AddressSanitizer and ThreadSanitizer on generated code |
| `core` | the C runtime and core: strict warnings, hardened builds, UBSan, ASan, TSan, and the system-call test 30 times |
| `programs` | an optimized build, the run tests, std's tests, libraries for C, C++ and Objective-C; and `install`: the release's package is made there and installed as a user does it, with `install.sh` or `install.ps1` |
| `compiler` | `scripts/test-compiler.sh` and eider-pkg's tests. On Windows, where they take 24 minutes, four groups, `compiler-1` to `compiler-4`: the last has every part that the others don't name |

macOS is qualified on two versions, 15 and 27, and a release needs both. Both make the package and
install it; the one of the release is from 15. There the first three
groups share one job (`safety+core+programs`), because a job can wait longer for a macOS machine than it runs.

A group writes a record, `<target>.<group>.txt` (on macOS with the version: `macos-aarch64.15-safety.txt`), for its commit: `result: qualified` or `result: failed`, and every ok, FAIL and
skip line. **Every FAIL and every skip must be in `scripts/platform-known.txt`**, with its reason, and a FAIL with the number of an
open issue. Whatever is not in the list is marked `NEW` and fails the group: a new bug, and also a check that silently didn't run
(a sanitizer that is not there is not a pass). A FAIL of the memory-safety suites can't be waived; it is fixed first.

`ship.sh --native=<directory>` takes the packages only with the record of every group of each target, all qualified and of this commit, and
adds them to `QUALIFICATION.txt`. So `qualified` in a release means every target it has packages for, except linux-aarch64, which is
tested under an emulator only as far as the core's tests go. Not covered there: the Lean proofs and CBMC (they are about the
source, not a system), the other clang version, and the siblings' own tests.

A change to a rule, to the C core's buffer code or to the model still updates its proof, harness or corpus in the same
commit. A release's `CHANGELOG.md` section has a **Soundness** line when it fixes a violation of the claim
(`docs/design/soundness-policy.md`); an S0 or S1 fix is its first item.

A release whose runtime can make a Linux system call that the one before could not has a line `- System calls: ...` that names each. People
who run Eider programs under a filter of their own read it before they update. All of them, with their versions, are in
`docs/runtime-calls.txt`. `scripts/runtime-calls.sh` fails when the C core makes a call that is not in both, so nobody has to remember it.

### What scripts/release.sh builds

```sh
scripts/release.sh [--skip-verify] [--native=<directory>] [--no-binaries]
```

1. **Checks.** eider-lang and the three siblings are present and clean (no uncommitted or
   untracked files; `EIDER_SIBLINGS` or `EIDER_LSP`, `TREE_SITTER_EIDER`,
   `EIDER_PROFILER` find them, default next to the checkout); `scripts/version.sh check`
   and `check-siblings` pass; each `CHANGELOG.md` has a `## <version>` section; `eiderc --version` and `eider-pkg --version` print the version; `scripts/verify.sh`
   ends with ALL GREEN, its tools leg having built and tested the siblings, and
   its seed leg having built the compiler from the seed and from the previous release.
2. **The manifest.** `RELEASE.toml` lists each component's exact version, commit and tag,
   the targets and how they were built, and the release key's id:

   ```toml
   [release]
   version = "0.1.0"
   series = "0.1"
   date = "2026-10-31"
   verified = true
   backend = "c"
   clang_tested = ["22.1.8", "23.1.5"]
   release_key = "533A12EDFCBCE054"

   [component.eider-lang]
   version = "0.1.0"
   commit = "<40 hex digits>"
   tag = "v0.1.0"
   contains = ["eiderc", "core", "std", "eider-pkg", "eider-doc", "eider", "docs"]

   [component.eider-lsp]
   version = "0.1.0"
   commit = "<40 hex digits>"
   tag = "v0.1.0"

   [target.linux-aarch64]
   archive = "eider-0.1.0-linux-aarch64.tar.gz"
   eider = "eider-0.1.0-linux-aarch64"
   built_with = "clang 22.1.8 --target=aarch64-linux-musl (static)"
   tested = false   # cross-built; untested until an aarch64 machine or CI exists
   ```

3. **The source bundle.** `eider-<version>.tar.gz` holds RELEASE.toml, a README, and each
   repository's committed files at its commit, side by side: `eider-lang/` (the seed, core,
   std, the compiler, scripts, eider-pkg, eider-doc, eider, the packages and the docs; not
   the tests), `eider-lsp/`, `tree-sitter-eider/` and `eider-profiler/`. The README
   says how to build all of it with only a C compiler, plus node for regenerating the
   grammar.
4. **The toolchains.** `scripts/release-native.sh` makes the packages of the system it runs on, all with the same layout, and
   `--native=<directory>` (also of `ship.sh`) takes them into the release, if each is of this very commit and has the SHA-256 noted
   when it was built. Without the option, `release.sh` makes the Linux ones. Those are, for each target, static executables built with `eiderc build --target
   <arch>-linux-musl`, which uses clang, lld and musl: `eiderc`, `eider-pkg`, `eider-doc`, and `eider` (with
   the AWS-LC backend's portable build, for its signature checks). The C library for each
   target is musl, built from its source with its published security patches, with the kernel's headers and LLVM's compiler
   runtime (`scripts/release-env/sysroots.sh`: every source is pinned, and any Linux distribution will do), and `scripts/cross-cc.sh` is the C compiler for AWS-LC. `eider-<version>-<target>.tar.gz` holds `eider-<version>-<target>/` with
   `bin/{eiderc,eider-pkg,eider-doc,eider}`, `core/`, `std/`, `compiler/`, `packages/crypto/`
   and `lib/crypto/awslc/` (AWS-LC built for the target with the same clang, the backend a
   program that imports crypto links: decision C898), `VERSION`, `LICENSE`, `toolchain.toml` and a README; `eider-<version>-<target>` is `eider` alone, for `install.sh` and `eider
   self update`. Smoke tests: `file` and `readelf` check that every binary is a static
   executable for the target's machine, and on a machine of the target's architecture
   each `--version` is run and a program is built and run with the unpacked toolchain,
   through `eiderc` and through `eider`, and a project with `[deps.crypto] toolchain = true`
   is fetched, built and run with the unpacked toolchain alone (no `scripts/`, no AWS-LC
   sources); `readelf` checks the machine of the shipped `libeider_crypto.a` too. **linux-aarch64 is cross-built and untested**
   beyond `file` and `readelf` until an arm64 machine or CI exists (`tested = false`).
   **macOS and Windows** packages need their own system's headers and linker, so each is built there. The workflow "Release
   build" (`.github/workflows/release.yml`) first checks the bootstrap (a new seed is made if the old one can't build the sources) (`seed.yml`),
   then builds each system's compiler and makes the packages (`system.yml`), installs each as a user does
   (`scripts/test-install.sh`), qualifies each system (above), and only reads the repository; `gh run download <run>` fetches the
   packages and the records.
5. **The assets.** `target/release/assets/v<version>/` collects the toolchain archives,
   the `eider` binaries, the source bundle, `RELEASE.toml`, `install.sh`, `install.ps1` and
   `SHA256SUMS` (the SHA-256 of each). It is also a release directory `eider` can install
   from: `EIDER_RELEASES=file://$PWD/target/release/assets eider toolchain install`.

The source bundle and the Linux archives are reproducible: entries sorted, owner and group 0, modes normalized, every
mtime the eider-lang commit's time, `gzip -n`; the same commits give the same bytes.
`--skip-verify` leaves out the verify run to try the script (RELEASE.toml
then says `verified = false`, which `ship.sh` refuses), and
`--no-binaries` stops after the source bundle.

## Keys and verification

Releases are signed with one Ed25519 key in [minisign](https://jedisct1.github.io/minisign/)'s
format. Its public key is in eider-lang as `packages/eider/release.pub`, compiled into
`eider` (`packages/eider/release_key.ei`) and written into `install.sh` and `install.ps1`:

```text
untrusted comment: minisign public key 533A12EDFCBCE054
RWRU4Lz87RI6U3ezc4ZsUqzalMDhVAQTTCRVYOZngxw1s7sv4LFrSTG4
```

**The secret key** is the secret `EIDER_RELEASE_KEY` of the GitHub environment `release`
("Signing in GitHub" above), and never in a repository. GitHub does not give a secret back, and
no other copy of the current key was kept: if the secret is deleted, the key is replaced again.
On a machine that signs with a key file it is `~/.config/eider/release.key` (or
`$EIDER_RELEASE_KEY`), mode 0600 in a 0700 directory. The key is **unencrypted**: minisign's
key derivation is set to none (`minisign -G -W` writes the same format), so signing needs no
passphrase. A keypair is made with:

```sh
sh scripts/release-key.sh            # generate the keypair, embed the public key
sh scripts/release-key.sh --embed    # embed the existing key's public key again
sh scripts/release-key.sh --print    # print it
```

The key was replaced for 0.7.7 (the first one, `51439F1DFD014199`, signed releases up to 0.7.6; its secret
half was no longer anywhere: decision C914). An `eider` older than 0.7.7 rejects releases signed by the new key, so it
is reinstalled once with `install.sh` (`eider self update` cannot do it).

It was replaced again for 0.9.0 (`E679042E15631DD2` signed 0.7.7 to 0.8.2; its secret half was on a
development container that no longer exists: decision C937). The new key `533A12EDFCBCE054` was generated
on the release build machine with `eider-sign keygen`, stored as the environment secret and deleted
from the machine. An `eider` older than 0.9.0 rejects 0.9.0 and later, and the 0.9.0 `eider`
rejects 0.8.2 and earlier: reinstall once with the new `install.sh`.

`release-key.sh` refuses to overwrite a key. A new key means a new `eider` for everyone
(the old one rejects releases signed by another key), so replace it only if it is lost or
exposed, and say so in the CHANGELOG.

**What is signed.** `SHA256SUMS` is signed with the legacy `Ed` algorithm (Ed25519 over
the file itself; eider and install.sh refuse minisign's prehashed `ED`). The trusted
comment is

```text
timestamp:<unix time>	file:SHA256SUMS	release:eider <version>
```

(tab-separated), and the global signature covers it. eider, install.sh and minisign
check the same things: the signature's key id is the release key's, the signature over
`SHA256SUMS` and the global signature over the trusted comment are valid, the trusted
comment names the release being installed, and each download's SHA-256 is the one
`SHA256SUMS` lists. To check a release by hand:

```sh
minisign -Vm SHA256SUMS -P RWRU4Lz87RI6U3ezc4ZsUqzalMDhVAQTTCRVYOZngxw1s7sv4LFrSTG4
sha256sum -c SHA256SUMS
```

or with eider-lang's own tool, `target/eider-sign verify packages/eider/release.pub
SHA256SUMS` (built by `scripts/eider --build-only`; `eider-sign keygen | pubkey | sign |
verify | sha256`, packages/eider/signtool.ei).

## What every shipped tool provides

A tool in its own repository (eider-lsp, tree-sitter-eider, eider-profiler, and any
future one) is part of a release when it has:

- **`VERSION`** at its root: `MAJOR.MINOR.PATCH`, with the toolchain's MAJOR.MINOR.
- **`--version`** printing `<tool> <VERSION>` on stdout, exit 0 (more after it is allowed,
  such as the toolchain it was built with: `eider-lsp 0.1.0 (eider 0.1.0)`). An Eider
  tool keeps an Eider copy of VERSION (eider-lsp's `lsp_version.ei`) and imports
  `core/version` for the toolchain's.
- **`eider = "<MAJOR.MINOR>"`** (or a range that accepts it) in its eider.toml, if it is written in Eider.
- **A build check**: its build script reads the toolchain checkout's `VERSION` and stops,
  with a message naming both versions, when the MAJOR.MINOR differs or there is none.
- **`scripts/version.sh check` and `sync`** (optional, recommended): `check` exits 1 when a
  file that repeats the version (package.json, a plugin manifest, the Eider constant)
  disagrees with `VERSION`; `sync` writes `VERSION` into them. eider-lang's `version.sh`
  calls them.
- **`CHANGELOG.md`** with a `## <version>` section per release.

### eider-profiler

eider-profiler is built in its own repository and must have: `VERSION` (`0.1.0`);
`eider-profiler --version` printing `eider-profiler 0.1.0`; `eider = "0.1"` in its
eider.toml; `scripts/build.sh` refusing an eider-lang checkout whose `VERSION` has another
MAJOR.MINOR (or none) with a clear message and a nonzero exit; `CHANGELOG.md` with a
`## 0.1.0` section; and preferably `scripts/version.sh check|sync` as above. Until then
check-siblings checks only its `VERSION`.

### eider-doc

eider-doc lives in eider-lang (`packages/doc`) and has the toolchain's version, not one of
its own: `packages/doc/eider.toml` says `version = "<VERSION>"` and `eider = "<MAJOR.MINOR>"`
(`scripts/version.sh check` holds both, and `bump` rewrites them), and `eider-doc
--version` prints `eider-doc <VERSION>` with `VERSION` from `core/version`, as eiderc and
eider-pkg do:

```eider,ignore
import core.sys
import core.version
import std.bytes
import std.io

// in the argument loop, before the commands
if is(a, "--version") {
    let mut l = sys.lit("eider-doc ")
    bytes.append(inout l, sys.lit(version.VERSION))
    io.outln(l)                                // eider-doc 0.1.0
    env.exit(0)
}
```

(`eider,ignore`: a fragment of eider-doc's `main`.)
