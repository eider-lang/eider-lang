# Upgrading Eider

Eider is alpha, and a new minor version can break code that compiled before. This page says which upgrades are safe to take, how to bring
your code forward, and how to say which versions of Eider your package works with.

In short:

```sh
eider toolchain install          # the new version, beside the old one
# set eider = "0.12" in eider.toml, and move the libraries to their releases for it
eider migrate --write .   # the changes that can be made for you
eider check                      # what is left, with what to write instead
eider test
```

## What an upgrade can break

A version is `MAJOR.MINOR.PATCH`. The first two numbers together, such as `0.12`, are called a *series*.

| Upgrade | What to expect |
|---|---|
| a patch: 0.12.0 to 0.12.1 | Your code compiles and means the same. Take it whenever you like. |
| a minor version before 1.0: 0.11 to 0.12 | The language, the standard library and the tools may have changed. Plan some time for it. |
| a minor version from 1.0 on: 1.2 to 1.3 | Only additions. |

Before 1.0, a breaking change keeps to these rules:

- **It is in the [changelog](https://github.com/eider-lang/eider-lang/blob/main/CHANGELOG.md)**, with what to write instead.
- **The compiler tells you.** Code that the change breaks gets an error that names the new form. Where the rewrite is mechanical,
  `eider migrate` makes it.
- **Old and new overlap when they can.** If both forms can be accepted at once, the old one works for at least one more minor version.
- **Nothing changes silently.** A program that compiles with both versions means the same with both. If you find one that doesn't, it is a
  bug: please [report it](https://github.com/eider-lang/eider-lang/issues).

## Take a patch

```sh
eider toolchain install 0.12     # the newest 0.12
eider test
```

With mise: `mise upgrade github:eider-lang/eider-lang`. Projects that say `eider = "0.12"` use the new patch at once.

## Move to a new minor version

1. **Install it.** The old version stays, so your other projects go on as before.
2. **Change `eider = "..."`** in your `eider.toml` to the new series. Until you do, `eider` keeps using the old one.
3. **Update the libraries.** Before 1.0, the libraries of the eider-lang organization have the minor version of the Eider they are for:
   use their 0.12 releases with Eider 0.12. [Update a dependency](eider-pkg.md#update-a-dependency) says how.
4. **Rewrite what can be rewritten:**

   ```sh
   eider migrate --check .     # list the files that would change; exits 1 if there are any
   eider migrate --write .     # change them
   ```

   It is safe to run again: a file that is up to date stays as it is. Today it writes `import "std/bytes"` as `import std.bytes`, and
   `@name(...)` as `@[name(...)]`.
5. **Run `eider check`** and fix the errors that are left, then `eider test`.

If the upgrade has to wait, go back to the `eider.toml`, the `eider.lock` and the code you had: the old version is still installed.

> **Note:** code from before Eider 0.5 needs one more step, once: `eider migrate-strings file.ei` prints the file with braces in
> string literals written so that they keep their old meaning. Run it a single time per file.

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
| `eider = "0.12"` | every 0.12 | programs, and most packages |
| `eider = ">=0.11, <0.13"` | 0.11 and 0.12 | a library that you tested with both |
| `eider = ">=0.10"` | 0.10 and everything later | a library that should not need a release for every new Eider |
| `eider = ">=0.10.3"` | 0.10.3 and everything later | a library that needs something added in a patch |

There are no other forms: `"0.10.3"` alone and `"<0.12.1"` are errors. With a range, `eider` uses the newest installed version in it.

A range without an upper end is a promise about versions that don't exist yet. When such a package doesn't compile with a newer Eider, the
first error has a note that names the range and the version in use.

### `error[E0811]`: a package needs another Eider

```text
error[E0811]: package `newer` needs Eider 9.9 (`eider = "9.9"` in <dir>/lib/newer/eider.toml), but this toolchain is 0.12
  help: build it with an Eider 9.9.x toolchain, or port it to 0.12 and set `eider = "0.12"` in <dir>/lib/newer/eider.toml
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
