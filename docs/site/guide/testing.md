# Testing

Tests are written next to the code they test, and `eider test` runs them. You don't need a framework or a separate project. This page
starts with what every project uses, then shows how to test code that depends on the clock, files or the network. Special kinds of tests
and measurements come last.

## Write a test

A `test` block has a name and some code. `assert` checks a condition:

```eider
type Stack = { items: List[i32] }

impl Stack {
    fn push(inout self, x: i32) { self.items.push(x) }
    fn pop(inout self) -> Option[i32] { self.items.pop() }
}

fn main() uses io {
    let mut s = Stack(List.new())
    s.push(1)
    print(s.pop())
}

test "pop returns the last value pushed" {
    let mut s = Stack(List.new())
    s.push(1)
    s.push(2)
    assert s.pop() == Some(2)
    assert s.pop() == Some(1)
}

test "pop on an empty stack is None" {
    let mut s = Stack(List.new())
    assert s.pop().is_none(), "an empty stack has nothing to pop"
}
```

```output
Some(1)
```

```sh
eider test stack.ei
```

```text
test pop returns the last value pushed ... ok
test pop on an empty stack is None ... ok

2 tests, 0 failed
```

`eider run` and `eider build` leave the tests out. A test may do everything, so it needs no `uses`. A file with tests doesn't need a `main`.

The text after the comma is shown when the check fails. It can contain values: `assert n == 4, "expected 4, got {n}"`.

## Compare two values

A failed `assert` tells you the line, but not what the values were. `testing.assert_eq(got, want)` shows both:

```eider
import std.testing

fn slugify(title: String) -> String {
    let mut out = String.from("")
    for c in title.bytes() {
        if c >= 65 && c <= 90 {
            out.push_byte(c + 32)
        } else if c == 32 {
            out.push_byte(45)
        } else {
            out.push_byte(c)
        }
    }
    out
}

fn main() uses io {
    print(slugify(String.from("Hello World")))
}

test "slugify" {
    testing.assert_eq(slugify(String.from("Hello World")), String.from("hello-world"))
}
```

```output
hello-world
```

If `slugify` forgot the hyphen, you would see this:

```text
test slugify ... FAILED
    assertion failed: values differ
   got: hello world
  want: hello-world
  (first difference at byte 5) (slug.ei:22)

1 tests, 1 failed
```

For text with several lines, it shows which lines differ. Two more functions work like this:

- `testing.assert_ne(got, avoid)` checks that two values differ.
- `testing.assert_ok(result)` gives you the value of an `Ok`, and fails with the error of an `Err`.

A test ends at its first failure, and the others still run. Anything else that stops a program fails the test, too: a number that doesn't fit,
an index past the end, `unwrap` on `None`. If a task that the test started stops like this, the whole run ends.

## Run some of the tests

```sh
eider test                      # every test of the package in this directory
eider test parser.ei            # the tests of one file
eider test --filter login       # only the tests with "login" in their name
eider test --failed             # only the tests that failed when they last ran
eider test --watch              # again, whenever you save a file
```

After a failure, the last lines are the commands that repeat it, one for each failed test:

```text
to run a failed test again:
  eider test parser.ei --filter "a name can have digits"
```

The exit code is 1 if a test failed, so a CI job needs nothing more than `eider test`.

In a package, `eider test` finds the `test` blocks in all modules and in `tests/*.ei`. Use a file in `tests/` for tests that use the package from
outside, as its users do. The directories `examples/`, `bench/`, `scripts/` and `docs/` are left out. The tests of a module run once
for each file that imports it, and count each time.

## Only what changed runs again

`eider test` remembers which tests passed. The next time, it runs only the tests that your change can affect:

```text
test add ... ok (unchanged)
test area ... ok

2 tests, 0 failed, 1 unchanged
```

You don't need to set anything up. Eider knows which functions each test uses, also in other modules and packages:

- When you edit a function, the tests that use it run, directly or through other functions.
- When you change a type, a constant or a function's parameters, or add a function, all tests that use that module run.
- When you change only comments or empty lines, no test runs.

Your change is always compiled or checked, even if no test uses it. A test that uses something
outside your code, such as a file, the clock, the network or a thread, runs every time, and so do property tests and fuzz tests. You can
[say what such a test depends on](#tests-that-use-files-or-programs). To run everything, use `eider test --all`.

## Find the tests of a function

Before you change a function, you can ask which tests use it, directly or through other functions:

```sh
eider test --uses prices.total
```

```text
prices.ei: total of an empty list
tests/order_test.ei: an order with two items
```

This runs nothing. When no test uses the function, it says so. You can leave out the module, `--uses total`, and a method is written
`Type.method`.

## Test what a program prints

When the result is a longer text, write a program in `tests/` and put the output you expect beside it, in a file with the same name and the
ending `.out`. It can be empty at first:

```text
tests/report_test.ei
tests/report_test.out
```

`eider test` runs the program and compares everything it prints with that file. When they differ, it shows the first lines that do. When the
new output is right, let Eider write the file, and read what changed before you keep it:

```sh
eider test --update
```

A `test` block can do the same with a text of its own. `testing.recorded` compares it with a file, and `--update` writes that file, too:

```eider
import std.testing

fn receipt(names: List[str], total: i64) -> String {
    let mut out = String.from("")
    for n in names { out.append("- {n}\n") }
    out.append("total: {total}\n")
    out
}

fn main() uses io { print(receipt(List["tea", "cake"], 7)) }

test "a receipt" {
    testing.recorded("tests/receipt.txt", receipt(List["tea", "cake"], 7))
}
```

```output
- tea
- cake
total: 7

```

## Tests that use files or programs

A test can check anything that your project needs: that all example files can be read, that a generated file is up to date, that another
program accepts your output. So you don't need a separate script for it. Such a test runs every time, because Eider can't know what it depends
on. Say it at the start of the test, and it runs only when that or your code changed:

```eider
import std.fs
import std.strings
import std.testing

test "every example has a title" {
    testing.input("examples")
    for name in fs.list("examples".bytes()).unwrap() {
        let text = fs.read_text(fs.join("examples".bytes(), name)).unwrap()
        let file = String.from_bytes(name).unwrap()
        assert strings.starts_with(text, "# "), "{file} has no title"
    }
}

fn main() {}
```

| In the test | The test runs again when |
|---|---|
| `testing.input("examples")` | the file changed, or anything in the folder |
| `testing.program("git")` | another version of the program is installed |
| `testing.setting("API_VERSION")` | the environment variable has another value. This also gives you the value |
| `testing.no_inputs()` | only your code changed: for a test that uses only its own temporary files, or tasks |

You can use several of them in one test. The file of `testing.recorded` is included.

If you forget a file, `eider test` tells you which line to add:

```text
warning: the test "every example has a title" reads files that it does not name, so it runs every time. Add to it:
    testing.input("titles.txt")
```

This works for the files of your project that the test reads itself. If the test starts another program, name the files that the program reads.

### A case for each file

When you want to run the same check on many files, let each file be a case of its own. This test reads every `.txt` file in `tests/calc`,
adds up its numbers, and compares the result with the `.out` file beside it:

```eider
import std.strings
import std.testing

fn total(text: String) -> i64 {
    let mut sum: i64 = 0
    for line in strings.lines(text) { sum += strings.parse_i64(line).unwrap_or(0) }
    sum
}

test "totals" {
    testing.cases("tests/calc", ".txt", |c: testing.Case| {
        c.recorded(c.beside(".out"), "{total(c.text())}\n")
    })
}

fn main() {}
```

To add a case, add a file and run `eider test --update`. Several cases run at the same time, one that fails doesn't stop the others, and the
next run leaves out those whose files didn't change:

```text
FAIL tests/calc/negative.txt: not the text of tests/calc/negative.out
   got: 5
  want: -5
...
1 of 40 cases failed, 39 unchanged (one alone: `eider test --case tests/calc/negative.txt`)
```

If a case uses another file, say so with `c.input(path)`.

> **Note:** Name everything that the test uses, also the files that a program reads which you start. Eider doesn't notice what you left out, and
> then reports the test as unchanged although it would fail.

## Many test files

With many files, `eider test --jobs 4` runs four at a time. The output stays in the same order. To see what takes so long, use
`eider test --slowest 5`.

## Try many inputs

When a test repeats the same check for different inputs, use a table. It shows every row that fails, not only the first:

```eider
import std.testing

fn clamp(n: i32) -> i32 {
    if n < 0 { 0 } else if n > 100 { 100 } else { n }
}

fn main() uses io { print(clamp(120)) }

test "clamp" {
    let cases = List[(-5, 0), (0, 0), (50, 50), (100, 100), (120, 100)]
    testing.table("clamp", cases, |n: i32| -> i32 clamp(n))
}
```

```output
100
```

```text
FAIL clamp case 4 (input 120)
   got: 120
  want: 100
```

## Clean up, and skip

If a test creates something, remove it with `defer`. It runs when the test is done, and also when an `assert` in the test itself fails:

```eider
import std.fs
import std.ioerror
import std.path
import std.testing

fn save(path: List[u8], note: str) -> Result[bool, ioerror.Error] uses fs { fs.write(path, note.bytes()) }

test "save writes the note" {
    let dir = testing.temp_dir("notes").unwrap()
    defer testing.remove_dir(dir)

    let file = path.join(dir, "a.txt".bytes())
    assert save(file, "buy milk").is_ok()
    assert fs.read(file) == Ok("buy milk".bytes())
}

fn main() {}
```

`testing.temp_dir` makes a new directory for the test, so two tests can't get in each other's way.

> **Note:** When an `assert` fails in a function that the test calls, the `defer`s don't run. Keep the `assert`s in the test, and let helper
> functions return a value.

If a test can't run on every machine, for example because it needs Docker, call `skip("no docker")` at the start of the test. It then
counts as skipped and not as passed:

```text
test starts a container ... skipped (no docker)

5 tests, 0 failed, 1 skipped
```

In CI, where everything should be there, `eider test --strict` makes a skipped test a failure.

## Test code that uses the clock or the network

A test that waits for real time is slow, and one that needs a real server fails when the server does. So let your code take the clock or
the connection as a parameter, and give it a stand-in when you test. `std/testing` has these:

| Stand-in | Instead of | What it does |
|---|---|---|
| `testing.fake_clock(0, 0)` | the clock (`time.Clock`) | the time moves only when you call `advance`, or when the code sleeps |
| `testing.script(steps, chunk)` | something to read from (`stream.Reader`) | plays back data, pauses and errors, in small pieces |
| `testing.sink(n)` | something to write to (`stream.Writer`) | keeps what was written, and accepts at most `n` bytes at a time |
| `testing.failing_sink(n, at, kind)` | the same | fails after `at` bytes |
| `testing.pipe()` | both ends of a connection | in memory |

Here is a limiter that allows one call every 100 milliseconds. The test checks the exact moment, without waiting:

```eider
import std.testing
import std.time

type Limiter[C] = { clock: C, every_ns: i64, last_ns: i64 }

fn limiter[C: time.Clock](clock: C, every: time.Duration) -> Limiter[C] {
    Limiter(clock, every.as_ns(), -every.as_ns())
}

fn allow[C: time.Clock](inout l: Limiter[C]) -> bool uses clock {
    let now = l.clock.mono_ns()
    if now - l.last_ns < l.every_ns { return false }
    l.last_ns = now
    true
}

fn main() uses io, clock {
    let mut l = limiter(time.system(), time.millis(100))        // the real clock
    print(allow(inout l))
    print(allow(inout l))
}

test "one call every 100 ms" {
    let clock = testing.fake_clock(0, 0)
    let mut l = limiter(clock, time.millis(100))
    assert allow(inout l)
    assert !allow(inout l)
    clock.advance(time.millis(99))
    assert !allow(inout l)
    clock.advance(time.millis(1))
    assert allow(inout l)
}
```

```output
true
false
```

A connection may accept only a part of what you write. This checks that your code goes on with the rest:

```eider
import std.ioerror
import std.stream
import std.testing

fn greet[W: stream.Writer](inout w: W, name: str) -> Result[(), ioerror.Error] uses io {
    stream.write_str(inout w, "hello, {name}")
}

fn main() {}

test "greet copes with short writes" {
    let mut w = testing.sink(2)
    assert greet(inout w, "world").is_ok()
    testing.assert_eq(w.text(), String.from("hello, world"))
}
```

To test the routes of an HTTP service, [eider-http](https://github.com/eider-lang/eider-http) has a client that calls them directly, without a
port.

### Wait for a condition, not for a time

A test that sleeps for 100 milliseconds "to let the server start" fails on a busy machine. Wait until it has happened, and set a generous
limit. A test that passes never waits that long:

```eider
import std.testing
import std.time

test "the worker reports that it is ready" {
    let ready = Mutex.new(false)
    let r = ready
    let worker = spawn(|| -> () { r.set(true) })
    assert testing.wait_until(time.after(time.seconds(10)), || { ready.get() }), "the worker did not start"
    worker.join()
}

fn main() {}
```

If one side of a test has a time limit of its own, give the other side a longer one.

### Let the system choose the port

Two tests that listen on the same port can't run at the same time, and a port that you choose may be in use. Listen on port 0:
the system takes a free one, and `local` tells you which:

```eider
import std.net

test "the server listens" {
    let l = net.listen_on(net.ipv4(127, 0, 0, 1, 0)).unwrap()
    let port = l.local().unwrap().port
    assert port > 0, "no port in http://127.0.0.1:{port}/"
}

fn main() {}
```

For a server that you start as another program, `testing.free_port()` gives you a number to pass to it.

## Let the computer look for a failing input

You think of the inputs that you know to be difficult. These two tests try the ones you didn't think of.

A **property test** states something that is true for every value. It makes many values and checks each:

```eider,ignore
import std.testing

@[derive(Arbitrary)]
type Order = { id: u64, qty: i32, tags: List[String] }

fn total(o: Order) -> i64 { (o.qty as i64) * 2 }

test "a total is never negative" {
    testing.property("order total", 1, 200, |o: Order| {
        assert total(o) >= 0, "a negative total"
    })
}
```

When a value fails, it looks for a smaller one that fails too, so that you see what matters:

```text
FAIL order total: case 3 of 200 (seed 1)
  counterexample: Order { id: 0, qty: -1, tags: [] }
  a negative total (order.ei:10)
  (made smaller in 48 steps)
```

The `1` is the seed: the same seed gives the same values, so a failure happens again. The `200` is how many values it tries.
To try others without changing the test, use `eider test --seed 7`, or `eider test --seeds 1:50` for 50 seeds one after the other.

At the end stands a command with a replay code. It runs only the value that failed, on any machine, so you can copy it from the output of
your CI:

```sh
eider test order.ei --replay ae3e786c-pa2c4f48c43c806e9-03
```

If you have changed the type since, the code no longer fits, and the test says so.
`@[derive(Arbitrary)]` lets it make values of your type. If a type has rules, such as a list that must be sorted, you can write that part
yourself: see `Arbitrary` in [std/testing](api:std/testing).

A good property is "decode what I encoded, and I get the same value back".

A **fuzz test** gives random bytes to code that reads data from outside, and checks that nothing stops it:

```eider
import std.testing

fn first_line(data: List[u8]) -> usize {
    for i in 0..data.len() {
        if data[i] == 10 { return i }
    }
    data.len()
}

fn main() {}

test "first_line accepts any bytes" {
    testing.fuzz("first_line", 1, List["a\nb".bytes()], |data: List[u8]| { let n = first_line(data) })
}
```

It tries your examples first (here `"a\nb"`), and then 200 random inputs. `eider test --fuzz 100000` tries more. It prints an input that
fails, so you can add it to the examples, and a `--replay` command as for a property test.

## Check that code is rejected

If you write a library, it can matter that some code does *not* compile: a missing capability, or a wrong use of a type. Put such programs
in a directory with `fail/` and `pass/`:

```text
checks/
  fail/push_while_in_use.ei
  pass/copy_first.ei
```

The first line of a file in `fail/` says which error it must give, and where, as line and column:

```text
// expect: E0308 5:11
fn main() uses io {
    let mut names = List[String.from("ada")]
    let first = names[0]
    names.push(String.from("grace"))
    print(first)
}
```

```sh
eider test --compile-fail checks
```

```text
compile-fail tests (checks/fail)
  ok   push_while_in_use.ei         E0308 at 5:11 (fix compiles)

compile-pass tests (checks/pass)
  ok   copy_first.ei
```

"fix compiles" means that the fix which the error suggests was tried, too. The summary at the end also counts the error codes that you have
no test for; you can ignore that. For a file without a `main`, add the line `// mode: test`, and for a WebAssembly module `// mode: wasm`.

## Check several things in one program

A program in `tests/` stops at its first failed `assert`. To see all failures at once, use `testing.suite`. It goes on after a failure,
reports to the error output, and gives the exit code:

```eider
import std.testing

fn main() -> i32 uses io {
    let mut t = testing.suite("arithmetic")
    t.eq("addition", 2 + 2, 4)
    t.eq("division rounds toward zero", -7 / 2, -3)
    t.check("the remainder has the sign of the dividend", -7 % 2 == -1)
    print("checked")
    t.done()
}
```

```output
checked
```

`arithmetic: 3 checks, 0 failed` goes to the error output. When you [compare what the program prints](#test-what-a-program-prints), that line is part of it.

## See what your tests don't run

`eider test --coverage` lists the lines that no test ran:

```text
coverage (lines of the package's modules that the tests ran):
  shapes.ei     5/9      55.5%  not run: 12, 14, 19-20
  sub/extra.ei  1/1      100.0%
  total         6/10     60.0%
```

| Option | What it adds |
|---|---|
| `--coverage-functions` | a row for each function, so that you see which are never called |
| `--coverage-min 80` | the exit code 1 when the total is below 80 percent, for CI |
| `--lcov coverage.info` | a file for editors and for `genhtml` |

Each of them turns `--coverage` on. The `test` blocks themselves aren't counted. A generic function that nothing calls is missing from the
list, because no code is made for it.

## Measure how fast it is

`testing.bench` runs something many times and prints the time for one run:

```eider
import std.testing

fn sum(n: i64) -> i64 {
    let mut s: i64 = 0
    for i in 0..n { s += i }
    s
}

fn main() {}

test "bench: sum" {
    testing.bench("sum", 10_000, || { let s = sum(100) })
}
```

```sh
eider test --bench --release --filter bench
```

```text
bench sum: 10000 runs, 34 ns/run
```

Without `--bench` it runs once, as a normal test. Use `--release`, because tests are otherwise built without optimization. To see where the
time goes, use the [profiler](../tooling/profiler.md).

## Common errors

| Message | Cause, and what to do |
|---|---|
| `assertion failed (main.ei:12)` | It names the line, but not the values. Use a [comparison that shows both](#compare-two-values) |
| `index out of bounds (main.ei:12)` in a test | The code under test stopped. Only this test fails, and the others go on |
| `cannot read ...: No such file or directory` | `eider test` looks for the file from the directory you are in |

## Where to go next

- [std/testing](api:std/testing): every function with its details.
- [Debugging](debugging.md): when a test fails and you don't see why.
