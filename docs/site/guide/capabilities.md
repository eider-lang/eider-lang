# Capabilities

A logging library that opens connections, or a parser that reads your files: usually you find out by reading its source, or too late. In
Eider a function's signature says whether it can reach files, the network or anything else outside the program. A package that you add can
do only what you granted it, and the compiler checks this on every build.

```eider
fn shout(text: str) -> String { "{text}!" }

fn greet(name: str) uses io { print(shout(name)) }

fn main() uses io { greet("Hello") }
```

```output
Hello!
```

`greet` writes output, so it says `uses io`. `shout` says nothing, so you know without reading it that it only computes a result.

## What you can declare

| Capability | Lets a function |
|---|---|
| `io` | print, read the input, see arguments and environment variables, exit |
| `fs` | open, read, write, list and remove files and directories |
| `net` | connect, listen, look up names |
| `clock` | read the time and sleep |
| `threads` | start tasks |
| `ffi` | call C, which the compiler can't check |
| `sysadmin` | change the set-up of the system, such as network interfaces (Linux) |

To run another program, a function needs `io, fs, net`, because the other program can do all of that.

## Fix "requires capability"

**A function has to declare what the functions it calls use.** When it doesn't, you get E0201:

```eider,compile_fail=E0201
import std.fs
import std.ioerror

fn save(path: str, data: String) -> Result[bool, ioerror.Error] uses fs {
    fs.write(path.bytes(), data.bytes())
}

fn remember(note: String) -> bool {
    save("notes.txt", note).is_ok()
}

fn main() uses io {
    print(remember(String.from("buy milk")))
}
```

```text
error[E0201]: call to `save` requires capability `fs`
  --> main.ei:9:5
  |
9 |     save("notes.txt", note).is_ok()
  |     ^
  fix: at 8:34 delete 0 insert " uses fs"
```

There are two ways out:

- **Declare it.** `fn remember(note: String) -> bool uses fs`. Then `main` needs `uses io, fs`, and the compiler says so. The effect is now
  visible at every level that can cause it.
- **Move the effect up.** If the function shouldn't touch files, let it return the text, and let its caller save it. Functions that only
  compute are easier to test, and to use somewhere else.

`eider lint` tells you when a function declares something that it doesn't need.

In a `test` block everything is allowed.

## Take a function as a parameter

A function that takes a callback often needs what the callback needs, and nothing more. Write `uses E` to say that:

```eider
fn each[T, uses E](xs: List[T], f: fn(T) uses E) uses E {
    for x in xs { f(x) }
}

fn main() uses io {
    each(List["tea", "cake"], |x| print(x))
}
```

```output
tea
cake
```

Here `E` is `io`, because the closure prints. With a closure that only computes, `each` would need nothing. If you leave `uses E` out, the
function takes any closure too, and the call needs what the closure needs. But the signature then doesn't show that `each` can cause those
effects. [Function types and capability parameters](../reference/capabilities.md#function-types-and-capability-parameters) has more, and
[the section after it](../reference/capabilities.md#capabilities-of-a-type-parameters-implementation) does the same for traits.

## Add a package and see what it can do

`eider add` tells you what a package uses, and writes it down as the grant in your `eider.toml`:

```sh
eider add http
```

```text
added http 0.13.0 — it uses: clock, fs, io, net, threads (granted)
```

```toml
[deps.http]
git = "https://github.com/eider-lang/eider-http.git"
version = "0.13.0"
uses = ["clock", "fs", "io", "net", "threads"]

[deps.json]
git = "https://github.com/eider-lang/eider-json.git"
version = "0.13.0"
```

`json` has no `uses` line, so it can only compute. That is a good thing to look for when you choose a library: a parser that asks for
`net` deserves a question.

To decide before the grant is written, use `eider add http --confirm`. It shows the list and asks.

You grant only the packages that you add yourself. What those packages use is granted in their own `eider.toml`, by their authors.

> **Note:** A grant is for the whole package. If you use only the client of an HTTP library, it still gets what its server needs. And a grant
> says which kind of thing a package may do, but not which files or which hosts.

## When an update wants more

If a new version uses more than you granted, `eider update` stops, changes nothing, and shows you where:

```text
eider-pkg: more capabilities than granted (eider.lock is not written):
  notes 0.2.0 now also uses: fs (granted: nothing)
    first used: fs (notes.ei:5)
to accept: eider update --grant notes (or --grant-all)
```

Look at what is new. If it makes sense, run the command in the last line. If a new version needs less than before, the grant gets smaller
by itself, and `eider` says so.

You can change a grant by hand with `eider grant notes fs` and `eider revoke notes fs`. A build then fails with E0204 if the package needs
more than it has:

```text
error[E0204]: package `notes` uses capability `fs` in `save` (notes.ei:5) but is only granted []
  --> main.ei:1:1
  |
1 | import notes
  | ^
  help: to allow it, run `eider grant notes fs` in /home/me/app (it adds "fs" to `uses` in [deps.notes] of its eider.toml)
```

## Set limits for a project

In a team, you may want to rule some grants out, whoever adds the package. Put a policy in `eider.toml`:

```toml
[policy]
deny = ["ffi"]               # no package may get this

[policy.allow]
net = ["http", "rpc"]        # only these packages may get `net`
```

A grant that breaks it fails and names the rule:

```text
eider-pkg: cannot grant `net` to `sock`: the policy allows it only to http, rpc ([policy.allow] net = ["http", "rpc"] in /home/me/app/eider.toml)
```

The policy covers the packages in the same `eider.toml`, not the packages that those use.

## See where a capability is used

`eider caps` prints a line for each package and capability of a program, with the first function that uses it:

```sh
eider caps main.ei
```

```text
{"package":"app","dir":"/home/me/app","cap":"io","kind":"uses","fn":"main","file":"main.ei","line":3,"col":16}
{"package":"notes","dir":"/home/me/.eider/pkg/notes-dcc3165a629b518b","cap":"fs","kind":"uses","fn":"save","file":"notes.ei","line":5,"col":70}
```

It also lists the standard library, which needs no grant: its functions declare what they use, so you see it in your own signatures.

## `ffi`: unmanaged code stays in its package

The compiler can't check C code, which could do anything. So `ffi` has a rule of its own. A package that calls C needs `ffi` in its grant,
but the functions that call this package don't have to declare `ffi`. They declare what the package says it does, such as `fs`.

When you see `ffi` in a grant, this package contains code that you have to trust. Read that line first when you review a new dependency.
[Calling C](ffi.md) shows how to write such a package.

## Let the system check it, too

The compiler checks Eider code. To hold the C code in your program to the same list, build with `--sandbox`. On Linux, the program then
asks the system to stop it when it opens a file or a connection that `main` doesn't declare:

```sh
eider build --sandbox app.ei -o app
```

[The runtime sandbox](../reference/capabilities.md#the-runtime-sandbox-opt-in) says what is enforced, and what isn't: a program
with C code of its own is held less exactly.

## Where to go next

- [The package manager](../tooling/eider-pkg.md): every command for packages.
- [Capabilities in the reference](../reference/capabilities.md): the exact rules, for traits, closures and `main`.
