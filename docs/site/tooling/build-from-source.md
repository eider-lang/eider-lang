# Build Eider from source

This page is for people who want to change Eider itself, or who have a system without a release. To use Eider, install a release instead:
[Getting started](../guide/getting-started.md#install) says how, in a few minutes.

## Requirements

- A C11 compiler: `cc`, gcc or clang (`CC` names one).
- clang 17 or newer (`EIDER_LLVM_CC` names one). Without it the compiler checks programs but can't build them. On Windows, that is
  LLVM-MinGW's clang, and a shell such as Git's runs the scripts.
- git, and curl for the previous release.

Building needs no Python, no make and no third-party C library. Some things need more: WebAssembly output needs `wasm-ld` and clang's
`wasm32` target ([WebAssembly](../guide/wasm.md)).

## Build

```sh
git clone https://github.com/eider-lang/eider-lang.git
cd eider-lang
scripts/ei --help
```

The first run builds the compiler, which is written in Eider, into `target/eiderc`. It starts from the seed: the compiler as
WebAssembly, translated to C and compiled with your C compiler (about a minute), which then builds the real one with clang
(about half a minute). With the previous Eider release instead, the whole takes some seconds:

```sh
sh scripts/previous.sh fetch    # downloads it and checks its SHA-256
```

Without clang, `target/eiderc` is the seed's compiler, which checks programs but can't build them. Afterwards `scripts/ei`
runs that binary directly, and rebuilds it only when its sources change.

`scripts/ei` takes the compiler's commands: where this site says `eider run`, `eider test` or `eider check`, write `scripts/ei run`,
`scripts/ei test` or `scripts/ei check`. `scripts/eider-pkg` is the package manager (`new`, `add`, `update`); it is built on first use,
after it has fetched the one library that it needs.

To use your checkout for a project elsewhere, set `EIDER_TOOLCHAIN` to its directory: an installed `eider` then runs the checkout's
compiler, built when needed.

### The bootstrap

The compiler is committed as WebAssembly, `seed/eiderc.wasm`, beside a small translator from WebAssembly to C. So a machine with only a C
compiler can start. This is what `scripts/ei` does with them:

```sh
mkdir -p target
cc -std=c11 -O2 -o target/wasm2c seed/wasm2c.c
target/wasm2c seed/eiderc.wasm -o target/eiderc-stage0.c
cc -std=c11 -O1 -pthread -o target/eiderc-stage0 target/eiderc-stage0.c core/eider_core.c
target/eiderc-stage0 build compiler/main.ei -o target/eiderc     # with clang
```

The compiler finds the toolchain (`core/` and `std/`) in `$EIDER_ROOT` or, when that isn't
set, in the parent of the directory that holds its binary (`target/eiderc` finds the
checkout). To call it from anywhere, put the checkout's `scripts/` directory on your `PATH`
(`export PATH="$PWD/scripts:$PATH"`) and run `ei`.

`sh scripts/selfhost.sh` builds the compiler with the seed, then with itself, and checks that both give the same result. After a change to
the compiler, `--seed` writes the new seed, and `--from-seed` checks that the seed is current. The compiler's own code may use a new
language feature only once the committed seed supports it.

## The other tools

| Command | What it does |
|---|---|
| `scripts/eider <args>` | builds the `eider` command and runs it; first run `sh scripts/fetch-awslc.sh` for the crypto library that it needs |
| `sh scripts/docs.sh` | builds this site into `target/site` |
| `sh scripts/docs.sh test` | runs the examples of this site |
| `sh scripts/profile-compiler.sh` | profiles the compiler while it compiles itself, with a report and a flame graph. `--save-baseline` before a change and `--check` after it find new allocations and copies |

`eiderc build --wasm-core` makes a program into a WebAssembly module that needs only the functions of the C core. The seed is made this
way.

## Test

`sh scripts/verify.sh` runs the whole test matrix (compile-fail suite, run tests
under gcc, clang and the sanitizers, std, packages, the seed, C/C++ export, WebAssembly).
It ends with `ALL GREEN` when everything passes; legs whose tools are missing are
reported as skipped.

`sh tests/eider/run.sh` tests the `eider` command, and `sh tests/cross/run.sh target/eiderc` the static executables. An arm64 program is
run only on an arm64 machine or where `qemu-aarch64` is installed; `EIDER_SYSROOT_AARCH64` names its C library.

Which systems are tested, and what differs on macOS and Windows, is in `core/ABI.md`. How a release is made and qualified:
[Releases](releases.md).
