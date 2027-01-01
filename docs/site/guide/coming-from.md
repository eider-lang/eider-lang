# Coming from another language

If you know Rust, Go, Zig, C or TypeScript, you know a good part of Eider already. For each of them, this page shows what to write for what
you are used to, and what will surprise you. Read your section, and then take the [tour](tour.md) for the rest.

Four things are new to most people, whatever they used before:

- **`let a = orders[0]` doesn't copy.** It is another name for `orders[0]`. Write `.copy()` when you want a value of your own
  ([Memory](memory.md)).
- **Functions declare what they reach.** One that prints says `uses io`, one that opens a file `uses fs`
  ([Capabilities](capabilities.md)).
- **A number that doesn't fit stops the program**, in release builds too ([Numbers](numbers.md)).
- **A literal is a `str`, and text that you build is a `String`.** `String.from("a")` makes one from the other
  ([the tour](tour.md#text)).

```eider
type Todo = { title: String, done: bool }

fn open(todos: List[Todo]) -> List[Todo] {
    todos.filter(|t| !t.done)
}

fn finish(inout todos: List[Todo], at: usize) -> Result[(), String] {
    if at >= todos.len() { return Err("there is no todo {at}") }
    todos[at].done = true
    Ok(())
}

fn main() uses io {
    let mut todos = List[Todo(String.from("write"), false), Todo(String.from("test"), false)]
    match finish(inout todos, 0) {
        Ok(()) => print("open: {open(todos).len()}")
        Err(e) => print(e)
    }
    if let Err(e) = finish(inout todos, 7) { print(e) }
}
```

```output
open: 1
there is no todo 7
```

## From Rust

`Result`, `Option`, `?`, `match`, traits, generics and `impl` blocks work as you expect.

| In Rust | In Eider |
|---|---|
| `&x`, `&mut x` when you bind | `let r = x`, `let mut r = x` |
| `fn f(v: &Vec<T>)`, `fn f(v: &mut Vec<T>)` | `fn f(v: List[T])`, `fn f(inout v: List[T])`, called as `f(inout v)` |
| `x.clone()` | `x.copy()` |
| `Vec<T>`, `HashMap<K, V>` | `List[T]`, `Map[K, V]` |
| `Rc<RefCell<T>>` | `Ref[T]` |
| `Arc<Mutex<T>>` | `Mutex[T]` |
| `Box<dyn Trait>` | `dyn Trait` |
| `#[derive(Debug, Clone, PartialEq)]` | nothing: types have these when their parts do |
| `Point { x: 1, y: 2 }`, `Shape::Circle(r)` | `Point(1, 2)`, `Circle(r)` |
| `tokio::spawn`, `.await` | `spawn`, and a plain call |
| `anyhow::Result`, `.context(...)` | `Result[T, error.Failure]`, `.context(...)` from `std/error` |

What will surprise you:

- **There are no lifetimes, and passing a value never moves it away from you.** A reference can't leave the function it was made in. When you
  return or store it, you get a value; this is cheap, because the contents are shared until somebody changes them.
- **You will still meet one borrow error**, E0308: a change while a reference is in use. [Memory](memory.md#the-protection-rule) has the rule.
- A closure can't change the variables around it. Give it an `inout` parameter, or use a `Ref`.
- There are no macros. `comptime` runs ordinary code while compiling ([Compile-time evaluation](../reference/comptime.md)).
- There are no slices that refer to a part of a list: `xs.slice(a, b)` is a new list.

## From Go

You keep blocking code without `async`, tasks that are cheap, channels, errors as values, and one binary to deploy.

| In Go | In Eider |
|---|---|
| `go f()` | `let t = spawn(\|\| f())`, and `t.join()` for the result |
| `make(chan T, 8)` | `chan.bounded(8)` from `std/chan` |
| `select { ... }` | `chan.select(cases, deadline)` |
| `context.Context` | `task.CancellationToken` from `std/task` |
| `errgroup.Group` | `task.map(items, f)`, or a `task.Group` for different tasks |
| `if err != nil { return err }` | `?` |
| `fmt.Errorf("loading: %w", err)` | `.context("loading")` from `std/error` |
| `nil` | `None`, and the type says where it can be |
| `defer` | `defer`, at the end of the block and not of the function |
| `interface` | `trait`, with an `impl` that names it |
| `func Max[T cmp.Ordered](...)` | `fn max[T: Ord](...)` |

What will surprise you:

- **Tasks can't share a variable.** Each gets its own copy, so a change in a task isn't seen outside. To share,
  use a `Mutex` or a channel.
- **The program waits for its tasks.** When `main` ends, the tasks that still run are finished first.
- A task gives way to others only when it waits. A long calculation needs
  [a thread of its own](concurrency.md#long-calculations-and-blocking-calls).
- There is no garbage collector. A value is freed when its last holder goes, and you don't have to do anything for it.
- Numbers don't wrap around by themselves. Use `+%` where you want that.

## From Zig

You keep control flow that you can see, `comptime`, errors as values, `defer` and `errdefer`, and checked arithmetic.

| In Zig | In Eider |
|---|---|
| `try f()` | `f()?` |
| `f() catch 0` | `f().unwrap_or(0)` |
| `error{ Missing, Invalid }` | an enum, whose cases can carry data |
| `?T`, `orelse` | `Option[T]`, `unwrap_or` |
| `std.ArrayList(T)` with an allocator | `List[T]` |
| `anytype` | a type parameter with a trait: `[T: Show]` |
| `@typeInfo` | `comptime for f in fields(T)` ([Reflection](../reference/reflection.md)) |
| `outer: for`, `break :outer` | `outer: for`, `break outer` |
| `@cImport` | `extern "c" fn` ([C and C++](ffi.md)) |

What will surprise you:

- **You don't pass allocators, and don't free anything.** Lists, maps and text free themselves.
- **The checks stay on in every build**, `--release` too: positions, overflow and the use of references.
- There are no pointers. To refer to another value from a record, use its position in a list, or a `Ref`.

## From C

You keep native programs and libraries, and you can call your C code directly.

| In C | In Eider |
|---|---|
| `malloc`, `free` | `List`, `String`, `Map`; they free themselves |
| `const T *p` as a parameter | `p: T`; nothing is copied |
| `T *p` as a parameter, to change it | `inout p: T` |
| `NULL` | `None` in an `Option[T]` |
| `-1` and `errno` | `Err(...)` in a `Result[T, E]` |
| `goto cleanup` | `defer`, and `errdefer` for failures |
| `struct`, `switch` | a record, `match` |
| a `union` with a tag | an enum |
| `(uint8_t)x` | `x as u8`, which stops the program if `x` doesn't fit |
| `#include`, header files | `import` |
| `#define LIMIT 64` | `const LIMIT: i32 = 64` |

What will surprise you:

- **Overflow, a bad index and a division by zero stop the program** with the file and line. There is no undefined behavior in code
  without `unsafe`.
- **A `String` knows its length**, and is always valid UTF-8. Bytes from outside are a `List[u8]`, which `String.from_bytes` checks.
- Number types never convert by themselves.
- Calling C needs `unsafe` and `uses ffi`, so that a reader sees where the checks end. To give C programs an Eider library, build it with
  `--lib`, which also writes the header ([C and C++](ffi.md)).

## From TypeScript

You keep closures, generics, unions that the compiler checks, and modules with exports.

| In TypeScript | In Eider |
|---|---|
| `number` | `i32` or `i64` for whole numbers, `f64` for the rest |
| `` `Hello ${name}` `` | `"Hello {name}"` |
| `T \| undefined` | `Option[T]` |
| `a ?? b` | `a.unwrap_or(b)` |
| `type Shape = { kind: "circle", ... } \| ...` | `type Shape = \| Circle(r: i32) \| ...` |
| `switch (s.kind)` | `match s` |
| `throw`, `try`/`catch` | `return Err(...)`, `match` or `?` |
| `xs.map(x => x * 2)` | `xs.map(\|x\| x * 2)` |
| `new Map<string, number>()` | `let mut m: Map[String, i32] = Map.new()` |
| `await f()` | `f()` |
| `Promise.all([...])` | `task.map(items, f)` ([Concurrency](concurrency.md#do-the-same-for-every-item)) |
| `Promise.any([...])` | `task.first(items, f)` |
| `export`, `npm install` | nothing (`private` is the one you write), `eider add` |

What will surprise you:

- **Values are independent.** When you store or return a list or a record, a later change to the original doesn't reach it. To share
  something that changes, use a `Ref`.
- **A type is known by its name.** Two records with the same fields are two different types.
- **Tasks run at the same time**, on several processor cores, and not in turns on an event loop. That is why they share data only through a
  `Mutex` or a channel.
- The result is a native program, without a runtime to install. For the browser or Node, build a [WebAssembly module](wasm.md).
