# Upgrading Eider

Eider is alpha, and a new minor version can break code that compiled before. This page says which upgrades are safe to take, how to bring
your code forward, and how to say which versions of Eider your package works with.

In short:

```sh
eider toolchain install          # the new version, beside the old one
# set eider = "0.14" in eider.toml, and move the libraries to their releases for it
eider check                      # what to change, with what to write instead
eider test
```

## What an upgrade can break

A version is `MAJOR.MINOR.PATCH`. The first two numbers together, such as `0.14`, are called a *series*.

| Upgrade | What to expect |
|---|---|
| a patch: 0.12.0 to 0.12.1 | Your code compiles and means the same. Take it whenever you like. |
| a minor version before 1.0: 0.13 to 0.14 | The language, the standard library and the tools may have changed. Plan some time for it. |
| a minor version from 1.0 on: 1.2 to 1.3 | Only additions. |

Before 1.0, a breaking change keeps to these rules:

- **It is in the [changelog](https://github.com/eider-lang/eider-lang/blob/main/CHANGELOG.md)**, with what to write instead.
- **The compiler tells you.** Code that the change breaks gets an error that names the new form.
- **Old and new overlap when they can.** If both forms can be accepted at once, the old one works for at least one more minor version.
- **Nothing changes silently.** A program that compiles with both versions means the same with both. If you find one that doesn't, it is a
  bug: please [report it](https://github.com/eider-lang/eider-lang/issues).

## Take a patch

```sh
eider toolchain install 0.14     # the newest 0.14
eider test
```

With mise: `mise upgrade github:eider-lang/eider-lang`. Projects that say `eider = "0.14"` use the new patch at once.

## Move to a new minor version

1. **Install it.** The old version stays, so your other projects go on as before.
2. **Change `eider = "..."`** in your `eider.toml` to the new series. Until you do, `eider` keeps using the old one.
3. **Update the libraries.** Before 1.0, the libraries of the eider-lang organization have the minor version of the Eider they are for:
   use their 0.14 releases with Eider 0.14. [Update a dependency](eider-pkg.md#update-a-dependency) says how.
4. **Run `eider check`** and change what it points at, then `eider test`. In an editor with Eider's extension, many of these errors have a
   quick fix.

If the upgrade has to wait, go back to the `eider.toml`, the `eider.lock` and the code you had: the old version is still installed.

### From 0.13 to 0.14

In 0.14 everything is public unless it says otherwise, so the word `pub` is gone. In every file that other files import:

| Before | Now |
|---|---|
| `pub fn load()` | `fn load()` |
| `pub(pkg) fn load()` | `internal fn load()` |
| `fn load()` | `private fn load()` |

It is the same for types, traits, constants and attributes. `eider check` points at every `pub`, with a quick fix. It can't point at the last
row: a function that had no word is public now. Your code works either way, but look through your files so that nothing is public by accident.
A program's main file needs no `private`, because nothing can import it.

| If your program | Then |
|---|---|
| reads the number in a `stream.Fd`, `fd.Owned` or `netlink.Socket` with `s.fd` | write `s.raw()` |
| makes a stream with `stream.Fd(n)` | write `stream.fd(n)` |

A package can't work with both 0.13 and 0.14, except when it has no `pub` and nothing to hide.
[Visibility](../reference/modules.md#visibility) has all the rules, also for fields and methods.

### From 0.12 to 0.13

Most programs need no change. Look at these if you use them:

| If your program | Then |
|---|---|
| uses `task.Group`, and a task goes on with something after another one failed | that task can't wait for anything any more; put what must still be done in [`task.cleanup`](../guide/concurrency.md#clean-up-first) |
| builds a `child.Spawn` field by field | use `child.options()`: the type has a new field |
| is a shared library (`eider build --lib`), and its user calls a C function that was only linked into it | only your `export fn`s, and what the library's header declares, can be called from outside |

The [changelog](https://github.com/eider-lang/eider-lang/blob/main/CHANGELOG.md) has everything that is new.

### From 0.11 to 0.12

What most programs have to change is errors. Functions of the standard library that ask the system for something, such as `fs.read` or
`net.connect`, now fail with an `ioerror.Error` instead of a text, so your code can act on what went wrong (`e.kind == ioerror.NotFound`):

| The compiler points at | Write |
|---|---|
| a function that returns `Result[T, String]` and uses `?` on such a call | `Result[T, error.Failure]`, with `import std.error` |
| `return Err("no name".to_string())` in that function | `return error.fail("no name")` |
| `e` where a text is needed | `e.message`; `print(e)` works as before |

[Errors](../guide/errors.md) shows how these fit together, and the
[changelog](https://github.com/eider-lang/eider-lang/blob/main/CHANGELOG.md) has the smaller changes. eider-http and the other libraries
changed in the same way.

## Say which versions your package works with

The `eider` key in `eider.toml` protects the people who use your package: with the wrong version they get one clear error, not a list of
strange ones from inside your code. `eider new` writes it for you.

| Write | Works with | Use it for |
|---|---|---|
| `eider = "0.14"` | every 0.14 | programs, and most packages |
| `eider = ">=0.14, <0.16"` | 0.14 and 0.15 | a library that you tested with both |
| `eider = ">=0.10"` | 0.10 and everything later | a library that should not need a release for every new Eider |
| `eider = ">=0.10.3"` | 0.10.3 and everything later | a library that needs something added in a patch |

There are no other forms: `"0.10.3"` alone and `"<0.12.1"` are errors. With a range, `eider` uses the newest installed version in it.

A range without an upper end is a promise about versions that don't exist yet. When such a package doesn't compile with a newer Eider, the
first error has a note that names the range and the version in use.

### `error[E0811]`: a package needs another Eider

```text
error[E0811]: package `newer` needs Eider 9.9 (`eider = "9.9"` in <dir>/lib/newer/eider.toml), but this toolchain is 0.14
  help: build it with an Eider 9.9.x toolchain, or port it to 0.14 and set `eider = "0.14"` in <dir>/lib/newer/eider.toml
```

- **The package is a dependency**: use a release of it that is for your Eider.
- **The package is yours**: follow [Move to a new minor version](#move-to-a-new-minor-version).

[E0811](../reference/errors.md#e0811) has the messages for ranges.

## After 1.0

From 1.0 on, a minor version will not break your code. A change that would break code is planned as an *edition* that each package opts
in to, and packages of different editions will work together in one program. Editions are not in Eider today.

## Next

- [The eider command](eider.md): install, pin and switch versions.
- [Packages and dependencies](eider-pkg.md): update the libraries that you use.
