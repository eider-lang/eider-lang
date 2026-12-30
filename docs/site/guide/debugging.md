# Debugging

Your program stops, gives a wrong result, hangs or is slow. This page starts from what you see and says what to do about it. For most
problems the message and a `print` are enough. For the rest there are a debugger, sanitizers and a profiler.

## My program stops with an error

There are two kinds, and they mean different things.

**`eider: runtime error: ...`, exit code 101.** The program found a mistake in itself, and the message says where:

```eider,trap
type Order = { item: String, qty: i32 }

fn first(orders: List[Order]) -> Order { orders[0] }

fn main() uses io {
    let orders: List[Order] = List.new()
    print("orders: {orders.len()}")
    print(first(orders))
}
```

```output
orders: 0
```

```text
eider: runtime error: index out of bounds (main.ei:3)
```

| Message | Usual cause |
|---|---|
| `index out of bounds` | an empty list, or a loop that goes one too far. `0..xs.len()` is right, as the end is left out |
| `integer overflow in +` (or `-`, `*`) | a number too small for the result, or a `usize` or `u32` that would go below 0, as in `xs.len() - 1` for an empty list |
| `integer conversion out of range` | `as` to a type that the value doesn't fit |
| `division by zero` | an average or a share of nothing |
| ``called `unwrap` on a None value`` | something was missing. The location is in `core/prelude.ei`; see below |
| `cannot lock a mutex`, `cannot wait while holding a Mutex` | a closure that you gave to a `Mutex` uses it again, or waits ([Concurrency](concurrency.md#share-a-value-mutex)) |
| `Ref read while it is being updated` | a `Ref` is used in its own `update` |
| `send on a closed channel` | a task still sends after `close()` |
| `stack overflow` | a function that calls itself without an end |

[Runtime behaviour](../reference/runtime.md#traps) lists all of them.

The location of an `unwrap` is in the standard library and not in your code. `expect` lets you say what was missing, so that you find the
place: `ages.get(key).expect("no age for this user")`. If it can happen in normal use, handle it with `match`, `?` or `unwrap_or`.

When you know the line but not who called it, let [a debugger](#use-a-debugger) show the calls.

**`error: ...`, exit code 1.** `main` returned an error. The lines below it show each `?` that passed it on, so the first one in your code is
where the trouble began:

```text
error: starting up: reading the port: invalid digit at byte 2
  passed `?` at std/strings.ei:433
  passed `?` at main.ei:5
  passed `?` at main.ei:10
```

If the message doesn't say enough, [add context to it](errors.md#say-what-the-program-was-doing).

## My program gives a wrong result

Look at the values on the way. `print` shows any value, with its fields and elements, and a string can hold several:

```eider
type Item = { name: String, price: i64 }

fn total(items: List[Item]) -> i64 {
    items.map(|item| item.price).sum()
}

fn main() uses io {
    let items = List[Item(String.from("tea"), 300), Item(String.from("cake"), 450)]
    print("items={items} total={total(items)}")
}
```

```output
items=[Item { name: "tea", price: 300 }, Item { name: "cake", price: 450 }] total=750
```

A function without `uses io` can't print. Add it while you look, or print in the caller.

Then keep what you found as a [test](testing.md). `eider test --filter total --watch` runs it again whenever you save.

Two things to check in Eider in particular:

- **A value changed that you didn't mean to change.** After `let mut a = orders[0]`, `a` *is* `orders[0]`. For a value of its own, write
  `.copy()` ([Memory](memory.md#read-change-or-copy)).
- **A value didn't change.** A number is copied, so `let mut n = order.qty` and `n += 1` leave the order alone. Write `order.qty += 1`.

## My program hangs

It waits for something that never comes. The usual causes:

- A channel that nobody closes. `while let Some(x) = ch.recv()` ends only after `ch.close()`.
- A `join()` on a task that itself waits.
- A connection without a time limit. Give each waiting call a [deadline](concurrency.md#stop-waiting-after-a-while).
- A loop whose condition never changes. Then the program also keeps a processor core busy.

Here `main` never closes the channel, so the task waits for more, and `main` waits for the task:

```eider,ignore
fn main() uses io, threads {
    let jobs: Chan[i32] = Chan.new()
    let inbox = jobs
    let worker = spawn(|| -> i32 {
        let mut n = 0
        while let Some(x) = inbox.recv() { n += x }
        n
    })
    jobs.send(1)
    print(worker.join())            // needs jobs.close() before it
}
```

On Linux, a program can tell you what its tasks wait for. Start it with `EIDER_TASK_DUMP=1`, and send it the signal QUIT when
it hangs, from another terminal:

```sh
eider build main.ei -o app
EIDER_TASK_DUMP=1 ./app
kill -QUIT $(pidof app)         # in the other terminal
```

```text
== tasks: 1 live, 4 workers (4 idle) ==
  #1 parked: channel 0x7fa30c000918 for 2.000 s  run 0x40bf50
```

One task waits for a channel, for two seconds so far. The other numbers are addresses inside the program. The list has the tasks that you
started with `spawn`, but not `main`. Without `EIDER_TASK_DUMP=1`, the same signal ends the program. From inside a program, `task.dump()` in
[std/task](api:std/task) prints the list.

## My program is slow, or uses too much memory

First try it with `eider run --release` or `eider build`. A plain `eider run` doesn't optimize. If it is still slow, the
[profiler](../tooling/profiler.md) shows which lines take the time and the memory.

## Use a debugger

gdb and lldb can stop an Eider program at a line of your `.ei` file, and show its variables and who called what. Build it with `-g`, and
with `--no-opt` so that every variable is kept:

```sh
eider build -g --no-opt main.ei -o app
```

A script that comes with Eider makes lists, maps, texts and enums readable. It is in the directory `debug` of the toolchain, which is
`~/.eider/toolchains/<version>` unless you installed Eider in another way.

### gdb

```text
$ gdb app
(gdb) source ~/.eider/toolchains/0.11.5/debug/eider_gdb.py
(gdb) break main.ei:12
(gdb) run
(gdb) info locals
(gdb) bt
#0  main.closure1 (v=40) at main.ei:32
#1  twice[i64] (x=40, f=...) at main.ei:20
#2  main () at main.ei:31
(gdb) print names
$1 = List[String] of length 1 = {"a"}
(gdb) print ages
$2 = Map[String, i64] of length 1 = {["a"] = 7}
```

`bt` shows the calls, with the latest first. `next` goes to the next line, `step` goes into a call, and `continue` runs on.

To see who caused a runtime error, stop where the program reports it: `break trap_impl`, `run`, then `bt`.

Put the `source` line in `~/.gdbinit` to load the script each time. Frames of Eider's own runtime are left out; `bt -no-filters` shows them.

### lldb

```text
$ lldb app
(lldb) command script import ~/.eider/toolchains/0.11.5/debug/eider_lldb.py
(lldb) breakpoint set -f main.ei -l 12
(lldb) run
(lldb) bt
(lldb) frame variable
(lldb) frame variable names
(List[String]) names = length = 1 {
  [0] = "a"
}
```

For each session, put the `command script import` line in `~/.lldbinit`. The last frames in `bt` belong to Eider's runtime.

### Good to know

- `<optimized out>` means that the program was built without `--no-opt`.
- To debug a test, build the test program with `eider build --test -g --no-opt main.ei -o tests` and start that. `EIDER_TEST_FILTER=name`
  runs only the tests with that name.
- Without the script, a `String` shows as `{p, len, cap}` and a `List` as `{d, len, cap}`: the data, the length, and the space reserved.
  In an enum, `tag` is the case.

## It crashes in C code

Eider's checks can't see into a C library that you call, or into an `unsafe` block. If the program ends with a signal such as "segmentation
fault", or gives strange results after such a call, let a sanitizer look for the place:

```sh
eider run -g --sanitize main.ei      # use of freed memory, access outside a block, leaks
eider run -g --race main.ei          # two threads that change the same memory
```

The report names the lines of your `.ei` files. The program runs several times slower, so use this only while you look. You need a clang or
gcc that has the sanitizers installed. [Sanitizers](../tooling/compiler.md#sanitizers) has the options.

If you get such a crash without any C code or `unsafe` of your own, it is a bug in Eider. Please
[report it](https://github.com/eider-lang/eider-lang/issues).

## Where to go next

- [Testing](testing.md): keep a mistake from coming back.
- [Errors](errors.md): messages that say what went wrong.
