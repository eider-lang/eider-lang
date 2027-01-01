# Find what is slow: the profiler

When a program is slow, uses too much memory or seems to wait for something, the profiler shows the function and the line. It works on a
command-line program and on a service that is running.

```sh
eider run --profile              # run your program; this writes eider.prof
eider-profiler report eider.prof
```

## Install eider-profiler

`--profile` is a part of Eider. The program that reads the result, `eider-profiler`, is separate, and for now you build it yourself. You
need Eider 0.14, git and clang:

```sh
git clone https://github.com/eider-lang/eider-profiler.git
cd eider-profiler
sh scripts/build.sh
export PATH="$PWD/target/bin:$PATH"
```

It goes with the Eider version of the same series, so build it again after you move to a new minor version of Eider.

## Why is it slow?

Take this program. It adds numbers, and collects orders that each remember all tags so far:

```eider
type Order = { id: i64, tags: List[i64] }

fn checksum(n: i64) -> i64 {
    let mut s: i64 = 0
    for i in 0..n { s = (s + i * i) % 1000003 }
    s
}

fn collect(n: i64) -> List[Order] {
    let mut tags: List[i64] = List.new()
    let mut orders: List[Order] = List.new()
    for i in 0..n {
        tags.push(i)
        orders.push(Order(i, tags))
    }
    orders
}

fn main() uses io {
    print(checksum(1000000))
    print(collect(2000).len())
}
```

With a hundred times more numbers, so that there is something to measure:

```sh
eider run prog.ei --profile
eider-profiler report eider.prof --top 5
```

```text
Top functions by self time (cpu samples)
----------------------------------------
 self%      self   total%     total  function  file
 93.9%  313.1 ms    93.9%  313.1 ms  checksum  prog.ei
  6.1%   20.2 ms     6.1%   20.2 ms  collect   prog.ei
  0.0%      0 ns   100.0%  333.3 ms  main      prog.ei
```

- **self** is the time in the function itself. The top of this list is where to look first.
- **total** also counts the functions that it called. A high total with a low self means: look at what it calls.
- **Hot lines**, further down in the report, names lines instead of functions.

A small function that calls nothing can be missing: its time counts for the function that called it.

`eider run` doesn't optimize. To see the numbers of the real program, use `eider run --release --profile`, or build it:

```sh
eider build --profile -o shop
./shop
```

### See it as a picture

```sh
eider-profiler flame eider.prof -o flame.html
```

Open `flame.html` in a browser. The wider a bar, the more time was spent in it and in what it called. Click to zoom, and search by name.
The file needs no network, so you can send it to someone.

## Why does it use so much memory?

The same report counts every allocation:

```text
Allocation sites (by bytes)
---------------------------
2019 allocations, 20.8 MiB; peak heap 20.5 MiB, live at the end 0 B in 0 blocks
 allocs      bytes   live  function  at
   2009   20.6 MiB    0 B  collect   prog.ei:13
     10  128.0 KiB    0 B  collect   prog.ei:14

Copy-on-write unshares (a shared String/List/Map/Box copied before a write)
---------------------------------------------------------------------------
 count   bytes copied  function  at
  1999       20.6 MiB  collect   prog.ei:13
```

Nearly all memory comes from line 13, `tags.push(i)`. The second table says why. Eider shares a list or a string between values until one
of them changes it, and then copies it. Here each order keeps the list, so each `push` copies all of it. That is needed if every order
must have its own tags. If not, it is the thing to change: store the list once.

| Section | What to look for |
|---|---|
| Allocation sites | a line with many allocations or many bytes. **live** is what is still in use |
| Copy-on-write unshares | copies that you didn't ask for, as above |
| `.copy()` calls | copies that you did ask for, in a loop perhaps |
| List growth and Map rehashes | lists and maps that grow a lot, step by step |
| Heap over time | memory that only goes up |
| Leaks at exit | memory that was never freed, after a normal end of `main` |

Values that refer to each other in a circle through `Ref` are the usual reason for a leak. `eider lint` warns about types that can do that.

## What is it waiting for?

A program that is slow but uses little CPU is waiting. The report shows for what:

```text
Lock waits (Mutex and runtime locks, contended only)
----------------------------------------------------
 waits     total      mean  function   at
     3  375.5 ms  125.2 ms  [runtime]  wait.ei

Task.join waits
---------------
 waits     total     mean  function  at
     4  250.8 ms  62.7 ms  main      wait.ei:13
```

This is a program with four tasks that all compute while they hold the same `Mutex`, so three of them wait for the first. The usual solution is to do the work first and lock only to
store the result.

There are also tables for waits on a channel, and for the threads and tasks that were started. The `Lock` of `std.sync` is in the
channel table.

Waiting for a file, the network or a sleep is not in these tables. To see it, count all the time and not only the time on a CPU:

```sh
EIDER_PROF_CLOCK=wall eider run --profile
```

## Profile a running service

You can leave the time measurement on in a service, and take a profile when it is slow:

```sh
eider build --profile=cpu -o shop
./shop &
kill -USR2 <pid>                 # writes eider.prof; the service goes on
eider-profiler report eider.prof
```

Each time you do this, the file is written again with everything since the start.

> **Note:** the file is also written when the program ends by itself, but not when a signal ends it. To get it when you stop a service with
> SIGTERM or Ctrl-C, let the service shut down in order, with `std.service` ([A web service](../guide/services.md)).

### Take a profile over HTTP, for each route

With [eider-http](https://github.com/eider-lang/eider-http), the service can answer with a profile itself, and the report can say which
route takes the time. Add this where you build the router:

```eider,ignore
import http.profiling

fn app() -> router.Router uses fs, io, clock {
    let mut r = router.new()
    // ... your routes ...
    profiling.label_routes(inout r)       // after the routes: it marks each with its pattern

    let mut opts = profiling.options()
    opts.enabled = true
    profiling.mount(inout r, opts)
    r
}
```

Then record for ten seconds while the service is busy:

```sh
curl -s 'localhost:8080/debug/profile?seconds=10' -o live.prof
eider-profiler report live.prof --by route
eider-profiler flame live.prof --label route=/todos/:id -o todos.html
```

`--by route` adds a table with the share of each route. `/debug/heap` answers with the memory that is in use now, if you built with
`--profile=cpu,mem`. In a build without `--profile`, both answer 501.

> **Warning:** a profile names every function and file of your program. The two addresses answer only to the same machine. Set
> `opts.remote = true` only behind authentication. Behind a proxy on the same machine every visitor looks local, so there the addresses
> need authentication in any case.

Calls through [eider-rpc](https://github.com/eider-lang/eider-rpc) have the label `rpc` with the name of the method. For other work, set a
label yourself:

```eider,ignore
import std.profile

let n = profile.with_label("job", "resize", || -> i64 { resize_all(images) })
```

`std.profile` can also start, stop and save a recording from inside the program: see [its API](api:std/profile).

## Did my change help?

Record before and after, and compare:

```sh
EIDER_PROF=before.prof eider run --profile
# change the code
EIDER_PROF=after.prof eider run --profile
eider-profiler diff before.prof after.prof
```

With `--check`, `diff` exits with 1 when the program allocates or copies more than before. These counts don't depend on how fast the
machine is, so for the same input you can use them in CI. `--tolerance 5` allows 5 percent more. Time is shown, but never checked.

## What it costs

| Record | With | Cost |
|---|---|---|
| time only | `--profile=cpu` | 3.6% less throughput for a key-value service under load; 44% more time for a program of very many small calls |
| everything | `--profile` | 37% and 72% for the same two programs |

So leave `cpu` on in a service, and use the rest to investigate. The kinds are `cpu` (time), `mem` (memory) and `conc` (waits), and you
can combine them: `--profile=cpu,conc`. A program built without `--profile` is not slowed down at all.

## Settings

Set these when you start the program that you profile:

| Variable | Meaning |
|---|---|
| `EIDER_PROF` | the file to write (default `eider.prof`), or `off` to record nothing |
| `EIDER_PROF_CLOCK` | `cpu` (default), or `wall` to count waiting too |
| `EIDER_PROF_HZ` | measurements per second (default 99) |
| `EIDER_PROF_START` | `0`: don't measure time until the program calls `profile.start()` |
| `EIDER_PROF_MEM_RATE` | record the calls that led to an allocation once for this many bytes (default 524288) |

## Next

- [eider-profiler's reference](https://github.com/eider-lang/eider-profiler/blob/main/docs/reference.md): every command and option, also
  output for other flame graph tools and as JSON.
- [Memory](../guide/memory.md): when values are shared, copied and moved.
- [Concurrency](../guide/concurrency.md): tasks, locks and channels.
