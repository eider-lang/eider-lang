# seed/

The compiler is written in Eider, so building it takes an Eider compiler. Normally that is the previous release's, which
`previous.txt` names. The seed is the way in without one, with only a C compiler (decisions U24, C1000): it is eiderc itself compiled to WebAssembly, plus a small translator from
WebAssembly to C.

| File | What it is |
|---|---|
| `eiderc.wasm` | the self-hosted compiler (`compiler/`, entry `compiler/main.ei`) as a WebAssembly *core module*: `eiderc build --wasm-core compiler/main.ei` (core/wasm/README.md "Core modules"). Its only imports are the C core's functions (`env.ec_*`, core/ABI.md), so files, arguments, the environment, stdio and processes come from `core/eider_core.c` exactly as for a native program |
| `eiderc.wasm.clang` | the `clang --version` line of the clang that built it |
| `wasm2c.c` | the translator: one C11 file, no dependencies. It reads only what the seed needs (the MVP integer instructions, sign-ext, memory.copy/fill, one memory and table, active segments, `ec_*` imports) and validates it; anything else is an error, never undefined behaviour. The C it writes checks every memory access, division, table call and the call depth |
| `previous.txt` | the release that builds this checkout's compiler, with the SHA-256 of its archive for each system (`scripts/previous.sh`) |
| `tests/` | `run.sh` (strict warnings, the seed under ASan+UBSan, an instruction test against a native build, a core module end to end, fuzzing) and `fuzz.sh` |

## From the previous release

```sh
sh scripts/previous.sh fetch    # its eiderc, checked against previous.txt, to target/previous/eiderc
scripts/ei --version            # builds compiler/ with it (some seconds), and prints the new version
```

`scripts/ei` uses the seed when nothing was fetched, when that compiler can't build `compiler/`, or with `EIDER_FROM_SEED=1`.
After a release, `sh scripts/previous.sh pin <version>` writes `previous.txt` from the release's signed SHA256SUMS.

## From the seed

```sh
cc -std=c11 -O2 -o wasm2c seed/wasm2c.c
./wasm2c seed/eiderc.wasm -o eiderc.c
cc -std=c11 -O1 -pthread -o eiderc eiderc.c core/eider_core.c     # stage0
```

stage0 is a complete eiderc: it checks programs (`eiderc check`) and emits LLVM IR. Building
programs needs clang 17 or newer (LAYERS.md, "Dependencies"); with it, stage0 builds
`compiler/` natively and that compiler builds itself. `scripts/ei` does all of this into
`target/eiderc-stage0` and `target/eiderc` (the native build when clang is there, else stage0
itself) whenever something the compiler is made from is newer, and every script and test runner uses it. The
compiler finds the toolchain (`core/`, `std/`) from `$EIDER_ROOT` or the directories above it.

## When the seed is made again

Only when it can't build `compiler/` any more: the seed may be of an earlier source and an earlier version. Then

```sh
sh scripts/previous.sh fetch
sh scripts/selfhost.sh --seed
```

starts from the previous release, builds stage1 and stage2, checks that both emit the same LLVM IR for `compiler/` and build the
same seed, that stage2 leaks nothing while compiling `compiler/` and passes `scripts/test-compiler.sh`, and writes stage2's
`build --wasm-core` to `eiderc.wasm` (and its clang to `eiderc.wasm.clang`). Commit both. A release branch on GitHub does this by
itself (`.github/workflows/seed.yml`).

`sh scripts/selfhost.sh --from-seed` must always pass. It builds the compiler twice, from the seed with only a C compiler to begin
with and from the previous release, and requires the same LLVM IR for `compiler/` from both: neither the seed nor the release
puts anything into the compiler that its sources don't say. When only the seed can't build the sources, it says so.

An older compiler refuses `core/`, `std/` and `compiler/` after a MAJOR or MINOR bump, because they say the new `eider = "X.Y"`
(E0811). The scripts give it a copy without those lines (`scripts/previous.sh tree`), so a bump needs nothing special.

## The rule

`compiler/` may only use language features that the **previous release** supports, since that is what builds it. A new feature
lands in the compiler first (implemented, not used), is released, `previous.txt` is moved to that release, and only then may
`compiler/` start using it. If the seed doesn't know the feature, it is made again at that point.

### Bootstrapping a change in what source means

A change that gives existing source a new meaning (U29: every plain string literal
interpolates, so a `{` in one stopped meaning itself) can't land the way a new feature does:
the older compiler reads `compiler/`, and what it compiles of `core/` and `std/`, by the old rule, and
the new compiler by the new one. Two steps: first make that source mean the same under both
rules (for U29, `scripts/migrate-strings.sh --portable`: raw strings, which an earlier compiler
already has, or `\x7b`/`\x7d`), land the change and release it; then migrate the
rest with the new rule (packages, tests, examples, docs, the sibling repositories).

Until #127 the seed was `eiderc.c`, the compiler's own C output; the chain is in
docs/compiler.md, "Bootstrap chain" and "History".
