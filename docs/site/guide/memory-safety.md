# Memory safety

Many crashes and security holes come from mistakes with memory: a program reads past the end of a list, uses something it already
freed, or changes a value in two threads at once. In Eider, ordinary code can't do that. You don't free memory yourself, there is no
garbage collector that pauses your program, and you don't write lifetimes.

Most of these mistakes don't compile. The rest depend on values that are known only while the program runs. They stop the program
before it can damage anything, and the message says where. Both work the same in a release build.

| Mistake | What Eider does |
|---|---|
| Use memory that was freed | [doesn't compile](#use-after-free) |
| Free memory twice | can't happen: Eider frees it for you |
| Change a value from two tasks at once | [doesn't compile](#data-races) |
| Forget that a value can be missing | [doesn't compile](#missing-values) |
| Read a variable before it has a value | doesn't compile: every variable starts with one |
| Read or write past the end | [stops the program](#past-the-end) |
| Calculate a number that doesn't fit | [stops the program](#numbers-that-dont-fit) |
| Call a function too deep | stops the program with `stack overflow` |

## Use after free

`first` refers to a name in the list. After `clear` that name is gone, so the last line would read freed memory:

```eider,compile_fail=E0308
fn main() uses io {
    let mut names = List[String.from("ada")]
    let first = names[0]
    names.clear()
    print(first)
}
```

```text
error[E0308]: can't call `clear` on `names` while `first` refers into it
  --> main.ei:4:11
  |
4 |     names.clear()
  |           ^
  help: `first` is used after this change, which may free, move or replace what it refers to; use it before the change, or bind a copy with `.copy()`
  fix: at 3:25 delete 0 insert ".copy()"
```

The message has the fix: `let first = names[0].copy()` keeps the name after the list is empty. [Memory](memory.md) explains when a name
refers to a value and when it has its own.

## Data races

Two tasks that change the same value at the same time can lose a change or leave it half done. Eider doesn't let a plain shared value
into a task:

```eider,compile_fail=E0411
fn main() uses io, threads {
    let hits = Ref.new(0)
    let t = spawn(|| -> () { hits.update(|inout n| { n += 1 }) })
    t.join()
    print(hits.get())
}
```

```text
error[E0411]: this closure captures `hits`, a Ref[i32], and a Ref can't be sent to another thread
  --> main.ei:3:19
  |
3 |     let t = spawn(|| -> () { hits.update(|inout n| { n += 1 }) })
  |                   ^
  help: share the value through a `Mutex[T]` (or send a copy of what the Ref holds) instead
```

A `Mutex` holds the value it protects. The only way to the value is through the lock, so you can't forget to take it:

```eider
fn main() uses io, threads {
    let hits = Mutex.new(0)
    let same = hits
    let t = spawn(|| -> () { same.modify(|inout n| { n += 1 }) })
    hits.modify(|inout n| { n += 1 })
    t.join()
    print(hits.get())
}
```

```output
2
```

[Concurrency](concurrency.md) shows the other ways to share.

## Missing values

There is no null. A function that may find nothing returns an `Option`, and you have to say what happens in both cases:

```eider,compile_fail=E0101
fn find(names: List[str], want: str) -> Option[usize] {
    for i in 0..names.len() { if names[i] == want { return Some(i) } }
    None
}

fn main() uses io {
    match find(List["ada", "grace"], "alan") {
        Some(i) => print(i)
    }
}
```

The error is `` non-exhaustive match: `None` is not handled ``. Add a line for `None`, and the program compiles.

## Past the end

Every position is checked, in release builds too. A wrong one stops the program and names the line. It never reads what happens to be
next in memory:

```eider,trap
fn main() uses io {
    let days = List["Mon", "Tue", "Wed"]
    let at = days.len()
    print(days[at])
}
```

```text
eider: runtime error: index out of bounds (main.ei:4)
```

If a position comes from outside, for example from a request, compare it with `days.len()` first.

## Numbers that don't fit

A size that silently wraps around to a small number is a common start of a memory bug. In Eider the calculation stops the program:

```eider,trap
fn main() uses io {
    let mut seats: u8 = 250
    for _ in 0..10 { seats += 1 }
    print(seats)
}
```

```text
eider: runtime error: integer overflow in + (main.ei:3)
```

If you want it to wrap around or to stay at the largest value, [say so](numbers.md#handle-overflow).

## When one request goes wrong

A server shouldn't end because one request had a wrong position in it. Run each request as a task, and a mistake ends only that task
([Containing a trap](concurrency.md#containing-a-trap)). The web server of [eider-http](services.md) does this for you.

## C code

Eider can't check C code, so it keeps C visible:

- A call to C needs an `unsafe` block, and the function around it says `uses ffi`.
- A library can call C only if your `eider.toml` allows it. `eider caps main.ei` lists every library that does.
- If C writes past the end of a list you gave it, your program stops with the name of the C function. This finds many such mistakes, but
  not all.
- On Linux, `eider build --sandbox` also holds the C code to what your program says it uses, such as files or the network.

[C and C++](ffi.md) shows how to call C, and [the unsafe contract](../reference/unsafe-contract.md) says what you promise when you do.

## What it doesn't cover

- **C code and `unsafe` blocks.** A mistake there can damage memory like in any C program.
- **Memory that is never freed.** Two `Ref`s that hold each other stay until the program ends. That wastes memory, but is not unsafe.
- **Tasks that wait for each other forever.**
- **Mistakes in Eider itself.** Eider is alpha. We have found programs that the compiler should have refused, and fixed them. The
  [changelog](https://github.com/eider-lang/eider-lang/blob/main/CHANGELOG.md) names each under "Soundness". There has been no outside
  security audit yet.

Every release runs its memory-safety tests on Linux, macOS and Windows. If you find a program that breaks these promises,
[tell us](https://github.com/eider-lang/eider-lang/security): it is fixed before anything else.

## Where to go next

- [Memory](memory.md): what you write every day, and the errors you will meet.
- [Capabilities](capabilities.md): decide what a library may do.
- [Ownership](../reference/ownership.md): the exact rules.
