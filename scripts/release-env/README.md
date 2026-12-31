# The environment of the full tests and of a release

`scripts/verify.sh` runs every sanitizer, two clang versions, the debuggers, the Lean proofs, CBMC and tests against a real PostgreSQL. A
release needs all of them to run. Fedora 44 has everything for that, and **Fedora 45 does not**: ThreadSanitizer can't follow its
glibc's `longjmp` (`can't find longjmp buf`), so there those tests skip.

| File | What |
|---|---|
| `packages.txt` | the packages (clang, the sanitizers, gdb, lldb, CBMC, PostgreSQL, qemu-aarch64, node, ...) |
| `packages-libraries.txt` | more of them, for the libraries' tests. GitHub keeps the downloaded packages for a week |
| `libtools.sh` | other implementations that the libraries' tests talk to (h2spec, grpcurl, PowerShell, protobuf for Python, ...), each at a fixed version |
| `sysroots.sh` | builds the C libraries for cross builds from their sources, on any Linux distribution |
| `job.sh` | one job of a release's Linux work in a fresh Fedora 44 container: what GitHub's workflows run |

How a release is made: [releases.md](../../docs/site/tooling/releases.md).

To run one of those jobs yourself, from a committed checkout of eider-lang, in any Fedora 44 container or machine that you can be root
in and that is made for this (it installs packages and changes kernel limits):

```sh
docker run --rm --privileged --init -v "$PWD:/src" fedora:44 sh -c '
  dnf -y -q install git-core && git config --system --add safe.directory "*" &&
  sh /src/scripts/release-env/job.sh part /src /src/target/records safety sanfuzz'
```

The units are the legs of `scripts/verify.sh`, `clang-<N>` and `tool-<library>`, and `package` makes the Linux packages; `.github/workflows/linux.yml` lists them all. What
passed is recorded in `target/records`, and is not run again while nothing that it reads has changed.
