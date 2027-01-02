# The C core, by operating system

`eider_core.c`, `eider_rt.c` and `eider_prof.c` hold what every system shares. The code that only some systems compile is here, and
the three files include it in the place where it belongs. Every file is part of the source that includes it: it is not compiled alone.

| Folder | Compiled on | What |
|---|---|---|
| `linux/` | Linux | arguments (`/proc`), epoll, io_uring, namespaces, the capability sandbox (seccomp), the profiler's timers |
| `macos/` | macOS | arguments, waits with an exact time-out |
| `bsd/` | the BSDs; `poller.inc` (kqueue) on macOS too | arguments, kqueue |
| `windows/` | Windows | the POSIX calls the core makes, over Win32 (`win32.inc`), named pipes (`named_pipes.inc`); arguments, readiness, parkers, signals, stacks, network interfaces, profiler |
| `posix/` | all but Windows | system headers, signals, parkers, guarded stacks, network interfaces, the profiler's samples |

- A function whose systems differ in a line or two stays whole in the shared file, with the `#if` inside it.
- The contract of every function is in the shared file, or in `core/ABI.md` and `core/RUNTIME.md`; the files here say what one system does
  differently.
- A new system needs a branch in the `#if` around each include, and a folder for what it does its own way.
- WebAssembly has no operating system under it: its runtime is `core/wasm/`.
