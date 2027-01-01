# A tour of Eider

This tour teaches the language in small steps. Each step says what a feature is good for and shows it in a complete program, so you
can paste any of them into a file, run it with `eider run file.ei` and change it. The output under a program is what it prints.

It assumes that you have programmed before and that Eider is [installed](getting-started.md#install). Read it in order the first time:
later steps use the earlier ones.

## Variables

`let` names a value. It can't be changed afterwards, so a reader knows that it stays what it was. When a value has to change, say so
with `let mut`:

```eider
fn main() uses io {
    let name = "Eider"
    let mut users = 41
    users += 1
    print("{name} has {users} users")
}
```

```output
Eider has 42 users
```

`print` writes any value and a newline. In a string, `{...}` inserts a value. There are no semicolons: a new line ends a statement.
`uses io` says that the function writes output; [Capabilities](#capabilities) explains it.

If you forget the `mut`, the compiler tells you where to put it:

```eider,compile_fail=E0303
fn main() uses io {
    let users = 41
    users += 1
    print(users)
}
```

```text
error[E0303]: cannot assign to `users`: it is not mutable
  --> main.ei:3:5
  |
3 |     users += 1
  |     ^
  help: declare `users` with `let mut`
  fix: at 2:8 delete 0 insert " mut"
```

## Numbers

A whole number is an `i32` and a number with a point is an `f64`, unless you ask for another type:

```eider
const LIMIT: i32 = 100

fn main() uses io {
    let count = 7
    let big: u64 = 10_000_000_000
    print(count / 2)                    // whole numbers divide to a whole number
    print((count as f64) / 2.0)         // `as` converts
    print(count % 2 == 1 && count < LIMIT)
    print(big / 1_000)
    print("{2.0 / 3.0:.2}")             // two decimals
}
```

```output
3
3.5
true
10000000
0.67
```

- The integer types are `i16`, `i32`, `i64`, `u8`, `u16`, `u32`, `u64`, and `usize` for sizes and positions. The float types are
  `f32` and `f64`.
- Types don't mix by themselves. `1.5 * count` is an error; write `1.5 * (count as f64)`.
- `const` names a value that is known when the program is compiled.

A result that doesn't fit its type stops the program, in release builds too, so a wrong number never travels further:

```eider,trap
fn main() uses io {
    let x: u8 = 250
    print(x +% 10)      // `+%` wraps around, for when you want that
    print(x + 10)       // `+` stops the program
}
```

```output
4
```

```text
eider: runtime error: integer overflow in + (main.ei:4)
```

The docs call this a *trap*: the program ends with a message, the file and line, and exit code 101. [Numbers](numbers.md) helps you
choose between the types, and covers comparing and sorting floats.

## Text

There are two types of text. A literal such as `"hello"` is a `str`, which is fixed. A `String` is text that your program builds or
stores. `String.from` makes one from a literal, and a literal with `{...}` in it is a `String` already:

```eider
fn main() uses io {
    let mut line = String.from("tea")
    line.push_str(" and cake")
    print(line)
    print(line.len())

    let id = 255
    print("[{id:>6}] [{id:x}]")         // padded to 6 places; hexadecimal
    print(r"C:\new {folder}")           // a raw string: \ and { are ordinary
    print("""
        Several lines,
          with their indentation.
        """)
}
```

```output
tea and cake
12
[   255] [ff]
C:\new {folder}
Several lines,
  with their indentation.
```

Where a `String` is needed and you give a literal, you get one of the first errors most people see:

```text
error[E0401]: expected String, found str
  help: a `str` is constant text; make a String of it with `String.from(...)`
```

[Strings in the reference](../reference/lexical.md#string-literals) has every escape and format. [std/strings](api:std/strings) splits,
trims, searches and parses text.

## Functions

A function lists the type of each parameter and of its result. The last expression is the result; `return` leaves early:

```eider
fn sign(n: i64) -> str {
    if n < 0 { return "negative" }
    if n == 0 { "zero" } else { "positive" }
}

fn main() uses io {
    print(sign(-5))
    print(sign(3))
}
```

```output
negative
positive
```

`if` gives a value, so there is no separate `? :` operator.

A function can't change what you pass to it, unless the parameter is `inout`. The call says `inout` too, so you can see at the call
which variables may change:

```eider
fn bump(inout counter: i32) {
    counter += 1
}

fn main() uses io {
    let mut n = 0
    bump(inout n)
    bump(inout n)
    print(n)
}
```

```output
2
```

## Loops

`for` goes over a range or a collection, and `while` repeats as long as its condition holds. In a range `a..b`, `b` is left out:

```eider
fn main() uses io {
    for i in 1..4 { print(i) }

    let mut n = 27
    let mut steps = 0
    while n != 1 {
        n = if n % 2 == 0 { n / 2 } else { 3 * n + 1 }
        steps += 1
    }
    print("{steps} steps")
}
```

```output
1
2
3
111 steps
```

`break` and `continue` work as usual. To leave an outer loop from an inner one, give it a name: `outer: for ...`, then `break outer`.

## Lists and maps

A `List` holds values in order and grows. A `Map` finds a value by its key:

```eider
fn main() uses io {
    let mut squares = List[1, 4, 9]
    squares.push(16)
    print(squares)
    print(squares[2])
    print(squares.len())
    print(squares.contains(5))

    let mut ages: Map[String, i32] = Map.new()
    ages.insert(String.from("ada"), 36)
    ages.insert(String.from("linus"), 21)
    print(ages.get(String.from("ada")))
    print(ages.get(String.from("grace")))

    let mut total = 0
    for (name, age) in ages { total += age }
    print(total)
}
```

```output
[1, 4, 9, 16]
9
4
false
Some(36)
None
57
```

- An empty collection needs its type written, because there is nothing to infer it from: `let mut xs: List[i32] = List.new()`.
- An index past the end stops the program, so check it against `xs.len()` when it comes from outside.
- `ages.get(key)` gives an `Option`, because the key may not be there ([below](#missing-values-and-errors)).
- A map has no fixed order: a loop can visit the entries in another order on the next run. Sort the keys when the order matters.
- `[1, 2, 3]` without the word `List` is an array: its length is fixed, and part of its type (`[i32; 3]`).

## Records

A record keeps values that belong together. You make one by giving its fields in order. An `impl` block adds methods to it:

```eider
type Account = { owner: String, balance: i64 }

impl Account {
    fn can_pay(self, amount: i64) -> bool { self.balance >= amount }
    fn deposit(inout self, amount: i64) { self.balance += amount }
}

fn main() uses io {
    let mut a = Account(String.from("ada"), 100)
    a.deposit(50)
    print(a.can_pay(120))
    print(a)
}
```

```output
true
Account { owner: "ada", balance: 150 }
```

Records print, compare with `==`, copy and work as map keys without any code from you, as long as their fields do.

## Enums and `match`

An enum is a value that is one of several cases, and a case can carry data. Use one instead of flags and special values, so that a
state that makes no sense can't be written. `match` takes it apart:

```eider
type Shape =
    | Circle(radius: i32)
    | Rect(width: i32, height: i32)
    | Empty

fn area(s: Shape) -> i32 {
    match s {
        Circle(r) => 3 * r * r
        Rect(w, h) => w * h
        Empty => 0
    }
}

fn main() uses io {
    for s in [Circle(2), Rect(3, 4), Empty] { print(area(s)) }
}
```

```output
12
12
0
```

A `match` has to handle every case. When you add a case later, the compiler shows you each place that must learn about it:

```eider,compile_fail=E0101
type Shape = | Circle(radius: i32) | Rect(width: i32, height: i32) | Empty

fn area(s: Shape) -> i32 {
    match s {
        Circle(r) => 3 * r * r
        Rect(w, h) => w * h
    }
}

fn main() uses io { print(area(Empty)) }
```

`match` works on numbers, text and tuples too. `_` stands for anything:

```eider
fn describe(p: (i32, bool)) -> str {
    match p {
        (0, _) => "zero"
        (n, true) => if n > 0 { "positive, flagged" } else { "negative, flagged" }
        (_, false) => "unflagged"
    }
}

fn main() uses io {
    print(describe((0, true)))
    print(describe((5, true)))
    print(describe((5, false)))
}
```

```output
zero
positive, flagged
unflagged
```

[Patterns](../reference/patterns.md) has every form.

## Missing values and errors

Eider has no null and no exceptions. A value that may be missing is an `Option`: `Some(value)` or `None`. A function that can fail
returns a `Result`: `Ok(value)` or `Err(error)`. The type tells you
to look, and you can't use the value before you did:

```eider
fn first_even(xs: List[i32]) -> Option[i32] {
    for x in xs {
        if x % 2 == 0 { return Some(x) }
    }
    None
}

fn main() uses io {
    match first_even(List[3, 8]) {
        Some(x) => print(x)
        None => print("no even number")
    }
    if let Some(x) = first_even(List[1]) { print(x) } else { print("none here") }
    print(first_even(List[1]).unwrap_or(0))
}
```

```output
8
none here
0
```

`?` after a call that can fail means: give me the value, or return the error from this function. It keeps the main path readable:

```eider
import std.strings

fn total(a: str, b: str) -> Result[i64, strings.ParseError] {
    let x = strings.parse_i64(a)?
    let y = strings.parse_i64(b)?
    Ok(x + y)
}

fn main() uses io {
    print(total("40", "2").unwrap_or(-1))
    match total("40", "2x") {
        Ok(n) => print(n)
        Err(e) => print(e)
    }
}
```

```output
42
invalid digit at byte 1
```

[Errors](errors.md) goes on from here: errors of your own, adding context, and errors from `main`.

### Clean up with `defer`

`defer` runs a statement when its block ends, on every way out, so the clean-up stands next to what it cleans up. `errdefer` runs only
when the function fails:

```eider
fn load(ok: bool) -> Result[i32, str] uses io {
    print("open")
    defer print("close")
    errdefer print("roll back")
    if !ok { return Err("bad input") }
    Ok(1)
}

fn main() uses io {
    print(load(true))
    print(load(false))
}
```

```output
open
close
Ok(1)
open
roll back
close
Err("bad input")
```

## Closures

A closure is a small function written where you need it, `|parameters| result`. Lists have methods that take one:

```eider
fn main() uses io {
    let xs = List[1, 2, 3, 4, 5, 6]
    print(xs.map(|x| x * x))
    print(xs.filter(|x| x % 2 == 0))
    print(xs.fold(0, |sum, x| sum + x))
    print(xs.any(|x| x > 5))

    let limit = 3
    let label = |x: i32| -> str {
        if x > limit { "high" } else { "low" }
    }
    print(label(5))
}
```

```output
[1, 4, 9, 16, 25, 36]
[2, 4, 6]
21
true
high
```

A closure can use the variables around it, as `label` uses `limit`, but it can't change them. When the body is in braces, write the
result type: `|x| -> i32 { ... }`.

The type of a closure is `fn(i32) -> i32`. You can take one as a parameter, return one, and pass a named function where one is wanted:

```eider
fn twice(f: fn(i32) -> i32, x: i32) -> i32 { f(f(x)) }

fn adder(n: i32) -> fn(i32) -> i32 { |x| x + n }

fn double(x: i32) -> i32 { x * 2 }

fn main() uses io {
    print(twice(adder(10), 1))
    print(twice(double, 3))
}
```

```output
21
12
```

## References and copies

`let` doesn't copy a list, a record or a text. It gives a name to the one that is there, so it costs nothing. When you want a value of
your own, ask for it with `.copy()`:

```eider
type Order = { item: String, qty: i32 }

fn main() uses io {
    let mut orders = List[Order(String.from("tea"), 1), Order(String.from("cake"), 2)]

    let first = orders[0]               // another name for orders[0], to read
    print(first.item)

    let mut second = orders[1]          // another name for orders[1], to change
    second.qty += 10
    print(orders[1].qty)

    let mut mine = orders[1].copy()     // a value of its own
    mine.qty = 0
    print(orders[1].qty)
}
```

```output
tea
12
12
```

There is one rule to remember: while you still use such a name, you can't change what it refers to. Otherwise it could point to memory
that has moved or is gone. The compiler checks it:

```eider,compile_fail=E0308
type Order = { item: String, qty: i32 }

fn main() uses io {
    let mut orders = List[Order(String.from("tea"), 1)]
    let first = orders[0]
    orders.push(Order(String.from("cake"), 2))      // the list may move in memory
    print(first.qty)
}
```

The error offers the fix: `let first = orders[0].copy()`. Using `first` before the `push` works too. [Memory](memory.md) explains this
with every error you can meet.

## Generic functions

A type in square brackets stands for any type, so one function works for all of them. If the function needs to do something with the
values, such as compare or copy them, say so after a colon:

```eider
type Pair[A, B] = { first: A, second: B }

fn swap[A, B](p: Pair[A, B]) -> Pair[B, A] {
    Pair(p.second, p.first)
}

fn largest[T: Ord + Copy](xs: List[T]) -> Option[T] {
    if xs.len() == 0 { return None }
    let mut best = xs[0].copy()
    for x in xs {
        if x > best { best = x }
    }
    Some(best)
}

fn main() uses io {
    print(swap(Pair(1, "one")))
    print(largest(List[3, 9, 4]))
    print(largest(List["pear", "zucchini", "apple"]))
}
```

```output
Pair { first: "one", second: 1 }
Some(9)
Some("zucchini")
```

`Ord` means "can be compared with `<`" and `Copy` means "has `.copy()`". Leave one out and the compiler offers to add it.

## Traits

`Ord` and `Copy` are traits. A trait names what a type can do, so that code can work with every type that does it. Declare one of your
own when different types should answer the same call:

```eider
trait Describe {
    fn describe(self) -> String
}

type Dog = { name: String }
type Robot = { serial: u32 }

impl Describe for Dog {
    fn describe(self) -> String { "dog {self.name}" }
}

impl Describe for Robot {
    fn describe(self) -> String { "robot #{self.serial}" }
}

fn introduce[T: Describe](x: T) uses io {
    print(x.describe())
}

fn main() uses io {
    introduce(Dog(String.from("Rex")))
    introduce(Robot(7))
}
```

```output
dog Rex
robot #7
```

### Change how a type prints, compares or loops

What the language does with values goes through traits, too. Your types have most of them already. Implement one to change what it
does: `Show` for `print`, or `Iter` to let `for` go over your type:

```eider
type Celsius = { deg: i32 }

impl Show for Celsius {
    fn show(self, inout out: String) { out.append("{self.deg} C") }
}

type Countdown = { n: i32 }

impl Iter for Countdown {
    fn next(inout self) -> Option[i32] {
        if self.n == 0 { return None }
        self.n -= 1
        Some(self.n + 1)
    }
}

fn main() uses io {
    print(List[Celsius(21), Celsius(-3)])
    for i in Countdown(3) { print(i) }
}
```

```output
[21 C, -3 C]
3
2
1
```

| Trait | Used by |
|---|---|
| `Show` | `print`, `{...}` in a string, `to_string` |
| `Eq`, `Ord` | `==`; `<`, `compare` and sorting |
| `Hash` | the keys of a `Map` |
| `Copy` | `.copy()` |
| `Iter` | `for` |
| `Default` | `T.default()` |
| `Drop` | clean-up when the last holder of a value is gone |

Arithmetic operators are for numbers only: you can't give `+` a meaning for your own type.
[The operation traits](../reference/traits.md#the-operation-traits) has the details of each.

### Different types in one list

The elements of a list have one type. To put a circle and a rectangle in the same list, or handlers of different types in a table,
use `dyn Trait`: any value whose type implements the trait.

```eider
trait Handler {
    fn handle(self, path: str) -> i32
}

type Fixed = { code: i32 }
type MaxLen = { limit: usize }

impl Handler for Fixed {
    fn handle(self, path: str) -> i32 { self.code }
}

impl Handler for MaxLen {
    fn handle(self, path: str) -> i32 { if path.len() > self.limit { 414 } else { 200 } }
}

fn main() uses io {
    let mut handlers: List[dyn Handler] = List.new()
    handlers.push(Fixed(204))
    handlers.push(MaxLen(4))
    for h in handlers { print(h.handle("/api/x")) }
}
```

```output
204
414
```

If the cases are known in advance, an enum is usually the better choice, because `match` checks that you handle all of them. The
reference has [what a `dyn` trait may contain](../reference/traits.md#dyn-trait), and two more things you will want for libraries:
[types that each implementation chooses](../reference/traits.md#associated-types), and
[calling a method by its trait](../reference/traits.md#calling-a-method-by-its-trait) when two traits use the same name.

## Shared state

Normally a value has one owner, and a change in one place can't surprise another. When several parts of a program must see the same
changing value, such as a cache or a counter, put it in a `Ref`:

```eider
fn main() uses io {
    let hits = Ref.new(0)
    let counter = hits                  // the same counter, not a copy
    counter.update(|inout n| { n += 1 })
    hits.update(|inout n| { n += 1 })
    print(hits.get())
    print(counter.read(|n| n * 10))
}
```

```output
2
20
```

A `Ref` stays in the task that made it. To share between tasks, use a `Mutex` ([below](#do-things-at-the-same-time)).

## Capabilities

A function that reaches outside the program says so with `uses`: `io` for output, arguments and the environment, `fs` for files, `net`
for connections, `clock` for the time, `threads` for tasks. You can see what a function may do without reading its body:

```eider
import std.time

fn elapsed_ms(start: i64) -> i64 uses clock {
    time.mono_ms() - start
}

fn main() uses io, clock {
    let start = time.mono_ms()
    print(elapsed_ms(start) < 1000)
}
```

```output
true
```

A caller has to list what the functions it calls use. If you forget one, the error (E0201) comes with the fix, and your editor can apply
it. The libraries you add are held to the same rule: see [Capabilities](capabilities.md).

## Do things at the same time

`spawn` starts a task, which runs at the same time as the rest of your program. `join` waits for it and gives its result:

```eider
fn sum(from: i64, to: i64) -> i64 {
    let mut s: i64 = 0
    for i in from..to { s += i }
    s
}

fn main() uses io, threads {
    let a = spawn(|| sum(0, 500_000))
    let b = spawn(|| sum(500_000, 1_000_000))
    print(a.join() + b.join())
}
```

```output
499999500000
```

Tasks are cheap, so you can have one for each request or connection. Each gets its own copy of the values it uses. To work together,
they use a `Mutex` (a value behind a lock) or a `Chan` (a queue):

```eider
fn main() uses io, threads {
    let lines: Chan[String] = Chan.new()
    let out = lines
    let producer = spawn(|| -> () {
        for i in 1..4 { out.send("line {i}") }
        out.close()
    })
    while let Some(line) = lines.recv() { print(line) }
    producer.join()
}
```

```output
line 1
line 2
line 3
```

[Concurrency](concurrency.md) has both, and deadlines, cancellation and groups of tasks.

## Modules and packages

Every file is a module. `import` makes another file available under its name. Everything in it can be used from outside, except what is marked `private`:

```eider,ignore
// geometry.ei
type Point = { x: i32, y: i32 }

fn distance(p: Point) -> i32 { abs(p.x) + abs(p.y) }

private fn abs(n: i32) -> i32 { if n < 0 { -n } else { n } }
```

```eider,ignore
// main.ei, in the same directory
import geometry

fn main() uses io {
    print(geometry.distance(geometry.Point(3, -4)))
}
```

`eider run main.ei` prints `7`. The other forms of `import`:

| Write | To use |
|---|---|
| `import std.strings` | a module of the [standard library](api:std), as `strings.split(...)` |
| `import std.{fs, time}` | several of them |
| `import geometry as geo` | a module under a shorter name |
| `import json` | a package you added with `eider add json` |

[Getting started](getting-started.md#add-a-library) adds a library, and [Modules and packages](../reference/modules.md) has the rules.

## Tests

Tests stand next to the code. `eider test file.ei` runs them, and `eider run` ignores them:

```eider
fn gcd(a: u64, b: u64) -> u64 {
    if b == 0 { return a }
    gcd(b, a % b)
}

fn main() uses io {
    print(gcd(84, 36))
}

test "gcd of coprime numbers is 1" {
    assert gcd(17, 5) == 1
}

test "the order doesn't matter" {
    assert gcd(84, 36) == gcd(36, 84), "gcd(84, 36) and gcd(36, 84) differ"
}
```

```output
12
```

[Testing](testing.md) shows how to read a failure, run some of the tests, and test code that uses the clock or the network.

## Call C

To use a C library, declare its function and call it. The compiler can't check C code, so the call stands in `unsafe`, and your function
says `uses ffi`:

```eider
extern "c" fn abs(n: i32) -> i32

fn main() uses io, ffi {
    let n = unsafe { abs(-42) }
    print(n)
}
```

```output
42
```

[Calling C](ffi.md) also shows the other direction, an Eider library for C programs. [WebAssembly](wasm.md) shows Eider in a browser.

## Common errors

| Message | Cause, and what to do |
|---|---|
| `expected String, found str` (E0401) | A literal is a `str`. Write `String.from("...")` |
| `cannot assign to ...: it is not mutable` (E0303) | Declare it with `let mut` |
| `expected f64, found i32` (E0401) | Numbers don't convert by themselves: `count as f64` |
| `expected usize, found i32` (E0401) | Positions in a list are `usize`: `xs[i as usize]`, or `let i: usize = 0` |
| `expected Result[...], found ...` (E0401) | The call can fail. Take the value out with `?`, `match` or `unwrap_or` |
| `requires capability io` (E0201) | Add `uses io` to the function |
| `cannot infer type parameter` (E0409) | Say the type: `let xs: List[i32] = List.new()` |

[Memory](memory.md#common-errors) explains the errors about references and copies.

## Where to go next

- [Memory](memory.md): the part of Eider that is most likely to be new to you.
- [Errors](errors.md): how to report a failure so that somebody can act on it.
- [Building services](services.md): an HTTP service, with what you know now.
- [Language reference](../reference/index.md): the exact rules.
