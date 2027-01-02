# Getting started

Eider is a fast, memory-safe language built on LLVM, for services, tools and systems programs. This page installs it, runs a first
program and adds a first library. It takes about five minutes.

> **Warning:** Eider is alpha. A new minor version can break your code ([Compatibility](../tooling/compatibility.md)). Do not use it in
> production yet.

## Why Eider

- **Memory-safe, without a garbage collector.** Safe code can't use freed memory, read out of bounds or have a data race, and there are
  no lifetimes to write ([Memory safety](memory-safety.md)).
- **Mistakes stop the program.** Integer overflow, an index out of bounds and division by zero are caught in every build, release builds
  too. There is no null, and a `match` has to handle every case ([Errors](errors.md)).
- **Side effects are in the signature.** A function that opens a file says `uses fs`, and a library can do only what you grant it
  ([Capabilities](capabilities.md)).
- **Concurrency without `async`.** `spawn` starts a task, and tasks share data only through types made for it
  ([Concurrency](concurrency.md)).
- **Errors that carry their fix.** The compiler reports every independent error at once, often with an edit that your editor can apply.
- **One command.** `eider` builds, runs, tests and formats programs, and manages packages and versions of Eider.

## Install

We recommend [mise](https://mise.jdx.dev/getting-started.html): it installs Eider on Linux, macOS and Windows, and keeps it up to date.

```sh
mise use -g github:eider-lang/eider-lang
```

You may need to use `--minimum-release-age 0s` because mise has a 24-hour delay on the latest versions.

Or use the installer for your system, which checks the signature and the checksum of everything it downloads. On Linux and macOS:

```sh
curl -fsSLO https://github.com/eider-lang/eider-lang/releases/latest/download/install.sh
sh install.sh --toolchain
export PATH="$HOME/.eider/bin:$PATH"
```

On Windows, in PowerShell:

```powershell
irm https://github.com/eider-lang/eider-lang/releases/latest/download/install.ps1 -OutFile install.ps1
powershell -ExecutionPolicy Bypass -File install.ps1 -Toolchain
$env:Path = "$env:USERPROFILE\.eider\bin;$env:Path"
```

Eider builds programs with clang. The installer offers to get what is missing; with mise, install it yourself:

| System | Needs |
|---|---|
| Linux, x86-64 or arm64 | clang 17 or newer, git, curl and OpenSSL 3 |
| macOS 11 or newer, Apple silicon | Apple's command line tools: `xcode-select --install` |
| Windows 10 or newer, x86-64 | Git: `winget install Git.Git`. Eider gets its own clang; with mise, run `eider toolchain clang` once |

[The Eider command](../tooling/eider.md) has the details: updates, several versions side by side, and one version per project. To
change Eider itself, or for a system without a release, [build it from source](../tooling/build-from-source.md).

## A first program

```sh
eider new hello
cd hello
eider run
```

```text
hello from eider
```

`eider new` made a package: `eider.toml`, which describes it, and `main.ei`, the program. Replace what is in `main.ei` with this, and
`eider run` it again:

```eider
type Point = { x: i32, y: i32 }

fn main() uses io {
    let name = "Eider"
    print("Hello, {name}!")
    print(Point(3, -4))
    print([1, 2, 3])
}
```

```output
Hello, Eider!
Point { x: 3, y: -4 }
[1, 2, 3]
```

`fn main()` is where the program starts. `print` takes any value, records and lists too, and a string puts values into its text in
braces. `uses io` says that `main` writes output. Without it, the compiler says what is missing and how to fix it:

```eider,compile_fail=E0201
fn greet() {
    print("hi")
}

fn main() uses io {
    greet()
}
```

```text
error[E0201]: call to `print` requires capability `io`
  --> main.ei:2:5
  |
2 |     print("hi")
  |     ^
  fix: at 1:11 delete 0 insert " uses io"
error: 1 error
```

A file on its own runs too: `eider run hello.ei`.

## Commands you will use

| Command | What it does |
|---|---|
| `eider run` | builds the program and runs it (`--release`: optimized); what follows `--` goes to the program |
| `eider build` | makes an optimized native program |
| `eider test` | runs the tests |
| `eider check` | reports the errors without building; the quickest way to see them |
| `eider fmt` | formats the code |

[The compiler](../tooling/compiler.md) has every command and option.

## Test it

Tests are next to the code, in `test` blocks:

```eider
fn average(xs: List[i32]) -> i32 {
    if xs.len() == 0 { return 0 }
    let mut sum = 0
    for x in xs { sum += x }
    sum / (xs.len() as i32)
}

fn main() uses io {
    print(average(List[2, 4, 6]))
}

test "average of a few numbers" {
    assert average(List[2, 4, 6]) == 4
}

test "the average of nothing is 0" {
    assert average(List[]) == 0
}
```

`eider test` runs them and names each one:

```text
test average of a few numbers ... ok
test the average of nothing is 0 ... ok

2 tests, 0 failed
```

Without its first line `average` would divide by zero, and the second test would fail with the message and the line.
[Testing](testing.md) has more: test doubles, tests in files of their own, and tests of what must not compile.

## Add a library

`eider search` looks in the [registry](https://eider-lang.github.io/registry/), and `eider add` adds a package to your project:

```sh
eider add json
```

```text
found json 0.14.0 at https://github.com/eider-lang/eider-json.git
added json 0.14.0 — it uses nothing
locked 1 package(s)
```

Import it by its name:

```eider,ignore
import json

fn main() uses io {
    let text = String.from(r#"{"name": "Eider", "year": 2026}"#).bytes()
    match json.parse(text) {
        Ok(doc) => {
            let name = json.field(doc, doc.root, "name").and_then(|id| json.as_str(doc, id))
            print(String.from_bytes(name.unwrap()).unwrap())
        }
        Err(e) => print(String.from_bytes(json.error_text(e)).unwrap())
    }
}
```

```text
Eider
```

The versions and the content of everything you use are recorded in `eider.lock`: commit it with your code.

### Capability grants

"It uses nothing" means that this JSON parser can't open a file or a connection. A library that needs more says so when you add it:

```sh
eider add http
```

```text
added http 0.14.0 — it uses: clock, fs, io, net, threads (granted)
```

```toml
[deps.http]
git = "https://github.com/eider-lang/eider-http.git"
version = "0.14.0"
uses = ["clock", "fs", "io", "net", "threads"]
```

The compiler holds it to that list on every build. If a later version wants more, `eider update` stops and shows the difference until
you agree. [The package manager](../tooling/eider-pkg.md) has every command, and packages from a Git address or a directory.

## Common errors

| Message | Cause, and what to do |
|---|---|
| `eider: command not found` | The terminal was open before the installation, or the directory isn't on your `PATH`. Open a new terminal; if that doesn't help, see [Installing Eider](../tooling/eider.md) |
| `building a program needs clang` | Eider uses clang to make the finished program. Install it as shown [above](#install) |
| `there is no eider.toml here` | `eider run` without a file needs a project. Go into its directory, make one with `eider new`, or name a file: `eider run hello.ei` |
| `unknown module` (E0804, E0809) | The library isn't added to this project: `eider add <name>` |
| `requires capability` (E0201) | A function does something it doesn't declare, such as printing. Add it to `uses`; the line `fix:` says where |

Every code, such as E0201, has an entry with an example in [Error codes](../reference/errors.md). [Debugging](debugging.md) helps when a program
stops while it runs.

## Next steps

- [A tour of Eider](tour.md): the whole language in small programs you can run.
- [Memory](memory.md): references, `let mut`, `.copy()` and the errors you will meet first.
- [Building services](services.md): HTTP, JSON-RPC and OpenAPI.
- [Coming from another language](coming-from.md): Rust, Go, Zig, C and TypeScript.
- [Editors](../tooling/editors.md): the language server and highlighting.
