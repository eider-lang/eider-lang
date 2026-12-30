# Errors

In Eider a function that can fail says so in its result type. There are no exceptions, so an error can't come from a call that doesn't
mention it, and there is no null. This page shows how to handle an error, pass it on, and add what the program was doing, so that the
message helps the person who reads it.

```eider
import std.strings

fn main() uses io {
    match strings.parse_i64("80x") {
        Ok(n) => print("port {n}")
        Err(e) => print("not a port: {e}")
    }
}
```

```output
not a port: invalid digit at byte 2
```

## Handle an error

Two types carry the outcome of a call:

- `Result[T, E]` is `Ok(value)` or `Err(error)`: it may fail, and the error says why.
- `Option[T]` is `Some(value)` or `None`: there may be nothing, and that needs no reason.

You can't use the value before you have looked at which one it is. `match` handles both cases. When a fallback is enough, there are
shorter ways:

```eider
fn divide(a: i64, b: i64) -> Result[i64, String] {
    if b == 0 { return Err(String.from("division by zero")) }
    Ok(a / b)
}

fn main() uses io {
    match divide(1, 0) {
        Ok(q) => print(q)
        Err(e) => print(e)
    }
    if let Ok(q) = divide(10, 2) { print(q) }
    print(divide(9, 0).unwrap_or(-1))
    print(divide(9, 3).map(|q| q * 10))
}
```

```output
division by zero
5
-1
Ok(30)
```

| On an `Option` | On a `Result` | What it does |
|---|---|---|
| `is_some()`, `is_none()` | `is_ok()`, `is_err()` | says which case it is |
| `unwrap_or(v)` | `unwrap_or(v)` | gives the value, or `v` |
| `map(f)` | `map(f)`, `map_err(f)` | changes the value, or the error |
| `and_then(f)` | `and_then(f)` | goes on with a step that can fail too |
| `ok_or(e)` | `ok()` | makes a `Result` from an `Option`, and the other way round |
| `unwrap()`, `expect("why")` | the same | gives the value, or stops the program |

Use `unwrap` and `expect` in tests, and where a failure can only be a mistake in the program. They end it
([below](#errors-that-stop-the-program)).

If you call a function for its effect and drop the `Result`, the program compiles, and nobody learns about the failure. `eider lint` warns
about this. Write `let _ = f()` when you mean it.

## Pass an error on with `?`

Often the function that meets an error can't do anything about it, but its caller can. `?` gives the value of an `Ok`, or returns the
`Err` from the function you are in:

```eider
fn parse_digit(c: u8) -> Result[u64, String] {
    if c < 48 || c > 57 { return Err(String.from("expected a digit")) }
    Ok((c - 48) as u64)
}

fn parse(s: str) -> Result[u64, String] {
    if s.len() == 0 { return Err(String.from("empty")) }
    let mut n: u64 = 0
    for c in s.bytes() {
        n = n * 10 + parse_digit(c)?
    }
    Ok(n)
}

fn sum(a: str, b: str) -> Result[u64, String] {
    Ok(parse(a)? + parse(b)?)
}

fn main() uses io {
    print(sum("40", "2"))
    print(sum("40", "x"))
    print(sum("", "2"))
}
```

```output
Ok(42)
Err("expected a digit")
Err("empty")
```

The function has to return a `Result` itself. On an `Option`, `?` returns `None`, from a function that returns an `Option`.

## Say what the program was doing

"No such file or directory" doesn't help if you don't know which file, or why the program wanted it. `std/error` adds a sentence at each
level. Return `Result[T, error.Failure]`, and put `.context("...")` before the `?`:

```eider
import std.error
import std.fs
import std.strings

fn load(path: str) -> Result[List[u8], error.Failure] uses fs {
    let text = fs.read(path.bytes()).context("reading the config")?
    Ok(text)
}

fn port(text: str) -> Result[i64, error.Failure] {
    let n = strings.parse_i64(text)?
    Ok(n)
}

fn main() uses io, fs {
    match load("/nonexistent/app.toml") {
        Ok(_) => print("loaded")
        Err(f) => print(f)
    }
    match port("80x") {
        Ok(n) => print(n)
        Err(f) => print(f)
    }
}
```

```output
reading the config: cannot read /nonexistent/app.toml: No such file or directory
invalid digit at byte 2
```

- A `Failure` accepts every error of the standard library, so one function can use `?` on errors of different types.
- `.context` works on an `Option` too: `name.context("no server name")?`.
- When the message takes work to build, `.with_context(|| "reading {path}")` builds it only if there is an error.
- `return error.fail("no server named {name}")` fails with a message of your own.
- `f.chain()` gives the messages one by one, and `f.root()` the innermost.

A `Failure` keeps the messages and not the original error. If you want to act on the kind of error, for example to try again after a
timeout, [look at it](#act-on-what-went-wrong) before you add context.

## Act on what went wrong

Sometimes one kind of error is fine and the others are not. A missing settings file means "use the defaults", but a file that you may
not read should stop the program. Files, sockets and programs fail with an `ioerror.Error`. Compare its `kind`:

```eider
import std.fs
import std.ioerror

fn settings(path: str) -> Result[String, ioerror.Error] uses fs {
    match fs.read_text(path.bytes()) {
        Ok(text) => Ok(text)
        Err(e) => {
            if e.kind == ioerror.NotFound { return Ok("color = auto".to_string()) }
            Err(e)
        }
    }
}

fn main() uses io, fs {
    print(settings("/nonexistent/app.toml"))
}
```

```output
Ok("color = auto")
```

| When you want to | Look for |
|---|---|
| use a default when a file is missing | `NotFound` |
| tell the user about access rights | `PermissionDenied` |
| create something only if it isn't there | `AlreadyExists` |
| copy a file when it can't be renamed to another disk | `OtherFileSystem` |
| stop writing when the disk is full | `NoSpace` |
| try the next port | `AddrInUse` |
| connect again later | `ConnectionRefused`, `ConnectionReset`, `TimedOut` |

The other kinds are in the documentation of `std/ioerror`. Don't search in `e.message`: its words are for people, and they differ between
systems. `e.code` has the system's own number, if you have to pass it on.

In a function of your own, `ioerror.new(ioerror.InvalidData, "line 3: no value")` makes such an error.

## Return an error from `main`

`main` may return a `Result`. An error then goes to the error output, and the program exits with code 1:

```eider,ignore
import std.error
import std.strings

fn port(text: str) -> Result[i64, error.Failure] {
    let n = strings.parse_i64(text).context("reading the port")?
    Ok(n)
}

fn main() -> Result[(), error.Failure] uses io {
    let p = port("80x").context("starting up")?
    print(p)
    Ok(())
}
```

```text
error: starting up: reading the port: invalid digit at byte 2
  passed `?` at std/strings.ei:433
  passed `?` at main.ei:5
  passed `?` at main.ei:10
```

The lines under the error show the way it took: each `?` that passed it on, the first one first. You get them in every build, and they
cost nothing until there is an error. At most 16 are kept.

When there is no error, the program exits with 0:

```eider
fn main() -> Result[(), String] uses io {
    print("working")
    Ok(())
}
```

```output
working
```

To choose the exit code yourself, let `main` return an `i32` from 0 to 255.

## Undo a step when a later one fails

`errdefer` runs a statement only if the function fails after that point. Put it right after the step that it undoes:

```eider
fn reserve(stock: i32, n: i32) -> Result[i32, str] {
    if n > stock { return Err("not enough stock") }
    Ok(stock - n)
}

fn order(stock: i32, a: i32, b: i32) -> Result[i32, str] uses io {
    let left = reserve(stock, a)?
    errdefer print("released {a}")
    let rest = reserve(left, b)?
    Ok(rest)
}

fn main() uses io {
    print(order(10, 3, 4))
    print(order(10, 3, 9))
}
```

```output
Ok(3)
released 3
Err("not enough stock")
```

To clean up on every way out, use `defer`. [Statements](../reference/statements.md#defer-and-errdefer) has the order in which they run.

## Make an error type of your own

A text tells a person what went wrong. When the calling code has to decide what to do, give it an enum with one case for each failure,
and the data that belongs to it:

```eider
type ConfigError =
    | Missing(key: String)
    | OutOfRange(key: String, value: i64)

fn port(value: Option[i64]) -> Result[i64, ConfigError] {
    let Some(v) = value else { return Err(Missing(String.from("port"))) }
    if v < 1 || v > 65535 { return Err(OutOfRange(String.from("port"), v)) }
    Ok(v)
}

fn main() uses io {
    print(port(Some(8080)))
    print(port(None))
    match port(Some(70000)) {
        Ok(p) => print(p)
        Err(Missing(key)) => print("{key} is not set")
        Err(OutOfRange(key, v)) => print("{key} can't be {v}")
    }
}
```

```output
Ok(8080)
Err(Missing("port"))
port can't be 70000
```

### Turn other errors into yours

`?` only passes on an error of the type that your function returns. For another type you see this:

```text
error[E0401]: `?` can't convert the error type ParseError into AppError
```

Tell Eider how to convert it, with `From`. After that, `?` does it for you:

```eider
type ParseError = { at: usize }
type IoError = { path: String }

type AppError =
    | Parse(at: usize)
    | Io(path: String)

impl From[ParseError] for AppError {
    fn from(value: ParseError) -> AppError { Parse(value.at) }
}

impl From[IoError] for AppError {
    fn from(value: IoError) -> AppError { Io(value.path) }
}

fn read(path: str) -> Result[String, IoError] {
    if path == "missing.txt" { return Err(IoError(String.from(path))) }
    Ok(String.from("12a"))
}

fn check(text: String) -> Result[i32, ParseError] {
    for i in 0..text.len() {
        let c = text.byte(i)
        if c < 48 || c > 57 { return Err(ParseError(i)) }
    }
    Ok(text.len() as i32)
}

fn load(path: str) -> Result[i32, AppError] {
    let text = read(path)?          // an IoError becomes an AppError
    let n = check(text)?            // and so does a ParseError
    Ok(n)
}

fn main() uses io {
    print(load("missing.txt"))
    print(load("config.txt"))
}
```

```output
Err(Io("missing.txt"))
Err(Parse(2))
```

For a conversion you need once, `map_err` is shorter: `read(path).map_err(|e| Io(e.path))?`. The `impl` has to be in the package that
defines your error type. [`From` and `?`](../reference/traits.md#from-and) has the rules.

### Let others add context to your errors

A library's error type should work with `.context` and `Failure`. Implement `error.Error` for it: `message` is the text, and `source` is
the error behind it, if there is one.

```eider
import std.error

type ParseError = { line: u32, what: String }

impl error.Error for ParseError {
    fn message(self) -> String { "line {self.line}: {self.what}" }
    fn source(self) -> Option[error.Failure] { None }
}

fn parse_port(text: str) -> Result[i64, ParseError] {
    if text.len() == 0 { return Err(ParseError(1, String.from("expected a number"))) }
    Ok(8080)
}

fn start(text: str) -> Result[i64, error.Failure] {
    let port = parse_port(text).context("parsing the config")?
    Ok(port)
}

fn main() uses io {
    match start("") {
        Ok(p) => print(p)
        Err(f) => {
            print(f)
            print(f.root())
        }
    }
    print(start("port = 8080"))
}
```

```output
parsing the config: line 1: expected a number
line 1: expected a number
Ok(8080)
```

## Errors that stop the program

Some failures are mistakes in the program and not something a caller can handle: a position past the end of a list, a number that
doesn't fit, `unwrap` on `None`, a failed `assert`, a call of `panic("...")`. These stop the program at once, with a message, the file and
line, and exit code 101. The docs call it a *trap*:

```eider,trap
fn main() uses io {
    let xs = [1, 2, 3]
    let i: usize = 3
    print(xs[i])
}
```

```text
eider: runtime error: index out of bounds (main.ei:4)
```

You can't `match` on a trap, so check input from outside before you calculate or index with it. In a server, where one bad request must
not stop the others, [contain the trap](concurrency.md#containing-a-trap).

## Where to go next

- [std/error](api:std/error): everything about `Failure` and `context`.
- [Debugging](debugging.md): find out why a program stopped.
