# Build, run and check: commands and options

These are the commands you use while you write code, by task, with their options.

```sh
eider check          # are there errors? the quickest answer
eider run            # build the program and run it
eider test           # run the tests
eider build          # make an optimized program
eider fmt --write .  # format all files
```

In a package, that is a directory with an `eider.toml`, they need no file name. For a file on its own, give it: `eider run hello.ei`.

## Check for errors

`eider check` reads the program and everything it imports, and reports every independent error at once. It makes no program, so it is
fast. It prints `ok` when there is nothing to report.

```text
error[E0201]: call to `print` requires capability `io`
  --> main.ei:2:5
  |
2 |     print("hi")
  |     ^
  fix: at 1:10 delete 0 insert " uses io"
error: 1 error
```

- **The code**, `E0201`, has an explanation with examples in [Error codes](../reference/errors.md).
- **`help:`** says what to do, and **`fix:`** is an edit that solves it: here, insert ` uses io` at line 1, column 10. An editor with
  [Eider support](editors.md) can apply it for you.

| Option | Meaning |
|---|---|
| `--max-errors <n>` | show at most `n` errors (default 100; `0` shows all) |
| `--json` | one JSON object per error on standard output, for tools; nothing when there are no errors |

Both work with the other commands that report errors too. With `--json` the error above is:

```json
{"error":"E0201","span":{"file":"main.ei","line":2,"col":5},"message":"call to `print` requires capability `io`","fix":{"at":{"line":1,"col":10},"delete":0,"insert":" uses io"}}
```

## Run a program

```sh
eider run                       # the program of this package
eider run -- --port 8080        # with arguments for the program, after --
eider run app.ei data.txt       # one file, with an argument
eider run --release             # optimized
```

`eider run` builds fast and doesn't optimize, which is right while you work. For anything that you measure, use `--release`. It exits with
the exit code of your program.

When a check fails while the program runs, such as an index out of bounds, the program stops with exit code 101 and says where:

```text
eider: runtime error: index out of bounds (main.ei:4)
```

## Watching

With `--watch`, Eider builds and runs again when you save a file. For a server, this replaces stopping and starting it by hand:

```sh
eider run --watch
eider test --watch
```

```text
hello from eider
[watch] the program exited with code 0; waiting for a change
[watch] main.ei changed; rebuilding
hi from eider
```

It watches the files that the program loads, new files in their directories, `eider.toml` and `eider.lock`. When a build fails, you see the
errors and it waits for the next change. A program that is still running gets SIGTERM, and is killed after three seconds. A test run is
never interrupted. Stop watching with Ctrl-C.

## Run the tests

```sh
eider test                      # every test of the package
eider test parser.ei            # the tests of one file
eider test --filter login       # only tests with "login" in their name
```

| Option | Meaning |
|---|---|
| `--filter <text>` | run only the tests whose name contains the text |
| `--all` | run also the tests that passed before and whose code did not change |
| `--uses <function>` | name the tests that use the function, directly or not, and run none |
| `--jobs <n>` | run up to `n` test files at the same time |
| `--failed` | run only the tests that failed when they last ran |
| `--replay <code>` | run one failed property or fuzz test again, with the value that failed. The failure prints the code |
| `--seed <n>`, `--seeds <from>:<count>` | make property and fuzz tests try other values |
| `--slowest <n>` | name the slowest tests at the end |
| `--strict` | a skipped test is a failure, for CI |
| `--case <text>` | of a test with a case for each file, run only the files with the text in their path |
| `--update` | write the new output to the files that tests compare with |
| `--release` | test the optimized program |
| `--coverage` | show which lines the tests ran |
| `--coverage-functions` | the same, with a row for each function |
| `--coverage-min <percent>` | exit with 1 when the total is lower, for CI |
| `--lcov <file>` | also write the coverage in the lcov format, for editors and other tools |
| `--bench`, `--fuzz <n>` | run benchmarks in full; try `n` generated inputs in each fuzz test |
| `--compile-fail [<dir>]` | test that programs are rejected with the right error |

[Testing](../guide/testing.md) shows how to write each kind.

## Build a program

```sh
eider build                     # an optimized program in this directory
eider build -o bin/shop         # with this name; bin/ is created
```

Without `-o` the program has the name of its main file, so `main.ei` becomes `main`. It runs without Eider installed.

| To make | Use |
|---|---|
| a static executable for Linux, for containers and older systems | `--target x86_64-linux-musl` ([Static executables](cross.md)) |
| a program for a debugger | `-g`; add `--no-opt` to keep every variable ([Debugging](../guide/debugging.md)) |
| a program that links a C library | `-l <name>` ([C and C++](../guide/ffi.md)) |
| a library for C or C++ from your `export fn`s | `--lib` ([C and C++](../guide/ffi.md)) |
| a WebAssembly module | `--wasm` ([WebAssembly](../guide/wasm.md)) |
| a program that records where its time goes | `--profile` ([The profiler](profiler.md)) |
| a program that the system holds to its capabilities, on Linux | `--sandbox` ([the runtime sandbox](../reference/capabilities.md#the-runtime-sandbox-opt-in)) |
| the test program, to run it in a debugger | `--test` |

`-l`, `-g`, `--profile` and `--sandbox` work with `eider run` too, and all but the last with `eider test`. `--no-sandbox` overrides
`sandbox = true` in `eider.toml`.

### The target: `sys.ARCH` and `sys.OS`

When code must differ between systems, `core.sys` says what the program is built for. With `comptime if`, only the branch for that
system is compiled:

```eider
import core.sys

fn docker_arch() -> str {
    comptime if sys.ARCH == "aarch64" { "arm64" } else { "amd64" }
}

fn main() uses io {
    print("{sys.ARCH} on {sys.OS}: {docker_arch()}")
}
```

| Constant | Values |
|---|---|
| `sys.ARCH` | `"x86_64"`, `"aarch64"`, `"wasm32"` |
| `sys.OS` | `"linux"`, `"macos"`, `"windows"`, `"none"` for WebAssembly |

With `--target` they name the target, not the machine that builds.

## Formatting

```sh
eider fmt --write .      # format every .ei file here and below
eider fmt --check .      # list the files that would change; exits 1 if there are any, for CI
eider fmt main.ei        # print the formatted file
```

There are no settings, so there is nothing to discuss. It corrects the indentation (four spaces), the spaces between words, blank
lines and line ends. Line breaks stay where you put them. A file that it can't read, for example because a string has no end, is left
alone, with a message.

Your editor can do this when you save: see [Editors](editors.md).

## Lints

`eider lint` finds code that is allowed but probably a mistake:

```text
$ eider lint
warning[unused_result]: the `Result[bool, ioerror.Error]` of this expression is dropped, and an error in it goes unnoticed
  --> notes.ei:4:5
  |
4 |     fs.write("notes.txt".bytes(), text.bytes())
  |     ^
  help: handle it (`match`, `?`), or write `let _ = ...` to drop it on purpose
0 denied, 1 warnings
```

| Lint | Group | Finds |
|---|---|---|
| `unused_result` | `correctness` | a `Result` that nobody looks at, so an error is lost |
| `unjoined_task` | `correctness` | a task that nothing joins, as in `let _t = spawn(...)`: the end of the block waits for it. `join` it where you mean to wait, or use `task.background` |
| `deprecated` | `correctness` | a use of something whose author marked it as deprecated, with the author's advice |
| `ref_cycle` | `correctness` | a type whose values can refer to each other in a circle through `Ref`; such values are never freed |
| `unused_item` | `unused` | a private function, type, trait or constant that nothing uses |
| `unused_variable` | `unused` | a variable that is never read |
| `unused_import` | `unused` | a module that the file imports and never names |
| `unused_uses` | `caps` | a capability in `uses` that the function doesn't need |
| `undeclared_ffi` | `caps` | a package that calls C without an `[ffi]` table in its `eider.toml` |
| `unknown_setting` | `correctness` | a table or key of `eider.toml` that nothing reads, such as a misspelled one |
| `needless_copy` | `perf` | `.copy()` of a value that is new anyway |
| `escape_copy` | `perf` | a write that copies a whole list or string, because the value was stored somewhere before and is still shared. Move it with `.take()` where you store it, or write first |

All are warnings unless you change that. `deny` makes a lint an error with exit code 1, and `allow` turns it off. For the whole package:

```toml
[lints]
all = "warn"
unused_result = "deny"
needless_copy = "allow"
```

A setting names a lint, a group or `all`, and the more exact one wins. For one run, `--deny`, `--warn` and `--allow` do the same:
`eider lint --deny correctness`. For one function, write `@[allow(unused_uses)]` before it.

A name that starts with `_` is meant to be unused, so `_guard` and `_reserved` are not reported. Neither are parameters, loop
variables and anything that another file could use: a function that is not `private`, in a file without a `main`.

`deprecated` is also shown by `eider check`, `build`, `run` and `test`, because a library that you update tells you there what will go away.
The program is still built. `deprecated = "deny"` in `eider.toml` makes these uses errors, and `"allow"` hides them. To mark something in
your own library, see [Retire a part of your library](eider-pkg.md#retire-a-part-of-your-library).

`eider lint --deps` also looks at your dependencies. A `deny` in a dependency's own `eider.toml` is shown as a warning there.
`eider lint --list` prints all lints, and `--json` is for tools.

`unknown_setting` is shown by `eider check`, `build` and `run` as well, so that a misspelled setting doesn't go unnoticed.

## Debugging

`-g` lets gdb and lldb show your `.ei` files, lines and variables. [Debugging](../guide/debugging.md) shows how to use them.

### Sanitizers

Eider's own checks stop a program at an overflow or a bad index. They can't see inside C code that you link, or into `unsafe` blocks. If
your program has either and crashes or gives wrong results, a sanitizer finds the place:

```sh
eider run -g --sanitize          # memory errors: use after free, reads past the end, leaks
eider run -g --race              # two threads that use the same memory without a lock
```

| Option | Finds, in your program and in C code built with it |
|---|---|
| `--sanitize=address` | use of freed memory, access outside an allocation, double free, leaks when the program ends |
| `--sanitize=undefined` | undefined behaviour in C code only: Eider's own checks cover your program |
| `--sanitize` | both of these |
| `--sanitize=thread`, or `--race` | data races; can't be combined with `address` |

They work with `run`, `test` and `build`, and need a clang or gcc that has the sanitizer. On Windows there is no thread sanitizer.

A program with a sanitizer is several times slower and larger, so don't ship it. It also needs more stack: if deep recursion fails
only here, set `EIDER_MAIN_STACK` to a larger number of bytes than the 8 MiB it has. A leak that is reported after `Task.catch`
contained an error is expected; `ASAN_OPTIONS=detect_leaks=0` turns the leak check off.

## The cache

Eider keeps the compiled parts of your programs, so that after a change only the changed parts are compiled again, and a program that did
not change starts at once. Most of the time of a build goes into clang's optimization, which is why `run` and `test` leave it out.

The cache is in `~/.cache/eider` and stays below 5 GiB by itself.

```sh
eider cache size        # how much is there
eider cache clean       # delete everything
eider cache trim        # apply the size limit now
```

You need `clean` in one case: after you changed a C library or a header of your system. Eider knows those only by name. A library in a
directory that you gave with `-L` in `EIDER_CFLAGS` is checked by its content.

## Look inside

These help with a question about the code, or with writing a tool.

| Command | Shows |
|---|---|
| `eider caps <file>` | which package uses which capability, and where first ([Capabilities](../guide/capabilities.md)) |
| `eider reach <file>` | every function that the program can call |
| `eider expand <file> [<name>]` | the code that `@[derive(...)]` and `comptime for` made ([Reflection](../reference/reflection.md)) |
| `eider emit-header <file>` | the C header for your `export fn`s |
| `eider emit-llvm <file>` | the LLVM code of the program |
| `eider ide <file>` | names, types and references as data, for editors. `--overlay <path> <file>` reads `<path>` from another file, for unsaved text |
| `eider lex`, `parse`, `ir <file>` | the steps inside the compiler: tokens, syntax tree, typed code |
| `eider interpret <file>` | runs `main` without making a program; only `print` works |

How to bring code from an older version up to date: [Upgrading Eider](compatibility.md).

## Exit codes

| Code | Meaning |
|---|---|
| 0 | it worked |
| 1 | errors in the code, a failed test, a denied lint, or a file that `fmt --check` would change |
| 2 | the command was used wrongly, or a file can't be read |
| 3 | clang or the linker failed; the message says at what |
| 101 | your program stopped at a runtime error |
| other | `eider run` passes on the exit code of your program; 128 + n when signal n ended it |

## Environment variables

Most people need none of these.

| Variable | Meaning |
|---|---|
| `EIDER_LLVM_CC` | the clang that builds programs, version 17 or newer (default `clang`, on Windows the one that Eider installed, if it did). Set it when yours has another name, such as `clang-19` |
| `CC` | the C compiler that links programs (default `cc`, on Windows `clang`) |
| `WASM_CC` | the clang for `--wasm` (default `clang`) |
| `EIDER_CFLAGS` | more options for the C compiler and the linker, separated by spaces, such as `-L/opt/lib` |
| `EIDER_CACHE` | another directory for the cache, or `off` |
| `EIDER_CACHE_MAX` | its size limit, such as `10G` (`0`: no limit). Default: `5G`, or a quarter of the free space if that is less |
| `EIDER_JOBS` | how many parts to compile at once (default: one per CPU). The option `-j <n>` does the same for one command |
| `EIDER_SYSROOT` | where `--target` finds the C library of the other system ([Static executables](cross.md)) |
| `EIDER_HOME` | where downloaded packages are (default `~/.eider`) |
| `EIDER_MANIFEST` | `0`: check the whole program again even if no file changed |
| `TMPDIR` | a directory for temporary files |

For the ones about the `eider` command itself, see [its settings](eider.md#settings).

## Next

- [Testing](../guide/testing.md) and [Debugging](../guide/debugging.md): the guides for these tasks.
- [Error codes](../reference/errors.md): every error with an example and its solution.
- [The profiler](profiler.md): when the program is right but slow.
