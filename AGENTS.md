# Eider for coding agents

Eider is a fast memory safe language based on LLVM. Files end in `.ei`. One command, `eider`, installs toolchains and builds, runs, tests,
formats and packages code. This page is for an agent that sets Eider up and writes Eider, alone or with a user.
To change Eider itself, see [the end](#working-on-this-repository).

**Tell your user before a project depends on it:** Eider is alpha, minor versions can break code, and it is not for production yet.

## What to do without asking, and what to ask

- Go ahead: everything under `~/.eider` (the installer writes nowhere else), new projects, builds, tests.
- Ask first, unless you were already told to: installing system packages (the only step that needs `sudo`), and changing the user's
  shell profile or `PATH` (`--modify-path`).
- Show the user what a dependency may do. `eider add` prints the capabilities it grants, such as `net` or `fs`.
- When the installer says `refusing`, stop and tell the user. A signature or checksum did not match. Do not work around it.

## Install

**1. See what is there.** If this prints a version, go to [Start a project](#start-a-project).

```sh
export PATH="$HOME/.eider/bin:$PATH"
eider --version
```

**2. Install `eider` and the newest toolchain.** No GitHub account is needed. Running it again updates.

**With mise, the preferred way**, when `mise --version` works. When it doesn't, offer it to the user: installing
[mise](https://mise.jdx.dev/getting-started.html) changes their shell profile, so ask first, and otherwise use Eider's installer below.

```sh
mise use -g github:eider-lang/eider-lang
```

You may need to use `--minimum-release-age 0s` because mise has a 24-hour delay on the latest versions.

`mise upgrade github:eider-lang/eider-lang` updates it later. (A bare `mise upgrade` updates all of the user's tools.) In a shell where mise is not active, write `mise exec -- eider ...`. mise does not look for clang and git: check for
them yourself (step 3).

**With Eider's installer**, on Linux and macOS:

```sh
curl -fsSLO https://github.com/eider-lang/eider-lang/releases/latest/download/install.sh
sh install.sh --toolchain
export PATH="$HOME/.eider/bin:$PATH"
```

On Windows, in PowerShell (Git Bash is not needed):

```powershell
irm https://github.com/eider-lang/eider-lang/releases/latest/download/install.ps1 -OutFile install.ps1
powershell -ExecutionPolicy Bypass -File install.ps1 -Toolchain
$env:Path = "$env:USERPROFILE\.eider\bin;$env:Path"
```

The installer looks for what Eider needs: git, clang 17 or newer (on Windows Eider downloads its own, 180 MB), and on Linux curl and OpenSSL 3. Without a terminal it does not
ask; it prints what is missing with the command that installs it.

**3. Install what is missing**, when it printed something. That changes the system, so ask your user first. Then either run
the printed command, or run the installer again and let it do that:

| System | Command | What it does |
|---|---|---|
| Linux | `sh install.sh --toolchain --deps` | uses the system's package manager (apt, dnf, zypper, pacman or apk), with `sudo` when you are not root |
| macOS 11 or newer | `xcode-select --install` | opens a window that the user has to confirm; run the installer again after it |
| Windows 10 or newer, x86-64 | `powershell -ExecutionPolicy Bypass -File install.ps1 -Toolchain -Deps` | installs Git with winget, which may ask for an administrator; the clang comes with the toolchain |

With another package manager, install clang, git, curl and OpenSSL 3 yourself. When the distribution's clang is older than 17,
install a newer one beside it; `export EIDER_LLVM_CC=clang-18` names it.

Each command of an agent often runs in a new shell. Then set `PATH` in each one, or call `~/.eider/bin/eider` (on Windows
`$env:USERPROFILE\.eider\bin\eider.exe`). With the user's consent, `--modify-path` (`-ModifyPath`) makes it permanent.

**4. Check that it works.** The last line must be `5050`.

```sh
mkdir -p /tmp/eider-check && cd /tmp/eider-check
cat > sum.ei <<'EOF'
fn main() uses io {
    let mut total = 0
    for n in 1..101 { total += n }
    print(total)
}
EOF
eider run sum.ei
```

| Problem | What to do |
|---|---|
| `needs clang`, or a link error | Step 3. `eider check` works without clang; `run`, `test` and `build` don't. |
| `cannot check the signature` | Install OpenSSL 3 or minisign (step 3). |
| GitHub's rate limit (403 or 429) | Set `GH_TOKEN`, or wait an hour. |
| No release for this system | There are releases for Linux and macOS on x86-64 and arm64, and Windows on x86-64. |
| A project needs another Eider version | `eider toolchain install 0.14`, or set `EIDER_AUTO_INSTALL=1`. `eider toolchain show` says which one is used and why. |

To remove Eider, delete `~/.eider`, and the line in the shell profile if you added one.

## Start a project

```sh
eider new hello && cd hello     # also --template lib, service (HTTP) or wasm
eider run
eider test
```

`eider.toml` describes the package. `eider.lock` pins its dependencies; commit it for a program.

## Work on code

After each change:

```sh
eider check --json main.ei      # one JSON object per error; nothing is built
eider test                      # every `test` block of the package
eider fmt --write .             # the standard layout
eider lint main.ei
```

An error has a `span`, a `message`, mostly a `help`, and often a `fix`: at `at`, delete `delete` characters and insert `insert`.
Apply the fix, or do what `help` says, then check again. All independent errors come at once. The codes are explained in
[errors.md](docs/site/reference/errors.md).

```json
{"error":"E0308","span":{"file":"main.ei","line":5,"col":11},"message":"can't call `push` on `names` while `first` refers into it",
 "help":"...","fix":{"at":{"line":4,"col":25},"delete":0,"insert":".copy()"}}
```

A running program that breaks a rule (overflow, an index out of bounds, a failed `assert`) stops with a message and exit code 101.

## Write Eider

This program compiles, and shows what other languages do differently. `eider test` runs its test.

```rust
//! A tour of the parts that differ from other languages.
import std.fs
import std.ioerror

/// Records have positional constructors; there is no `new` and no `null`.
type Item = { name: String, count: i32 }

/// Variants; a `match` handles every one.
type Cmd = | Add(item: Item) | Clear

impl Item {
    fn label(self) -> String { "{self.name} x{self.count}" }
}

fn apply(inout items: List[Item], c: Cmd) {
    match c {
        Add(i) => items.push(i)
        Clear => { items = List[] }
    }
}

/// `?` returns the error to the caller; opening a file needs `uses fs`.
fn size(path: String) -> Result[usize, ioerror.Error] uses fs {
    let data = fs.read(path.bytes())?
    Ok(data.len())
}

fn main() uses io, fs {
    let mut items: List[Item] = List[]
    apply(inout items, Add(Item(String.from("tea"), 2)))
    for i in items { print(i.label()) }
    let first = if items.len() > 0 { Some(items[0].count) } else { None }
    match first {
        Some(n) => print("first: {n}")
        None => print("empty")
    }
    match size(String.from("/no/such")) {
        Ok(n) => print("{n} bytes")
        Err(e) => print("error: {e}")
    }
}

test "add and clear" {
    let mut items: List[Item] = List[]
    apply(inout items, Add(Item(String.from("tea"), 2)))
    assert items.len() == 1
    assert items[0].label() == String.from("tea x2")
    apply(inout items, Clear)
    assert items.len() == 0
}
```

- `"text"` is a `str`, a constant. Text made at run time is a `String`: `String.from("text")`, or a literal with `{...}` in it.
- `let` is read-only and `let mut` can change. A variable bound to part of a value refers into it; `.copy()` makes it independent.
- There are no lifetimes, no `&`, no `null`, no exceptions and no `async`.
- A function names its side effects after the result type: `uses io, fs, net, clock, threads`. Its callers need them too.
- `inout` marks a parameter that the function changes, and is written at the call as well.
- Numbers never convert by themselves: `n as i64`. Overflow stops the program; `+%` wraps.
- No macros. Generics use brackets: `List[i32]`, `fn largest[T: Ord](xs: List[T])`.

Don't guess at the rest. Look it up:

| For | Read |
|---|---|
| The language in running code | [tour](docs/site/guide/tour.md) |
| Coming from Rust, Go, Zig, C or TypeScript | [coming from](docs/site/guide/coming-from.md) |
| Files and connections | [files and connections](docs/site/guide/files-and-connections.md) |
| Memory, errors, concurrency, tests | [memory](docs/site/guide/memory.md), [errors](docs/site/guide/errors.md), [concurrency](docs/site/guide/concurrency.md), [testing](docs/site/guide/testing.md) |
| The standard library | the source with its doc comments: `std/` in the toolchain that `eider toolchain show` names |
| Every command and option | `eider help`, `eider eiderc --help`, `eider eider-pkg --help` |

Outside a checkout, put `https://raw.githubusercontent.com/eider-lang/eider-lang/main/` before a path. The pages on `main` can be ahead
of the installed release; `https://raw.githubusercontent.com/eider-lang/eider-lang/v<version>/` has those of a release.

## Add a dependency

```sh
eider add json --git https://github.com/eider-lang/eider-json.git --version 0.14.0
eider tree
```

It fetches the package, grants it the capabilities it uses, prints them, and pins it in `eider.lock`. Then `import json`. Each library's README has
examples; the [list](README.md#libraries) covers HTTP, TLS, PostgreSQL, JSON, AWS and more.

From 0.11.4 on, names are enough: `eider search postgres`, `eider add postgres`
([the registry](docs/site/tooling/eider-pkg.md#the-registry)).

- `eider add <name> --confirm` asks before it grants; `--no-grant` adds the package without granting anything.
- Error E0204 means that a package uses more than it was granted. Tell the user what it wants before you run `eider grant`.
- `eider fetch` gets what a cloned project needs.

## Report a problem

An error message that misled you is a bug worth reporting, with the smallest program that shows it: [issues](https://github.com/eider-lang/eider-lang/issues).
Ask your user before you post anything from their code. For a security problem, follow [SECURITY.md](SECURITY.md) instead.

## Working on this repository

Read [HANDOFF.md](HANDOFF.md) for how the compiler, its library and its tests fit together, [LAYERS.md](LAYERS.md) for what may depend on what, and
[docs/decisions.md](docs/decisions.md) for why things are as they are.

Before you propose or add a feature, check it against [TENETS.md](TENETS.md): it says what belongs in the language, in std, in the tools and in a
library.

```sh
sh scripts/previous.sh fetch            # the last release builds the compiler: seconds in place of minutes
scripts/ei run examples/warehouse.ei    # builds the compiler of this checkout, and runs a program with it
sh scripts/verify.sh                    # the tests whose inputs changed; must end with ALL GREEN
sh scripts/before-push.sh               # before every push: the quick checks, in about a minute
```

Extend the test that covers an area before you add a new one. A change of behaviour comes with its docs, a line in `CHANGELOG.md` and,
when it settles a question, one in `docs/decisions.md`.
