# Files and connections

Most programs read files and talk over the network. For a small file one call is enough. For a large one, or for a connection, you
keep something open and work with it bit by bit. Eider closes it for you when you are done, also when your function leaves early
because of an error.

## A whole file at once

```eider
import std.fs

fn main() uses io, fs {
    let path = "target/notes.txt".bytes()
    fs.write_text(path, "first\nsecond\n").unwrap()
    print(fs.read_text(path).unwrap())
}
```

```output
first
second

```

Use this whenever the file fits in memory. Nothing stays open. These functions take the path as bytes, because a file name doesn't have to
be text: `"...".bytes()`. The functions below take both.

## A file bit by bit

`fs.open_file` opens a file for reading, `fs.create_file` makes a new one or empties an old one, and `fs.append_file` adds to the end.
Each gives an `fs.OpenFile`:

```eider
import std.fs
import std.ioerror
import std.stream

fn count_lines(path: str) -> Result[i64, ioerror.Error] uses io, fs {
    let mut lines = stream.buffered(fs.open_file(path)?)
    let mut n: i64 = 0
    while lines.read_line(10000)?.is_some() { n += 1 }
    Ok(n)
}

fn main() uses io, fs {
    let path = "target/log.txt"
    let log = fs.create_file(path).unwrap()
    log.write_all("started\n").unwrap()
    log.write_all("stopped\n").unwrap()
    log.close().unwrap()
    print(count_lines(path).unwrap())
}
```

```output
2
```

`stream.buffered` reads a large piece at a time and gives you lines. The number is the longest line that you accept, so a broken file
can't fill your memory.

`count_lines` never closes the file, and doesn't have to: it is closed when nothing holds it any more. Call `close()` yourself when
you want it closed earlier, or want to know that closing worked. After that, every use is an error:

```eider
import std.fs

fn main() uses io, fs {
    let f = fs.create_file("target/done.txt").unwrap()
    f.close().unwrap()
    match f.write("more") {
        Ok(_) => print("written")
        Err(e) => print(e)
    }
}
```

```output
write: it is closed
```

You can also read and write in the middle (`read_at`, `write_at`, `seek`), and call `sync` when the data must survive a power failure.

## A server and a client

`net.listen_on` waits for connections, and `net.connect_to` makes one. Both sides then have a `net.Stream`, which reads and writes:

```eider
import std.ioerror
import std.net

fn serve_one(l: net.Listener) -> Result[bool, ioerror.Error] uses io, net {
    let c = l.accept()?
    c.write_all("hello ")?
    c.write_all(c.read_all()?)?
    Ok(true)
}

fn main() uses io, net, threads {
    // port 0: the system chooses a free one
    let l = net.listen_on(net.ipv4(127, 0, 0, 1, 0)).unwrap()
    let server = spawn(|| serve_one(l))

    let c = net.connect_to(l.local().unwrap()).unwrap()
    c.write_all("Ada").unwrap()
    c.shutdown_write().unwrap()
    print(c.read_text().unwrap())
    server.join().unwrap()
}
```

```output
hello Ada
```

`read_all` reads until the other side is done. `shutdown_write` says "I am done" and leaves the connection open for the answer.

The compiler knows what each thing is. A listener has `accept` and no `read`, so this doesn't compile:

```eider,compile_fail=E0115
import std.net

fn main() uses io, net {
    let l = net.listen_on(net.ipv4(127, 0, 0, 1, 0)).unwrap()
    l.read(100)
}
```

Two programs on the same machine don't need a port. Use `net.unix("app.sock".bytes())` as the address on Linux and macOS, and
`net.named_pipe("app")` on Windows. Only your own programs can connect to a pipe that you listen on, and those of an administrator. A named
pipe has no `shutdown_write`: agree on how a message ends, or close it.

For web servers and clients use the [HTTP library](libraries.md). For UDP there is `net.udp_on`, with `send_to` and `recv_from`.

## Don't wait forever

The other side may never answer. Every call that waits has three forms:

| You have | Write |
|---|---|
| a time limit for a whole piece of work | `task.within(time.seconds(5), \|\| ask(c))`; see [Concurrency](concurrency.md#stop-waiting-after-a-while) |
| a time limit for one call | `c.read_by(1000, time.after_ms(500))` |
| someone who may call it off | `c.read_cancellable(1000, token)` |

The same endings work for `accept`, `write`, `net.connect_to` and `recv_from`.

## Talk to another program

`stream.child_pipes` gives you the input and output of a program that you started with pipes:

```eider
import std.child
import std.stream

fn main() uses io, fs, net {
    let c = child.start(List["sort".bytes()], child.PIPE, child.PIPE, child.INHERIT).unwrap()
    let pipes = stream.child_pipes(c)
    let input = pipes.stdin.unwrap()
    input.write_all("pear\napple\n").unwrap()
    input.close().unwrap()
    print(pipes.stdout.unwrap().read_text().unwrap())
    print(child.wait(c.pid).unwrap().code)
}
```

```output
apple
pear

0
```

`sort` begins its answer when it has read everything, so close its input first. Otherwise both programs wait for each other.

## When you need the number

The system knows an open file or connection by a number. `raw()` gives it to you, for a C library or for something the standard library
doesn't have. Don't close that number yourself. The other way round, `fs.OpenFile.of(fd.own(n))`, `net.Stream.of(fd.own(n))` and the
like take over a number that you got from C, and close it from then on.

## Common errors

| You see | What to do |
|---|---|
| `it is closed` | Something called `close()` before. Leave the call out if other code still needs it: it closes by itself. |
| `cannot connect to ...: Connection refused` | No program listens at that address. Start the server first, and check the port. |
| `Address already in use` | Another program has the port. Stop it, or listen on port 0 and ask `local()` for the number. |
| `Too many open files` | Files or connections are kept somewhere, for example in a list that only grows. Remove them from it. |
| The program waits and nothing happens | Both sides are reading. Call `shutdown_write()`, or `close()` on a program's input, when you have sent everything. |
