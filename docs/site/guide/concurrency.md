# Concurrency

Use tasks when a program has several things to do at the same time: serve many connections, ask three services at once, or spread a
calculation over the processor's cores. In Eider you start one with `spawn`, and write ordinary code in it. There is no `async` and no
`await`, and two tasks can't change the same data by accident.

```eider
fn fib(n: u64) -> u64 {
    if n < 2 { return n }
    fib(n - 1) + fib(n - 2)
}

fn main() uses io, threads {
    let a = spawn(|| fib(24))
    let b = spawn(|| fib(25))
    print(a.join() + b.join())
}
```

```output
121393
```

## Tasks

`spawn(f)` starts a task that runs the closure `f`, and gives you a `Task`. `join()` waits until it is done and returns its result. Your
function needs `uses threads`.

A task is not a thread of the operating system. Eider runs many tasks on a few threads. A task that waits, for a message, for the time or
for the network, makes room for another one. So tasks are cheap, and a server can have one for each connection.

To start several, keep them in a list:

```eider
fn fib(n: u64) -> u64 {
    if n < 2 { return n }
    fib(n - 1) + fib(n - 2)
}

fn main() uses io, threads {
    let mut tasks: List[Task[u64]] = List.new()
    for n in 20..24 {
        tasks.push(spawn(|| -> u64 {
            fib(n as u64)
        }))
    }
    for t in tasks { print(t.join()) }
}
```

```output
6765
10946
17711
28657
```

- When the closure's body is in braces, write its result type: `|| -> u64 { ... }`, or `|| -> () { ... }` for no result.
- A task gets its own copy of the variables it uses, so what you change afterwards doesn't reach it. To share a value, use one of the
  types below.
- A task never runs on unnoticed: when the last name for its `Task` goes away, the program waits for the task to end.

## Share a value: `Mutex`

A `Mutex` holds a value that several tasks read and change, one at a time. Give each task its own name for it (`let s = stats`); all of
them mean the same `Mutex`:

```eider
type Stats = { requests: i64, errors: i64 }

fn main() uses io, threads {
    let stats = Mutex.new(Stats(0, 0))
    let mut workers: List[Task[()]] = List.new()
    for w in 0..4 {
        let s = stats
        workers.push(spawn(|| -> () {
            for i in 0..250 {
                s.modify(|inout st| {
                    st.requests += 1
                    if i % 50 == 0 { st.errors += 1 }
                })
            }
        }))
    }
    for t in workers { t.join() }
    print(stats.get())
}
```

```output
Stats { requests: 1000, errors: 20 }
```

| Call | What it does |
|---|---|
| `m.get()` | gives a copy of the value |
| `m.set(v)` | replaces it |
| `m.modify(\|inout v\| { ... })` | changes it in place, and returns what the closure returns |
| `m.update(\|v\| v + 1)` | replaces it with what the closure returns |

Do everything that belongs together in one `modify`. Between a `get` and a `set`, another task can change the value.

Keep the closure short. It can't use the same `Mutex` again (`cannot lock a mutex`), and it can't wait, for example with a sleep
(`cannot wait while holding a Mutex`). Both stop the program, because the other tasks could otherwise wait forever.

> **Tip:** In a server, use `sync.lock(value)` from [std/sync](api:std/sync) instead. It has `get` and `modify` too. If a request fails in the
> middle of a change, a `Lock` refuses to go on with a half-changed value ([below](#containing-a-trap)).

## Hand values over: `Chan`

A `Chan` is a queue. One task sends values and another receives them, in the same order. Use it to give work to a task and to get results
back:

```eider
fn main() uses io, threads {
    let jobs: Chan[i64] = Chan.new()
    let results: Chan[i64] = Chan.new()
    let (inbox, outbox) = (jobs, results)
    let worker = spawn(|| -> () {
        while let Some(n) = inbox.recv() { outbox.send(n * n) }
        outbox.close()
    })
    for n in 1..6 { jobs.send(n as i64) }
    jobs.close()

    let mut total: i64 = 0
    while let Some(sq) = results.recv() { total += sq }
    print(total)
    worker.join()
}
```

```output
55
```

`recv()` waits for a value. It gives `None` when the channel is closed and empty, and that ends the loop. So the sender has to call
`close()` when it is done, or the receiver waits forever. Sending on a closed channel stops the program.

A `Chan` has no size limit. If the sender is faster than the receiver, the queue grows until the memory is full. When that can happen, use
a channel with a limit.

### Limit the queue

`chan.bounded(n)`, from `std/chan`, holds at most `n` values. A sender waits while it is full, so a fast producer slows down to the speed of
its consumer. Each operation takes a time limit and tells you what happened:

```eider
import std.chan
import std.time

fn main() uses io, clock {
    let ch: chan.Channel[String] = chan.bounded(1)
    for text in ["first", "second"] {
        match ch.send(String.from(text), time.after_ms(10)) {
            chan.Sent => print("sent {text}")
            chan.Full(v) => print("no room for {v}")
            chan.Rejected(v) => print("closed")
        }
    }
    ch.close()
    let mut open = true
    while open {
        match ch.recv(time.after_ms(10)) {
            chan.Value(v) => print("got {v}")
            chan.Empty => print("nothing yet")
            chan.Closed => { open = false }
        }
    }
}
```

```output
sent first
no room for second
got first
```

A send that gives up hands the value back to you (`Full(v)`, `Rejected(v)`), so nothing gets lost. `ch.try_recv()` doesn't wait at all.

## Stop waiting after a while

Without a limit, one slow server can hold up your program forever. `task.within` gives a piece of code a time limit:

```eider
import std.io
import std.ioerror
import std.stream
import std.task
import std.time

// Waits for an answer. It knows nothing about a time limit.
fn ask(server: stream.Fd) -> Result[List[u8], ioerror.Error] uses io {
    let mut s = server.copy()
    s.read(1024)
}

fn main() uses io, clock {
    // a "server" that never answers
    let line = stream.pipe().unwrap()
    match task.within(time.millis(50), || ask(line.r)) {
        Ok(answer) => io.out(answer)
        Err(e) => print("no answer: {e}")
    }
}
```

```output
no answer: read: timed out
```

When the time is up, whatever the code waits for ends. A read, a write or a connection fails with an error of kind `TimedOut`, a sleep ends early,
and `recv` on a channel gives `None`. This works in every function that the code calls and in every task that it starts, so you don't have to
pass anything on. A `within` inside another one can only make the time shorter.

Some things don't end by themselves:

- A long calculation. Ask `task.deadline().expired()` in its loop, and stop when it says so.
- The wait for a lock, and the `join` of a task that was started outside.

### Give one step a limit

The standard library's waiting operations also take a *deadline*: a point in
time, and not a number of seconds. You make it once and pass it on, so that all steps together stay within the limit:

```eider
import std.time

fn main() uses io, clock {
    let limit = time.after_ms(50)
    print(limit.expired())
    print(limit.remaining().as_ms() <= 50)
    time.sleep_until(limit)
    print(limit.expired())
}
```

```output
false
true
true
```

`time.after(time.seconds(5))` and `time.after_ms(50)` make a deadline. `time.now()` means "don't wait", and `time.never()` "wait as long as it
takes".

## Wait for whichever comes first

`chan.select` waits for several things at once, such as two channels and a timer, and continues with the first one that is ready. Each case
says what to make of its value. Because the cases can have different types, an enum is usually the result:

```eider
import std.chan
import std.time

type Event = | Job(n: i64) | Note(text: String) | Tick | Stopped

fn main() uses io, clock {
    let jobs: chan.Channel[i64] = chan.bounded(8)
    let notes: chan.Channel[String] = chan.bounded(8)
    let r = notes.send(String.from("hello"), time.never())
    for round in 0..2 {
        let mut cases: List[chan.Case[Event]] = List.new()
        cases.push(jobs.recv_case(|v: Option[i64]| -> Event {
            match v {
                Some(n) => Job(n)
                None => Stopped
            }
        }))
        cases.push(notes.recv_case(|v: Option[String]| -> Event {
            match v {
                Some(t) => Note(t)
                None => Stopped
            }
        }))
        cases.push(chan.timer_case(time.after_ms(20), Tick))
        match chan.select(cases, time.after_ms(1000)) {
            Some(e) => print(e)
            None => print("nothing happened in time")
        }
    }
}
```

```output
Note("hello")
Tick
```

A case gets `None` when its channel is closed. When several cases are ready, they take turns.

## Do the same for every item

`task.map` runs a function for every item of a list, several at the same time, and gives you the results in the order of the list:

```eider
import std.task
import std.time

fn lookup(id: i64) -> Result[String, String] uses clock {
    if id == 3 { return Err(String.from("backend 3 is down")) }
    time.sleep(time.millis(20))         // here you would ask a server
    Ok("reply {id}")
}

fn main() uses io, clock, threads {
    print(task.map(List[1 as i64, 2], |id| lookup(id)))
    print(task.map(List[1 as i64, 2, 3], |id| lookup(id)))
}
```

```output
Ok(["reply 1", "reply 2"])
Err("backend 3 is down")
```

When one fails, you get its error, and the others are stopped: whatever they wait for ends at once. `task.map` returns when all of them have
ended, so nothing goes on in the background.

At most 64 run at the same time. If that is too many for the other side, say how many: `task.map(ids, |id| lookup(id), at_once = 4)`.

## Take the first answer

Sometimes several places can give you the same thing, and you want it from the fastest one. `task.first` asks all of them and stops the
rest when one has answered:

```eider
import std.task
import std.time

type Mirror = { name: str, ms: i64 }

fn fetch(m: Mirror) -> Result[String, String] uses clock {
    if m.ms == 0 { return Err("{m.name} is down") }
    time.sleep(time.millis(m.ms))
    Ok("the file from {m.name}")
}

fn main() uses io, clock, threads {
    let mirrors = List[Mirror("Oslo", 60000), Mirror("Lima", 20), Mirror("Cairo", 0)]
    print(task.first(mirrors, |m| fetch(m)))
}
```

```output
Ok("the file from Lima")
```

One that fails doesn't end the others. You only get an error when all of them have failed.

## Run different tasks as a group

When the tasks are not all the same, put them in a group. It follows the same rules as `task.map`: if one fails, the others are stopped,
and `wait()` gives all results in the order in which you started them, or the first error:

```eider
import std.error
import std.task
import std.time

fn user() -> Result[String, error.Failure] uses clock {
    time.sleep(time.millis(10))
    Ok(String.from("Ada"))
}

fn orders() -> Result[String, error.Failure] { Ok(String.from("3 orders")) }

fn main() uses io, clock, threads {
    let mut page: task.Group[String] = task.Group.new()
    page.spawn(|_| user())
    page.spawn(|_| orders())
    print(page.wait())
}
```

```output
Ok(["Ada", "3 orders"])
```

`wait()` returns when every task of the group has ended. To give a group a time limit, put it in `task.within`.

## What a stopped task does

A task is never stopped in the middle of a calculation or a change. Only its waiting ends: a read, a write or a connection fails with an
error of kind `Interrupted`, a sleep ends early, and `recv` gives `None`. Your code sees that error and returns, as with any other error.
A long calculation has to ask `task.deadline().expired()` now and then; that is also true once the task has been stopped.

### Clean up first

Some things must be done even then, such as saying goodbye to a server. But a stopped task can't wait for anything any more. Put that work
in `task.cleanup`, and say how long it may take:

```eider
import std.task
import std.time

fn main() uses io, clock {
    task.within(time.millis(10), || {
        time.sleep(time.seconds(60))    // ends after 10 ms
        task.cleanup(time.seconds(1), || {
            time.sleep(time.millis(5))  // here you would close the connection
            print("said goodbye")
        })
    })
}
```

```output
said goodbye
```

Whoever stopped the task waits for its cleanup, so keep the limit short.

### Stop tasks yourself

To stop tasks from somewhere else, for example when the user presses a key, make a *cancellation token* and create the group from it. When
you cancel the token, the group stops:

```eider
import std.error
import std.task
import std.time

fn main() uses io, clock, threads {
    let stop = task.root()
    let mut g: task.Group[bool] = task.group(stop)
    g.spawn(|_| {
        time.sleep(time.seconds(60))
        Ok(true)
    })
    time.sleep(time.millis(10))
    stop.cancel()
    print(g.wait().is_ok())             // after 10 ms, not after a minute
    print(stop.is_cancelled())
}
```

```output
true
true
```

`stop.child()` makes a token from another one. Cancelling a token also cancels those made from it, but not the one it was made from. So you
can stop one request without stopping the server.

## Limit how much runs at once

A thousand tasks that all open a file, or query the same database, may be more than the other side can take. A pool runs jobs on a fixed
number of tasks, and keeps a queue of limited length for the rest:

```eider
import std.task
import std.time

fn main() uses io, clock, threads {
    let pool = task.pool(2, 16)         // 2 at a time, 16 waiting
    let mut futures: List[task.Future[i64]] = List.new()
    for n in 1..5 {
        match pool.run(|| -> i64 { (n as i64) * 100 }, time.after_ms(1000)) {
            Ok(f) => futures.push(f)
            Err(e) => print(e)
        }
    }
    for f in futures { print(f.get(time.never())) }
    pool.shutdown()
}
```

```output
Some(100)
Some(200)
Some(300)
Some(400)
```

`pool.run` waits for a place in the queue until its deadline. `submit` is the same for a job without a result, and a group can run its tasks
on a pool with `g.spawn_on(pool, f)`.

> **Warning:** A job must not wait for another job of the same pool. Once every worker waits like this, none is left to do the work.

## Containing a trap

A mistake such as an index past the end of a list stops the whole program, in whichever task it happens. For a server that is too much: one
bad request would end all the others. `task.catch(f)` runs `f`, and turns such a stop into an `Err` with its message:

```eider
import std.task

fn handle(body: List[i32]) -> i32 { body[0] * 2 }

fn main() uses io {
    for body in List[List[21], List[]] {
        match task.catch(|| -> i32 { handle(body) }) {
            Ok(n) => print("200: {n}")
            Err(why) => print("500")
        }
    }
}
```

```output
200: 42
500
```

[eider-http](https://github.com/eider-lang/eider-http) does this for each request. `task.spawn_caught(f)` is `spawn` with a `catch` in it. A
pool catches the traps of its jobs too: `future.result(dl)` gives the message. In a group, a trap counts as an error.

`catch` is a safety net for mistakes, not a way to handle errors. The function that was stopped doesn't clean up:

- The memory it used is lost, and its `defer`s and the `Drop` of its values don't run. Open a file or a connection outside the `catch`, and
  close it there.
- A `Mutex` that it was changing is unlocked, and keeps the value as it was at that moment, perhaps half changed.
- A `sync.Lock` that it was changing is *poisoned*: every later use stops with `sync.Lock is poisoned`. `l.poisoned()` tells you, and
  `l.reset(v)` puts in a new value.
- A stack overflow (a recursion without an end) and `env.exit` still end the program.

## Long calculations and blocking calls

Tasks take turns when they wait. A task that calculates for a long time without waiting, or that calls a C function that blocks, keeps one
of the threads that all tasks share. Eider adds threads when all of them are busy, up to a limit. Still, for a few long jobs like
these, it is better to give each its own thread with `task.spawn_thread(f)`. It returns a `Task`, as `spawn` does.

Some work has no end of its own: a clock on the screen, or a watcher of a file. `task.background(f)` starts a thread that nobody waits for.
It ends when `f` returns or when the program ends, whichever is first:

```eider
import std.task
import std.time

fn main() uses io, threads, clock {
    task.background(|| {
        while true {
            time.sleep_ms(1000)
            print("still working")
        }
    })
    print("done")       // the program ends here, and the thread with it
}
```

```output
done
```

The thread stops wherever it is, also in the middle of a write to a file. For work that must be finished, use `spawn` and `join`.

The [reference](../reference/concurrency.md#tasks-and-threads) has the numbers: how many threads and tasks there can be, how large a stack
is, and the environment variables that change it.

## Common errors

| Message | What to do |
|---|---|
| E0201 `requires capability threads` | add `threads` to the `uses` of the function that calls `spawn` |
| E0409 `cannot infer the closure's return type` | write it: `spawn(\|\| -> () { ... })` |
| E0411 `a Ref can't be sent to another thread` | a `Ref` is for one task; use a `Mutex` |
| E0601 for `.copy()` on a `Task` or a `Chan` | don't copy: `let c = channel` gives a second name for the same one |
| E0806 in a WebAssembly build | there are no tasks in WebAssembly |
| warning `unjoined_task`: `the end of this block waits until the task ends` | a `Task` that you drop is waited for. `join` it where you mean to wait, or use `task.background` |
| the program hangs | often a channel that nobody closes, or a task that never ends and is waited for: see [Debugging](debugging.md#my-program-hangs) |

## Where to go next

- [Building services](services.md): tasks, deadlines and locks in an HTTP service.
- [std/task](api:std/task), [std/chan](api:std/chan) and [std/sync](api:std/sync): everything they offer, such as a lock for many readers.
- [std/atomic](api:std/atomic) for counters without a lock, and [std/event](api:std/event) to wait for many connections yourself.
