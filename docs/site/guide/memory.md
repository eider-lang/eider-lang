# Memory

In Eider you don't free memory, and there is no garbage collector that pauses your program. A value is freed as soon as nothing holds
it any more, and the compiler refuses code that could use freed memory. You don't write lifetimes or pointers for that. You do need to
know when a name refers to an existing value and when it has a value of its own. What Eider protects you from, and what it doesn't, is in
[Memory safety](memory-safety.md).

This page starts with what you write every day. Then come the errors you will meet, each with its fix. The general rules are at the
end, for when you want to know why.

## Read, change or copy

There are three ways to give a name to a value that is already somewhere, such as an element of a list or a field of a record:

| You write | You get |
|---|---|
| `let a = accounts[0]` | another name for it, to read |
| `let mut a = accounts[0]` | another name for it, to change it where it is |
| `let mut a = accounts[0].copy()` | a value of your own; the original stays as it is |

```eider
type Account = { owner: String, balance: i64 }

fn main() uses io {
    let mut accounts = List[Account(String.from("ada"), 100)]

    let view = accounts[0]              // to read
    print(view.owner)

    let before = accounts[0].copy()     // a value of its own
    let mut acct = accounts[0]          // to change accounts[0]
    acct.balance += 50

    print(accounts[0].balance)
    print(before.balance)
}
```

```output
ada
150
100
```

Numbers and `bool`s are simpler: they are always copied. After `let mut n = accounts[0].balance`, a change to `n` leaves the account as
it is.

A new value, such as the result of a call or `List[1, 2]`, belongs to the name you give it. There is nothing to copy.

## Pass data to a function

Passing a value costs nothing, however large it is: the function reads yours. It can't change it. For that, both the parameter and the
call say `inout`:

```eider
fn longest(tags: List[String]) -> usize {
    let mut n: usize = 0
    for t in tags { if t.len() > n { n = t.len() } }
    n
}

fn add_tag(inout tags: List[String], t: str) {
    tags.push(String.from(t))
}

fn main() uses io {
    let mut tags: List[String] = List.new()
    add_tag(inout tags, "new")
    add_tag(inout tags, "urgent")
    print(tags)
    print(longest(tags))
}
```

```output
["new", "urgent"]
6
```

## Return it or store it

When you return a value, put it in a list or a record, or use it in a closure or a task, it becomes a value of its own. So a function
can return a part of what it was given, and you never have to ask how long that part lives:

```eider
type Order = { item: String, qty: i32 }

fn first(orders: List[Order]) -> Order {
    orders[0]
}

fn main() uses io {
    let orders = List[Order(String.from("tea"), 1)]
    let mut mine = first(orders)
    mine.qty = 9
    print(mine.qty)
    print(orders[0].qty)
}
```

```output
9
1
```

This is cheap for large values too. [Copies are cheap](#copies-are-cheap) says why.

## Change the elements of a list

The variable of a `for` loop is for reading. To change the elements, go over the positions and take each with `let mut`:

```eider
type Item = { name: String, price: i64 }

fn main() uses io {
    let mut items = List[Item(String.from("tea"), 300), Item(String.from("cake"), 450)]
    for i in 0..items.len() {
        let mut item = items[i]
        item.price += 20
    }
    for item in items { print("{item.name}: {item.price}") }
}
```

```output
tea: 320
cake: 470
```

A `for` loop goes over the list as it was when the loop started. You may add to the list in the loop, but the loop won't visit what you
added.

To change the data inside an enum, write `mut` in the pattern:

```eider
type Job = | Waiting(tries: i32) | Done

fn main() uses io {
    let mut jobs = List[Waiting(0), Done]
    match jobs[0] {
        Waiting(mut tries) => { tries += 1 }
        Done => {}
    }
    print(jobs[0])
}
```

```output
Waiting(1)
```

## Common errors

Most of these come with a fix that your editor can apply. `eider check` prints it on the line that starts with `fix:`.

### E0308: a change while a name still refers to it

`first` is another name for `names[0]`. A `push` may move the list to a larger piece of memory, and then `first` would refer to memory
that is gone:

```eider,compile_fail=E0308
fn main() uses io {
    let mut names = List[String.from("ada")]
    let first = names[0]
    names.push(String.from("grace"))
    print(first)
}
```

```text
error[E0308]: can't call `push` on `names` while `first` refers into it
  --> main.ei:4:11
  |
4 |     names.push(String.from("grace"))
  |           ^
  help: `first` is used after this change, which may free, move or replace what it refers to; use it before the change, or bind a copy with `.copy()`
  fix: at 3:25 delete 0 insert ".copy()"
```

If `first` should keep the old value, take a copy: `let first = names[0].copy()`. If not, finish with `first` before the change:

```eider
fn main() uses io {
    let mut names = List[String.from("ada")]
    let first = names[0]
    print(first)
    names.push(String.from("grace"))
    print(names.len())
}
```

```output
ada
2
```

You get the same error when you replace an enum while you still use what was in it. Use `title` first, or match on `t.copy()`:

```eider,compile_fail=E0308
type Step = | Todo(title: String) | Finished

fn main() uses io {
    let mut t = Todo(String.from("write docs"))
    match t {
        Todo(title) => {
            t = Finished            // `title` was inside the old value
            print(title)
        }
        Finished => {}
    }
}
```

### E0307: `let mut` on something you may only read

A parameter is read-only, and so is everything in it. Another name for it can't change that:

```eider,compile_fail=E0307
type Config = { retries: i32 }

fn tuned(c: Config) -> Config {
    let mut d = c
    d.retries += 1
    d
}

fn main() uses io {
    print(tuned(Config(3)).retries)
}
```

```text
error[E0307]: `let mut d` would be a mutable alias of `c`, which is read-only
  --> main.ei:4:17
  |
4 |     let mut d = c
  |                 ^
  help: an alias can't add write access; take an independent value with `.copy()`
  fix: at 4:18 delete 0 insert ".copy()"
```

`let mut d = c.copy()` gives you a value of your own to change. If the caller should see the change, make the parameter `inout`.

### E0303: a change to something declared with `let`

```eider,compile_fail=E0303
fn main() uses io {
    let total = 0
    total += 5
    print(total)
}
```

Write `let mut total = 0`. For a parameter, the fix is `inout`.

### E0304: a missing `inout` in the call

```eider,compile_fail=E0304
fn bump(inout n: i32) { n += 1 }

fn main() uses io {
    let mut n = 0
    bump(n)
    print(n)
}
```

The function changes the argument, so the call has to say it: `bump(inout n)`.

### E0301: the same variable twice in one call

When a function may change a variable, nothing else in that call may refer to it. Otherwise the function would change one argument and
see the other one change too:

```eider,compile_fail=E0301
fn move_all(inout from: List[i32], inout to: List[i32]) {
    for x in from { to.push(x) }
    from.clear()
}

fn main() uses io {
    let mut xs = List[1]
    move_all(inout xs, inout xs)
    print(xs)
}
```

Pass two different variables, or a copy for the one that is only read. Two different fields of one record are fine:
`feed(inout s.decoder, inout s.pending)`. Two elements of one list are not, because the compiler doesn't compare positions.

### E0605 and E0601: a value that can't be copied

In a generic function the compiler doesn't know that a `T` can be copied. Say so in the brackets, `fn twice[T: Copy](x: T)`; the fix
adds it:

```eider,compile_fail=E0605
fn twice[T](x: T) -> (T, T) {
    (x.copy(), x.copy())
}

fn main() uses io {
    print(twice(1))
}
```

A task and a channel can't be copied at all, nor can a record that holds one (E0601). You don't need to: `let c = channel` gives a
second name for the same channel, and that name can go into a task or a record.

## Share a value that changes

Values are independent, so a change in one place can't surprise another. Sometimes you want the opposite: a cache, a counter or a
connection that several parts of the program use. Put it in one of these:

| Use | When |
|---|---|
| `Ref[T]` | everything that uses it runs in one task |
| `Mutex[T]` | several tasks use it |
| `Chan[T]` | one task hands values to another |

```eider
type Page = { title: String, views: Ref[i32] }

fn show(p: Page) {
    p.views.update(|inout n| { n += 1 })
}

fn main() uses io {
    let page = Page(String.from("Home"), Ref.new(0))
    let same = page
    show(page)
    show(same)
    print(page.views.get())
}
```

```output
2
```

`r.get()` and `r.set(v)` copy the value out and in. `r.read(|v| ...)` and `r.update(|inout v| ...)` use it where it is, which is better
for a large value. [Concurrency](concurrency.md) has `Mutex` and `Chan`.

Three things to watch for with a `Ref`:

- Don't use a `Ref` inside its own `update`. The program stops with `Ref read while it is being updated`.
- A `Ref` can't go to another task (E0411). Use a `Mutex`.
- Two `Ref`s that hold each other are never freed.

For a graph, or a tree whose nodes know their parent, keep all nodes in one `List` and let them refer to each other by position:

```eider
type Node = { name: String, parent: Option[usize] }

fn path(nodes: List[Node], at: usize) -> String {
    match nodes[at].parent {
        Some(p) => "{path(nodes, p)}/{nodes[at].name}"
        None => nodes[at].name
    }
}

fn main() uses io {
    let nodes = List[
        Node(String.from("home"), None),
        Node(String.from("ada"), Some(0)),
        Node(String.from("notes"), Some(1)),
    ]
    print(path(nodes, 2))
}
```

```output
home/ada/notes
```

## Move a value out

Sometimes you want to take what is there and leave something else behind, for example to empty a queue. `take()` leaves the empty value
of the type (`""`, an empty list or map, `None`), and `replace(v)` leaves `v`:

```eider
type Inbox = { pending: List[String], seen: i32 }

fn drain(inout box: Inbox) -> List[String] {
    box.seen += box.pending.len() as i32
    box.pending.take()
}

fn main() uses io {
    let mut box = Inbox(List[String.from("hello"), String.from("bye")], 0)
    print(drain(inout box))
    print(box.pending.len())
    print(box.seen.replace(0))
    print(box.seen)
}
```

```output
["hello", "bye"]
0
2
0
```

`replace` also works for a value that can't be copied, such as a record that holds a channel.

## How it works

You can write programs without this part. It helps when an error surprises you, or when you care about speed.

### Copies are cheap

A `String`, `List`, `Map` or `Box` keeps its contents in a block of memory with a count of who uses it. A copy adds one to the count and
shares the block. The first change to a shared block copies it, so nobody else sees the change (this is called *copy-on-write*):

```eider
fn with_extra(xs: List[i32]) -> List[i32] {
    let mut mine = xs.copy()        // shares the block
    mine.push(99)                   // now `mine` gets its own
    mine
}

fn main() uses io {
    let base = List[1]
    let more = with_extra(base)
    print(base)
    print(more)
}
```

```output
[1]
[1, 99]
```

So a large list costs next to nothing to copy, until one of the holders changes it. When the last holder is gone, the memory is freed,
on every way out of a function. If a program copies more than you expect, the [profiler](../tooling/profiler.md) shows where.

### The protection rule

This is the rule behind E0308. A name made with `let` from a variable, a field or an element is a *reference*, and it is in use until
the last line that mentions it:

> While a reference is in use, nothing may change what it refers to, and nothing may free, move or replace the memory it is in.

You may still change:

- another variable, or another field: after `let n = o.name`, `o.qty = 5` is fine;
- a number that you read before: `let n = orders[0].qty` copied it;
- anything, once you no longer use the reference.

You may not change:

- what it refers to, or a part of it: `orders[0].qty = 5` after `let o = orders[0]`, when `o` is used later;
- the size of the list or string it is in: `push`, `pop`, `clear`, `push_str`, `append` and the like;
- the variable or field that contains it, by assigning a new value or passing it `inout`.

The compiler doesn't compare positions in a list: `orders[i]` and `orders[j]` count as the same.

### What you give up

- A `let mut` name changes the original. When you read a function, look for those names to find what it changes.
- A record can't hold a reference to another value. Use positions in a list, or a `Ref`.
- Positions, overflow and the use of a `Ref` are checked while the program runs, so a mistake there stops the program instead of the
  compilation.

## Where to go next

- [Concurrency](concurrency.md): share values between tasks.
- [Memory model](../reference/memory.md): the exact rules, with every case.
- [Error codes](../reference/errors.md): all errors, with examples.
