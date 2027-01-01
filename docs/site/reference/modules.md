# Modules and packages

Read this page to split a program over several files, to use a library, or to find out why an import doesn't resolve.
Every `.ei` file is a *module*. A module uses another with `import`, and sees every item of it that is not marked `private` or `internal`.
A *package* is a directory with an `eider.toml`: a program or library with a name, a version and dependencies.

```eider
import std.strings

fn main() uses io {
    print(strings.repeat("ab", 3))
}
```

```output
ababab
```

This page has the exact rules. The [tooling page on packages](../tooling/eider-pkg.md) shows how to start a package and
add, update and remove libraries.

## Imports

An import names a module by its *path*: identifiers joined by `.`. Paths name modules, never
files:

| Import | Names |
|---|---|
| `import std.fs`, `import core.sys` | a module of the toolchain's `std` or `core` |
| `import json` | the entry module of the package `json` (a dependency, or this package) |
| `import json.stream` | the module `stream.ei` of the package `json` (`a.b.c`: its file `b/c.ei`) |
| `import app.util` | in the package `app`: its own module `util.ei`, by the package's name |
| `import util`, `import lib.geo` | in a file that is in no package: the file `util.ei` (`lib/geo.ei`) beside it |
| `import std` | the package namespace (below) |

The module is then named by its *alias*: the name after `as`, or by default the path's last
segment (`fs` for `std.fs`, `json` for `json`, `stream` for `json.stream`). A module's public
items are used as `alias.Name`: `fs.read(path)`, `geo.Point(1, 2)`, `geo.North`, and in
types and patterns (`geo.Shape`, `geo.Circle(r) => ...`). A local variable may have an
alias's name; inside its scope `x.f` then means the variable's field. Use sites always stay
qualified: no import brings a module's names in unqualified, so no import can make two
names collide.

```text
import = "import" path ["as" name]
       | "import" path "." "{" member {"," member} [","] "}"
       | "import" string ["as" name]                      (deprecated)
member = path ["as" name]
path   = name {"." name}
```

A group imports several modules that share a prefix, each with its own alias; it may span
lines:

```eider
import std.{
    strings,
    fs as files,
}

fn main() uses io, fs {
    print(strings.repeat("ab", 3))
    print(files.exists("no-such-file".bytes()))
}
```

```output
ababab
false
```

Imports may appear anywhere among the items of a file and may form cycles: two modules may
import each other. A module imported several times, by different files, paths or aliases,
is loaded once. Package and module names are identifiers (and not keywords).

**The package namespace.** `import std` (or `import core`) binds one name, `std`, to the
whole package: `std.strings.repeat(...)`, `std.time.Duration` in a type. A module behind the
namespace is loaded on its first use, so a program loads, and `eider caps` and the editor
report, only the modules it actually uses. Importing `std` and `std.strings` both is fine:
they name the same module. A namespace use names exactly one module, then an item of it.

```eider
import std

fn main() uses io {
    print(std.strings.repeat("-", 5))
}
```

```output
-----
```

**Style.** Import the modules a file uses heavily directly (`import std.{bytes, fs}`, then
`bytes.eq(...)`), and reach occasional ones through the namespace (`std.time.mono_ms()`), so the
import list stays a short, honest inventory.

**Errors.** A module that doesn't exist is E0804 ("unknown module `std.nope`"), also when
the namespace names it; a first segment that is neither this package nor one of its
dependencies is E0809 (its help says `import app.util` when you meant one of your own
modules); a package that names itself as a dependency is E0812; an alias that already names
another module is E0813:

```eider,compile_fail=E0804
import std.nope

fn main() {}
```

```eider,compile_fail=E0813
import std.fs
import std.io as fs

fn main() {}
```

There are no wildcard imports (`import std.*`) and no `from` forms (`import bytes from
std`): name the modules, group them, or import the namespace (E0001, whose help says so).

**The quoted form** `import "std/fs"`, `import "lib/geo.ei"` is deprecated but still works: a string with a `.` or a leading `/`
is a file relative to the importing file;
anything else is a package path (`"json/stream"`), with the default alias the file's stem.
Write the dotted form (`import std.fs`); only an import that has none, such as
`"../lib/geo.ei"` from a file in no package, needs the quoted one.

## Visibility

Everything is public unless it says otherwise. Two words narrow that:

| Write | Who can use it |
|---|---|
| `fn load()` | everyone |
| `internal fn load()` | the modules of the same package |
| `private fn load()` | this file |

The words go before a function, type, trait, constant or `attr`. Before a field, or a method or constant in an `impl`, `private`
means the type itself: only its own `impl` blocks, in the file that declares it, can use the member.

```eider
type Account = { owner: String, private cents: i64 }

impl Account {
    fn open(owner: String) -> Account { Account(owner, 0) }
    fn deposit(inout self, cents: i64) {
        assert(cents > 0)
        self.cents += cents
    }
    fn balance(self) -> i64 { self.cents }
}

fn main() uses io {
    let mut a = Account.open("Ada".to_string())
    a.deposit(250)
    print("{a.owner} has {a.balance()}")
}
```

```output
Ada has 250
```

No other code can write `a.cents = -1`, so a balance is always the sum of its deposits. That is what `private` is for: a rule
that only the type has to keep.

```eider,compile_fail=E0801
type Account = { owner: String, private cents: i64 }

fn main() uses io {
    let a = Account("Ada".to_string(), 0)
    print(a.cents)
}
```

- **A record with a field you can't use can't be made with `Account(...)`** either: call a function of the type. The same goes
  for naming the field in a pattern; `..` is always fine.
- **The value as a whole works as before**: `==`, `copy`, `print`, derived traits and [reflection](reflection.md) (so also
  `json.encode`) include private fields.
- **An enum's variants and a trait's methods** are as visible as the enum or trait, and take no word of their own. Neither does an
  `impl`, a `test` or an `export fn`.
- **Tests** can use everything in the program.
- **What you show must be usable**: when another module uses `fn load() -> Row` and `Row` is private, that is E0801 at the
  declaration. Make `Row` as visible as `load`.
- `private` and `internal` are words only in these places; a variable or function can have the name.

Files that belong to no package (no `eider.toml`) count as one package when they are in the same directory. Generated
documentation (`eider doc`) lists public items only.

```eider,ignore
// geo/util.ei
internal fn scaled(n: i64) -> i64 { n * 10 }   // geo.ei may call it; a package that depends on geo may not
```

```eider,compile_fail=E0801
import std.strings

fn main() uses io {
    print(strings.empty())
}
```

(`strings.empty` is a private helper of std/strings.)

### `pub` in older code

Before 0.14 it was the other way round: everything was private unless it said `pub`. `pub` is now an error that says what to
write:

| Before 0.14 | Now |
|---|---|
| `pub fn load()` | `fn load()` |
| `pub(pkg) fn load()` | `internal fn load()` |
| `fn load()` | `private fn load()` |

## The `module` line

A file may start with `module name` or `module a.b.c`. The line is accepted for
compatibility and ignored: a module's name is its file (or its path in its package), not
what the line says.

## Module identity

Every module of a program has one identity, and two different files may not share one
(E0808):

- A file in a package is identified by (package name, path inside the package without
  `.ei`), which is also how it is imported: `json.encode` and `app.encode` are different
  modules, so two packages may each have a `util.ei`.
- A file in no package is identified by its file stem. Two such files with one stem in a
  program, `a/util.ei` and `b/util.ei`, are E0808 (rename one, or put them in packages).

Files are told apart by their real path (symlinks resolved), so different paths to one
file are one module.

## Packages: `eider.toml`

A file belongs to the package of the nearest `eider.toml` in its directory or above it. The
manifest names the package and its dependencies:

```toml
[package]
name = "warehouse"        # lowercase letters, digits, _; not `core` or `std`
version = "0.1.0"         # MAJOR.MINOR.PATCH
entry = "warehouse.ei"    # what `import warehouse` loads (default: <name>.ei)
main = "main.ei"          # what `eider build` and `eider run` compile (optional)
eider = "0.14"            # the Eider version it needs (optional; the forms are below)

[deps.json]               # one table per dependency, named like the package
path = "../json"          # a local directory ...
uses = []                 # capabilities granted to it (default: none)

[deps.http]
git = "https://example.com/http.git"   # ... or a git repository
version = "1.2.0"                      # minimum version (tag v1.2.0 or 1.2.0), or rev = "<commit>"
uses = ["net", "io"]
```

`sandbox = true` under `[package]` builds the package's programs with the
[runtime sandbox](capabilities.md#the-runtime-sandbox-opt-in), as `eider build --sandbox`
does. It counts for the package of the entry file only.

An import `P` or `P.path` is allowed when P is the importing file's own package or a direct
dependency of it (`[deps.P]` in its `eider.toml`); otherwise it is E0809, whose help gives
the `eider add` command (or `import P.<module>` when you named one of your own modules
without the package's name). A file in no package imports no packages but `std` and
`core`: there `import json` is the file `json.ei` beside it. A first segment that is both
the package's own name and a dependency's is E0812.

`std.*` and `core.*` are always available: they come with Eider. `std` and `core` alone are their
namespaces.

Visibility is per package: a program sees its own dependencies, and each dependency sees
its own (from its own `eider.toml`). The capability grants in `uses` are checked at each
import edge (E0204, see [Capabilities](capabilities.md#grants-to-packages)).

## Resolution: `eider.lock`

You don't edit `eider.lock`, but commit it: with it, everyone builds with the same versions. Where each dependency lives is in
`eider.lock`, which `eider fetch` writes for the
whole dependency graph next to the root package's `eider.toml` (the root is the entry
file's package):

```toml
# eider.lock: written by `eider-pkg`. Do not edit.
version = 1

[[package]]
name = "json"
version = "0.1.0"
source = "path+../json"
deps = []
grants = []

[[package]]
name = "http"
version = "1.2.0"
source = "git+https://example.com/http.git#89abcdef0123456789abcdef0123456789abcdef"
hash = "sha256-aaaabbbbccccddddeeeeffff00001111222233334444555566667777888899990"
deps = ["json"]
grants = ["net", "io"]
```

The compiler reads it to find a package's directory:

- a `path+<dir>` source is `<dir>`, relative to the lock file;
- a `toolchain+<dir>` source is `<dir>` below the toolchain's root (`toolchain+packages/crypto`: a package the toolchain ships);
- a `git+` source is `.vendor/<name>` beside the lock when that directory exists, else the
  package store, `$EIDER_HOME/pkg/<name>-<the first 16 hex digits of the hash>`
  (`EIDER_HOME` defaults to `~/.eider`).

No lock, no entry for the package, a missing directory, or an `eider.toml`/`eider.lock`
that doesn't parse is E0810, whose fix is to run `eider fetch`. Building never
touches the network. `eider fetch` checks each package against its hash.

### The Eider version a package needs

`eider` in `[package]` says which toolchain the package needs, in one of three forms (the plain form, a
floor, a floor and a ceiling; a floor may name a patch):

| Form | Accepts |
|---|---|
| `eider = "0.14"` | exactly 0.14.x |
| `eider = ">=0.10"` | 0.10 and every later toolchain (a floor) |
| `eider = ">=0.10, <0.12"` | from 0.10 up to, not including, 0.12 (a floor and a ceiling) |
| `eider = ">=0.10.3"` | 0.10.3 and every later toolchain (a floor that names a patch: the package needs what 0.10.3 added) |
| `eider = ">=0.10.3, <0.12"` | from 0.10.3 up to, not including, 0.12 |

There are no other operators, and a patch is named only in a floor (`"0.10.3"` and `<0.12.1`
are errors). Before 1.0 a MINOR release may break compatibility, so the
plain form means that MAJOR.MINOR only, and the compiler checks the field on every build: a
package whose `eider` does not accept the running toolchain (`eider version`), or is none
of the three forms, is E0811, reported at 1:1 of the entry file for the entry file's own
package and at the first import that loads a module of any other package. A package without
the field is not checked. When a package with a floor and no ceiling fails to compile on a
toolchain newer than its floor, the first error in it carries a note that names the floor
and the toolchain. See [Releases](../tooling/releases.md).

## eider-pkg

The package commands of `eider` edit `eider.toml`, choose versions and download packages (`eider-pkg` is the program
behind them). Only `search`, `add`, `remove`, `fetch`, `update` and `vendor` may use the network.
[Packages and dependencies](../tooling/eider-pkg.md) explains each with examples.

| Command | Does |
|---|---|
| `eider new <name>`, `eider init [name]` | a new package, in a new directory or in this one |
| `eider search <words>` | finds packages in the registry |
| `eider add <name> [--version V]` | adds a package of the registry, granting it what it uses |
| `eider add <name> --path P [--uses a,b \| --confirm \| --no-grant]` | adds a package in a local directory, the same way |
| `eider add <name> --git URL (--version V \| --rev R) [...]` | adds a package in a git repository, the same way |
| `eider grant <name> <cap,...>`, `eider revoke <name> <cap,...>` | edits what a dependency may use |
| `eider remove <name>` | removes a dependency |
| `eider fetch [--offline] [--grant a,b \| --grant-all]` | downloads what is missing (keeping the lock's versions), narrows grants that shrank and stops on ones that grew, writes `eider.lock` |
| `eider update [--offline] [--grant a,b \| --grant-all]` | the same, choosing versions again |
| `eider vendor` | copies the git packages into `.vendor/` for offline builds |
| `eider tree` | prints the locked graph |
| `eider eider-pkg hash <dir>` | the content hash of a directory |

`-C <dir>` runs in another directory. When packages ask for different versions of one dependency, the lowest version
that satisfies all of them is used. A dependency that uses more than its grant is refused.
