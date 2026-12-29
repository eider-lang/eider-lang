<div align="center">

<h1><picture>
  <source media="(prefers-color-scheme: dark)" srcset="branding/logo-dark.svg">
  <img src="branding/logo.svg" alt="Eider" width="340">
</picture></h1>

**A fast, memory-safe language built on LLVM.**

[Get started](#get-started) · [Guide](docs/site/guide/getting-started.md) · [Tour](docs/site/guide/tour.md) · [Examples](#examples) · [Libraries](#libraries) · [For coding agents](AGENTS.md)

</div>

> [!WARNING]
> **Eider is alpha.** The language, the standard library and the tools still change, and a new minor version can break your code
> ([what to expect](docs/site/tooling/compatibility.md)). The safety checks are tested hard but may still have gaps, and nothing here,
> TLS included, has had an outside security audit.
> **Do not use it in production yet.**

Eider (say *EYE-der*) is a general-purpose language for services, tools and systems programs. It compiles to native code through LLVM,
and to WebAssembly.

- **Memory-safe.** Safe code can't use freed memory, read out of bounds or have a data race. There is no garbage collector, and there
  are no lifetimes to write.
- **Mistakes stop the program.** Integer overflow, an index out of bounds and division by zero are caught in every build, release
  builds too. There is no null, and a `match` has to handle every case.
- **Side effects are in the signature.** A function that opens a file says `uses fs`. A dependency can do only what your `eider.toml`
  grants it, so a parser can't open a socket behind your back.
- **Concurrency without `async`.** `spawn` starts a lightweight task, and tasks share data only through types made for it.
- **Errors that carry their fix.** The compiler reports every independent error at once, often with an edit that your editor or
  coding agent can apply (`--json`).
- **Tested for safety first.** Every release runs its memory-safety suite on Linux, macOS and Windows, and parts of the C core are
  model checked. The record is published [with each release](https://github.com/eider-lang/eider-lang/releases/latest).

## Get started

The preferred way, on Linux, macOS and Windows, is [mise](https://mise.jdx.dev/getting-started.html), which also keeps Eider up to date:

```sh
mise use -g github:eider-lang/eider-lang
```

mise offers a new release about a day after it is published. To get the latest version before that, you may need a flag:
`mise use -g --minimum-release-age 0s github:eider-lang/eider-lang`.

`mise upgrade github:eider-lang/eider-lang` updates it later. mise does not install the programs Eider needs: [see below](#requirements).

Without mise, use Eider's own installer. On Linux and macOS:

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

With either, start a project:

```sh
eider new hello
cd hello
eider run
eider test
```

### Requirements

Eider's installer checks the signature and the checksum of what it downloads, looks for these programs, and offers to
install what is missing (`--deps`, on Windows `-Deps`, does it without asking). With mise, install them yourself:

| Platform | Needs |
|---|---|
| Linux x86-64 and arm64 | clang 17 or newer, git, OpenSSL 3 |
| macOS 11 or newer, Apple silicon and Intel | Apple's command line tools: `xcode-select --install` |
| Windows 10 or newer, x86-64 | LLVM-MinGW and Git: `winget install MartinStorsjo.LLVM-MinGW.UCRT Git.Git` |

The Linux arm64 release is cross-compiled and less tested than the others. On macOS and Windows each task is an operating-system
thread for now ([#179](https://github.com/eider-lang/eider-lang/issues/179)).

## Examples

### A bug that doesn't compile

Growing a list can move it in memory, so a reference into it must not be used afterwards. This program is rejected:

```rust
fn main() uses io {
    let mut names: List[String] = List.new()
    names.push(String.from("ada"))
    let first = names[0]
    names.push(String.from("grace"))
    print(first)
}
```

```text
error[E0308]: can't call `push` on `names` while `first` refers into it
  help: `first` is used after this change, which may free, move or replace what it refers to;
        use it before the change, or bind a copy with `.copy()`
  fix: at 4:25 delete 0 insert ".copy()"
```

### Tests next to the code

```rust
fn average(xs: List[i32]) -> i32 {
    let mut sum = 0
    for x in xs { sum += x }
    sum / (xs.len() as i32)
}

test "average of a few numbers" {
    assert average(List[2, 4, 6]) == 4
}

test "the average of nothing is 0" {
    assert average(List[]) == 0
}
```

The second test finds a real bug, and `eider test` says where:

```text
test average of a few numbers ... ok
test the average of nothing is 0 ... FAILED
    division by zero (average.ei:4)
```

### A hundred tasks, one total

A `Mutex` holds the value it protects, so there is no way to reach the total without the lock.

```rust
fn main() uses io, threads {
    let total = Mutex.new(0)
    let mut tasks: List[Task[()]] = List.new()
    for n in 1..101 {
        tasks.push(spawn(|| -> () { total.update(|t| t + n) }))
    }
    for t in tasks { t.join() }
    print(total.get())    // 5050
}
```

### An HTTP service

`eider new api --template service` writes this service. Its test calls the router without opening a socket.

```rust
fn app() -> router.Router {
    let mut r = router.new()
    r.get("/hello/:name", |q: http.Request| -> http.Response {
        http.respond(200, "text/plain", q.param("name").unwrap())
    })
    r
}

test "hello" {
    let c = testing.client(router.handler(app()))
    let r = c.get("/hello/eider")
    assert testing.is(r, 200, "text/plain")
}
```

```sh
eider new api --template service && cd api
eider fetch     # gets eider-http and writes eider.lock
eider test
```

## Libraries

They are written in Eider and live in repositories of their own. Like the language, they are alpha.

| Area | Libraries |
|---|---|
| Web services | [eider-http](https://github.com/eider-lang/eider-http), [eider-openapi](https://github.com/eider-lang/eider-openapi), [eider-rpc](https://github.com/eider-lang/eider-rpc), [eider-template](https://github.com/eider-lang/eider-template) |
| Security | [eider-tls](https://github.com/eider-lang/eider-tls) (TLS 1.3), [eider-auth](https://github.com/eider-lang/eider-auth) (JWT, OAuth 2, OpenID Connect) |
| Databases | [eider-postgres](https://github.com/eider-lang/eider-postgres), [eider-sql](https://github.com/eider-lang/eider-sql) (queries checked against your schema), [eider-kv](https://github.com/eider-lang/eider-kv) (embedded key-value store) |
| Data formats | [eider-json](https://github.com/eider-lang/eider-json), [eider-toml](https://github.com/eider-lang/eider-toml), [eider-proto](https://github.com/eider-lang/eider-proto), [eider-markdown](https://github.com/eider-lang/eider-markdown), [eider-compression](https://github.com/eider-lang/eider-compression) |
| Cloud | [eider-aws](https://github.com/eider-lang/eider-aws), [eider-smithy](https://github.com/eider-lang/eider-smithy) |
| Programs and operations | [eider-command](https://github.com/eider-lang/eider-command) (command lines), [eider-logging](https://github.com/eider-lang/eider-logging), [eider-tracing](https://github.com/eider-lang/eider-tracing) |
| Built with Eider | [eider-alloy](https://github.com/eider-lang/eider-alloy) (desktop apps, a prototype), [eider-bao](https://github.com/eider-lang/eider-bao) (a JavaScript runtime, early), [a shopping service](https://github.com/eider-lang/eider-example-shopping-service) |

## Tools

The `eider` command builds, runs, tests, formats and documents code, manages packages and installs toolchains. There is a
[language server](https://github.com/eider-lang/eider-analyzer), a [tree-sitter grammar](https://github.com/eider-lang/tree-sitter-eider)
([editor setup](docs/site/tooling/editors.md)) and a [profiler](https://github.com/eider-lang/eider-profiler) with flame graphs.

## Repository

| Directory | Contents |
|---|---|
| [`compiler/`](compiler/) | The compiler, written in Eider |
| [`std/`](std/) | The standard library |
| [`packages/`](packages/) | The `eider` command, the package manager, the documentation generator, the fuzzer and crypto |
| [`core/`](core/) | The small C core and runtime under every program ([contract](core/ABI.md)) |
| [`docs/`](docs/) | The guide, the reference and the design notes |
| [`examples/`](examples/) | Small programs |
| [`tests/`](tests/), [`proofs/`](proofs/) | The test suites and the proofs |

Building from source needs only a C compiler, because the compiler is committed as WebAssembly:
[Getting started](docs/site/guide/getting-started.md#build-the-toolchain). What is implemented, how it is verified and the known limits
are in [docs/overview.md](docs/overview.md).

## Issues and license

Bug reports and ideas are welcome in [issues](https://github.com/eider-lang/eider-lang/issues). A safe program that breaks memory safety is
a bug in Eider whatever the cause: [SECURITY.md](SECURITY.md) says what is promised and how to report it.

Copyright 2026 klxdev. Eider is licensed under the [Apache License 2.0](LICENSE). Material from other projects, such as test data and
code generated from their definitions, stays under its own license.
