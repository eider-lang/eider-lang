# Packages and dependencies

A package is a directory with an `eider.toml`: your program, or a library that others use. This page shows how to find a library, add it,
keep it up to date and publish your own. It also shows how Eider limits what a library can do on your machine.

```sh
eider search postgres     # find a package
eider add postgres        # use it in this project
```

```text
found postgres 0.14.0 at https://github.com/eider-lang/eider-postgres.git
added postgres 0.14.0 — it uses: clock, fs, io, net (granted)
```

Then write `import postgres` in your code. Commit `eider.toml` and `eider.lock`: with both, everyone builds with the same code.

You need `git` for packages that come from a Git repository, which is where all packages in the registry are.

## Start a package

```sh
eider new warehouse                  # a program
eider new parser --template lib      # a library
```

| Template | What you get |
|---|---|
| `cli` (the default) | a program that prints a line, with a test |
| `lib` | a library with one public function and its test; others write `import <name>` |
| `service` | an HTTP service on [eider-http](https://github.com/eider-lang/eider-http) with one route and a test. Run `eider fetch` in it before the first build, to get the library |
| `wasm` | a WebAssembly module with one function, for `eider build --wasm` ([WebAssembly](../guide/wasm.md)) |

In a directory that you already have, use `eider init`. It writes no file that exists.

## Find a package

`eider search <words>` lists the packages in the [registry](https://eider-lang.github.io/registry/) whose name, address or description
has all the words, with their newest version for your Eider and what each one uses. [Choose a library](../guide/libraries.md) has them
by task.

## Add a package

| The package is | Command |
|---|---|
| in the registry | `eider add postgres`, or with `--version 0.14.0` for one version |
| in a Git repository | `eider add json --git https://github.com/eider-lang/eider-json.git --version 0.14.0` |
| in a Git repository, at a branch, tag or commit | the same with `--rev main` in place of `--version` |
| in a directory on your machine | `eider add geom --path ../geom` |
| part of Eider itself (today `crypto`) | `eider add crypto` |

The name must be the package's own name. `eider add` writes a table into `eider.toml`:

```toml
[deps.postgres]
git = "https://github.com/eider-lang/eider-postgres.git"
version = "0.14.0"
uses = ["clock", "fs", "io", "net"]
```

You can import only packages that your own `eider.toml` names, not the ones that they bring along (E0809).

To remove one: `eider remove postgres`.

## Grants

A library runs with all the rights of your program. If an update of a JSON parser starts to open network connections, you want to know
before it runs. So Eider asks: a library may use only the *capabilities* that you grant it, and the compiler checks that on every build.

| Capability | Allows |
|---|---|
| `io` | the terminal, the environment, the program's arguments |
| `fs` | files |
| `net` | the network |
| `clock` | the time, and waiting |
| `threads` | starting tasks and threads |
| `ffi` | calling C code, which the compiler can't check |

`eider add` grants a package what it uses now, and prints it. Read that line: a parser that needs `net` deserves a question. To
decide first, use `--confirm`, which asks, or `--no-grant`, which adds the package and stops.

**When a new version wants more**, nothing is changed until you agree:

```text
$ eider fetch
eider-pkg: more capabilities than granted (eider.lock is not written):
  logging 0.14.0 now also uses: clock (granted: io)
    first used: clock (logging.ei:333)
to accept: eider fetch --grant logging (or --grant-all)
```

Look at the line it names, then accept with `--grant`, or stay on the version you have. When a new version uses less, the grant gets
smaller by itself, with a note.

**To change a grant by hand**: `eider grant logging clock` and `eider revoke logging clock`. A package that uses something it was not
granted doesn't build (E0204).

**To set limits for the whole project**, add a policy. Every grant that breaks it is refused:

```toml
[policy]
deny = ["ffi"]            # no dependency may call C

[policy.allow]
net = ["http", "rpc"]     # only these may use the network
```

You grant only the packages that you add yourself. Each library's own `eider.toml` grants what it brings along.
[Capabilities](../guide/capabilities.md) has more, also about what grants can't do: they say *which kind* of access, not which file or host.

## Update a dependency

A version in `eider.toml` is the lowest one that you accept, and Eider uses exactly that, unless another package in the project asks
for a higher one. A new release of a library therefore never changes your build by itself.

To move to a newer version, look it up, change the number in `eider.toml`, and fetch:

```sh
eider search json         # shows the newest version
# version = "0.14.0" in [deps.json] of eider.toml
eider fetch
eider test
```

`eider tree` shows what you have now:

```text
$ eider tree
shop 0.1.0
  json 0.14.0
  logging 0.14.0 uses clock,io
```

`eider update` is for what can move without a new number in `eider.toml`: a dependency with `rev = "main"` gets the newest commit
of that branch. `eider fetch` keeps the commits that are recorded in `eider.lock`.

## The lock file

`eider.lock` records the exact commit of every package, also of those that your dependencies bring, and a hash of its files. This is what
it prevents:

- **"It works on my machine."** Everyone, and your CI, builds with the same code.
- **A version that changes later.** If someone moves the tag `v1.2.0` to other code, your build stays with the recorded commit. Files that
  don't fit the recorded hash are refused.

`eider` writes the file; don't edit it. When a build says that a package can't be located (E0810), for example in a new
clone, run `eider fetch`.

## The registry

The [registry](https://github.com/eider-lang/registry) is a list of packages: their versions, their Git addresses, what each uses, and
the hash of its content. The code stays in each package's own repository.

- **Nobody can take over your build with a name.** A name only helps you find a package. `eider.toml` holds the Git address, and that is
  what is built. When several packages have the same name, `eider add` lists them and you choose with `--git`.
- **The first download is checked too.** The first time your project uses a version, its content must have the hash that was published. If
  its tag was moved since, the command stops and changes nothing. After that, `eider.lock` has the hash.
- **It doesn't learn what you use.** `eider` downloads the whole list, and sends no package names.

> **Warning:** a package in the registry has not been reviewed. Look at its code and at what it uses.

A package that isn't in the registry, and one with a `rev`, can't be compared; for a version that is missing in the list, and for one that
its author withdrew, there is a note. Without a connection, `eider` uses the list from the last time.

`EIDER_INDEX` names another list, by address or file, in the same format, for example for the packages of a company. `EIDER_INDEX=off`
turns the registry off.

## Work offline, or keep the code with your project

`eider vendor` copies the dependencies that come from Git into `.vendor/`. Builds use that copy first, so they need no network,
and go on working if a repository disappears. Commit `.vendor/` if you want that for everyone.

`eider fetch --offline` and `eider update --offline` stop with an error where they would need the network.

### Overriding a git dependency

To try a change in a library, use your own checkout of it in place of the released one:

```sh
EIDER_PKG_OVERRIDE=json=../eider-json,http=/src/eider-http eider fetch
```

This works for every package with that name, also for those that a dependency brings. It takes your files as they are, uncommitted changes
too, but not those that Git ignores. Fetch again after each change. The checkout's `version` must be at least the one your project asks for.

> **Note:** run `eider fetch` once more without the variable before you commit `eider.lock`. Otherwise it can record code that only you have.

## Private repositories

For a private repository on GitHub, `eider` uses the token in `GH_TOKEN` or `GITHUB_TOKEN`, or else the one of `gh`, if you are logged in
there. The token is never on a command line and is not saved. Without a token, and for other hosts, Git uses your own setup: a credential
helper, or an SSH address.

## Publish a package

1. **Prepare the release.** `eider.toml` needs a `name`, a `description`, the `version`, and `eider`, the
   [versions of Eider it works with](compatibility.md#say-which-versions-your-package-works-with). Its Git dependencies need a `version`,
   not a `rev`, and none may be a `path`.
2. **Tag it.** The version `1.2.0` is the Git tag `v1.2.0`, in a public repository.

   ```sh
   git tag v1.2.0
   git push origin v1.2.0
   ```

   From now on anyone can use it with `eider add <name> --git <address> --version 1.2.0`.
3. **List it in the registry**, so that `eider search` finds it. In a fork of
   [eider-lang/registry](https://github.com/eider-lang/registry), run this, and open a pull request with the file that it changed:

   ```sh
   python3 registry.py add https://github.com/<owner>/<repository>.git 1.2.0
   ```

A published version never changes. To fix one, release a new version. The registry's README says how to withdraw one.

### Retire a part of your library

You want to rename a function or drop one, and other programs use it. Give them time, one step in each version:

1. **Warn.** Add the new function, keep the old one, and mark it:

   ```eider
   @[deprecated("use `sum`", since = "1.3")]
   fn add(a: i32, b: i32) -> i32 { sum(a, b) }

   fn sum(a: i32, b: i32) -> i32 { a + b }

   fn main() uses io { print(sum(1, 2)) }
   ```

   Whoever updates sees this each time they compile, and their program still works:

   ```text
   warning[deprecated]: `add` is deprecated since 1.3: use `sum`
     --> main.ei:4:17
     |
   4 |     print(maths.add(1, 2))
     |                 ^
     fix: at 4:17 delete 3 insert "sum"
   ```

2. **Make it an error.** In the next version that may break something, add `error = true`. Programs that still use the old name don't compile, and the
   message says what to use.
3. **Remove it** in the version after that.

This works for functions, methods, types, traits, constants, fields and variants. Write what to do instead: when the text is only "use" and
a name with the same parameters and result, editors offer to put it in.

## Check your dependencies

### Known vulnerabilities: `eider audit`

`eider audit` compares `eider.lock` with a collection of security advisories, and says which ones your program can really reach:

```text
$ eider audit --db ../advisories
EIDER-2026-0001 json 1.2.0: reachable
  summary: json.parse overflows the stack on deeply nested arrays
  fixed in: 1.2.4
  the program reaches: json.parse
EIDER-2026-0002 http 0.3.1: present, not reachable
  summary: http.server.listen accepts a request line of any length
  fixed in: no fixed version listed
  the program does not reach: http.server.listen
audited 2 package(s) against 14 advisories: 1 reachable, 1 present but not reachable
```

> **Note:** `eider audit` downloads nothing, and there is no public collection of advisories for Eider yet. You supply a
> directory of files, for example a checkout that your team shares.

It looks in the directory of `--db`, then `EIDER_ADVISORIES`, then `~/.eider/advisories`. Each `.json` file there is one advisory in the
[OSV format](https://ossf.github.io/osv-schema/):

```json
{
  "schema_version": "1.6.0",
  "id": "EIDER-2026-0001",
  "modified": "2026-11-02T10:00:00Z",
  "summary": "json.parse overflows the stack on deeply nested arrays",
  "affected": [
    {
      "package": { "ecosystem": "Eider", "name": "json" },
      "ranges": [
        { "type": "SEMVER", "events": [{ "introduced": "0" }, { "fixed": "1.2.4" }] }
      ],
      "ecosystem_specific": { "functions": ["json.parse"] }
    }
  ]
}
```

- A package is affected when its version is in one of the `ranges`, or in a list `versions`. An advisory with a `withdrawn` date is
  skipped.
- `functions` names the faulty functions, as `<package>.<module>.<function>`; a function in the package's main module leaves out the
  module, and a method is `http.Request.header`. Without this list, the advisory always counts as reachable.
- "Reachable" is on the safe side: it can include code that never runs, and when the compiler can't tell, everything counts.
- `--json` prints one object for each match.

The exit code is 0 when nothing is reachable, 1 when something is, and 2 for an error, such as a missing directory.

### Code that someone read: `eider vet`

`eider vet` answers another question: has someone you trust read the version that we use? The answers are in
`supply-chain/audits.toml`, which you commit with the project. After you have read a package, record it:

```text
$ eider vet certify logging --who "Ada <ada@example.com>"
certified logging 0.14.0 (safe-to-deploy; uses: clock, io) in supply-chain/audits.toml
$ eider vet
vetted 1 package(s)
```

A record counts for one version, with exactly that content, and for the capabilities that it had. When any of these changes,
`eider vet` lists the package again, with the reason:

```text
unvetted: http 0.3.1: granted capability fs was not part of the audit, which covers: io, net
unvetted: toml 0.8.1: no audit record
```

The exit code is 0 when every package has a record, 1 when one has none, and 2 for an error, so you can run it in CI.

`--criteria` says what the audit claims, in your own words (`safe-to-deploy` when you leave it out), and `--notes` adds a remark. To use
the records of another project, name its file. The path starts at the directory of the file that names it, and records that the other
file imports are not read:

```toml
[imports.acme]
path = "../../acme-audits/audits.toml"
```

## eider.toml

```toml
[package]
name = "warehouse"            # lowercase letters, digits and `_`; not `core` or `std`
version = "0.1.0"             # MAJOR.MINOR.PATCH
description = "What it is"    # optional
main = "main.ei"              # the program that `eider run` and `eider build` take
entry = "warehouse.ei"        # what `import warehouse` loads (default: <name>.ei)
eider = "0.14"                # the versions of Eider it works with
sandbox = true                # optional: also hold the finished program to its capabilities (Linux)

[deps.json]                   # one table for each dependency
git = "https://github.com/eider-lang/eider-json.git"
version = "0.14.0"            # or rev = "main": a branch, tag or commit

[deps.geom]
path = "../geom"              # a directory, relative to this file
uses = ["io"]                 # the capabilities granted to it (default: none)

[deps.crypto]
toolchain = true              # the package comes with Eider: nothing to download
uses = ["io"]

[policy]                      # optional: limits for grants
deny = ["ffi"]

[lints]                       # optional: "allow", "warn" or "deny"
unused_uses = "deny"

[build]                       # optional: always build for this target
target = "x86_64-linux-musl"

[ffi]                         # only for a package that calls C
symbols = ["deflate"]         # the C functions it may call
libs = ["z"]                  # the C libraries it links
sources = ["c/*.c"]           # C and C++ files to compile with it

[ffi.windows]                 # also [ffi.linux] and [ffi.macos]: only on that system
libs = ["ws2_32"]

[download.zlib]               # a file to fetch once; `@zlib/...` names what is in it
url = "https://example.org/zlib-1.3.1.tar.gz"
sha256 = "9a93b2b7dfdac77ceba5a558a580e74667dd6fede4585b91eefb60f03b72df23"
```

An unknown table or key is an error with its line, so a typing mistake is found. (`eider check`, `build` and `run` warn about it.)

```text
eider-pkg: /home/me/shop/eider.toml:3:1: unknown key `package.verison`
```

Strings are written in double quotes; the other string forms of TOML, floating-point numbers and dates are not accepted.
More about each part: [the sandbox](../reference/capabilities.md#the-runtime-sandbox-opt-in), [lints](compiler.md#lints),
[static executables](cross.md), [C libraries](../guide/ffi.md).

## Common errors

| Message | What to do |
|---|---|
| `unknown module` (E0809) | the package isn't in `eider.toml`: `eider add <name>` |
| ``unknown key `package.verison` `` | a misspelled key in `eider.toml`; the message has the line |
| `can't locate package` (E0810) | `eider fetch` |
| `package ... uses capability ...` (E0204) | decide if it may, then `eider grant <package> <capability>` |
| `... is already a dependency` | change its `version` in `eider.toml`, then `eider fetch` |
| `dependency ... points at the package ...` | use the package's own name after `eider add` |
| `the registry has no package ...` | check the name with `eider search`, or give the address with `--git` |
| a package needs another Eider (E0811) | see [Upgrading Eider](compatibility.md) |

Commands exit with 1 on an error (`audit` and `vet`: 2). To run a command for a package in another directory, use
`eider eider-pkg -C <dir> <command>`.

Downloaded packages are in `~/.eider` (`EIDER_HOME`) and are shared by all your projects. Several commands can use that directory at the
same time. The files of a package are compared with their hash whenever `eider` uses them.

## Not there yet

A public log of the registry's hashes, a mirror of the packages, publishing from CI, advisories and audit records over the network, and
a check for breaking changes in a library's API are planned.

## Next

- [Capabilities](../guide/capabilities.md): what they protect you from, and how your own code declares them.
- [Choose a library](../guide/libraries.md): what there is.
- [Build, run and check](compiler.md): the commands for your code.
