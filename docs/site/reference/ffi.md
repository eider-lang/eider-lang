# C interop (FFI)

Use this when you need a C library from Eider, or want to call Eider code from C or C++. You declare the C function,
and call it inside an `unsafe` block, which marks the code the compiler can't check for you.

```eider
extern "c" fn abs(n: i32) -> i32

fn distance(a: i32, b: i32) -> i32 uses ffi { unsafe { abs(a - b) } }

fn main() uses io, ffi { print(distance(3, 10)) }
```

```output
7
```

The [C guide](../guide/ffi.md) builds a binding step by step; this page has the exact rules. Before you write `unsafe`,
read [what you promise](unsafe-contract.md#what-you-promise). Only simple types cross the boundary: numbers, `bool`, `str`
and byte lists. Exports also take and return text, records of the simple types, and handles to state.

## Declaring C functions

An `extern "c"` function is declared without a body (a body is E0001). The ABI string must
be `"c"`. The function's name is the C symbol it calls; extern names are global, not
qualified by their module, so two declarations of one symbol in a program are E0107.

```text
extern_fn = [vis] "extern" "\"c\"" "fn" name "(" params ")" ["->" type] ["uses" caps]
```

The parameter and result types must be *C-safe*, meaning that C has the same type (E0803 otherwise):

- each parameter is an integer type, `f32`, `f64`, `bool` or `str`, and not `inout`
  (`f32` is `float`, `f64` is `double`);
- the result is one of those, or `()` (no `->`);
- a parameter may also be a `List[u8]`, plain or `inout`: C receives a pointer to the bytes
  and the length, two parameters (`const uint8_t *p, uint64_t n`; for `inout`, `uint8_t *p,
  uint64_t n`, which C may write). What C writes changes only that list, not a copy of it.
- **A guard against a C overrun.** For an `inout List[u8]` of an extern declared in your own
  package (not `core` or `std`), the compiler makes sure the buffer has 64 spare bytes after its
  length, fills them with a known pattern before the call, and checks them when it returns. If C
  changed them it wrote past the end: the program traps with ``C function `name` wrote past the
  end of its buffer`` and the source line of the call (a `Task.catch` can contain it) instead of
  going on with damaged memory. This detects an overrun of up to 64 bytes after the fact.
  It does not see a read past the end, a store that skips the pattern, or a write beyond the
  spare bytes.

The program is linked with the C library; other libraries are added with `-l <lib>` on
`eider build`, `run` and `test` (repeatable), or by the `libs` of a package's `[ffi]` table (below). A declared function that
nothing defines is a
link error, reported by the C toolchain.

### The `[ffi]` table

```toml
[ffi]
symbols = ["deflate", "deflateEnd"]   # C symbols the package's externs may bind
libs = ["z"]                          # linked as -lz whenever the package is in a build
```

A package whose `eider.toml` has this table may bind only the listed symbols: another extern is E0814 at the
declaration. `libs` are linked as with `-l`. A package with externs and no table still builds, and
gets the `undeclared_ffi` warning from `eider lint` (group `caps`).
What an `unsafe` call promises, and what is checked around it: [the unsafe contract](unsafe-contract.md).

### C and C++ code in a package

```toml
[ffi]
symbols = ["fast_sum"]
sources = ["c/*.c", "c/simd/**/*.cpp"]   # compiled and linked into each program that has the package
include = ["c/include"]                  # folders with headers (-I)
flags = ["-DNDEBUG", "-std=c11"]

[ffi.windows]                            # also [ffi.linux] and [ffi.macos]: added on that system only
sources = ["c/windows/clock.c"]
libs = ["ws2_32"]
```

| Key | What it takes |
|---|---|
| `sources` | C (`.c`), C++ (`.cc` `.cpp` `.cxx`), Objective-C (`.m` `.mm`) and assembly (`.s` `.S`) files. `*` stands for any part of a name, `**` for any folders. Files of other kinds that a pattern meets, such as headers, are left out; a pattern that finds nothing is an error |
| `include` | Folders in which `#include` looks |
| `flags` | Flags that begin with `-D`, `-U`, `-std=`, `-O`, `-g`, `-m`, `-f` or `-W`. Those that load a plugin, pass options to another program or name a file are errors. A C++ standard (`-std=c++17`) is used for the C++ files, and a C one for the others |

- Paths start at the folder of `eider.toml`, have `/` between the names on every system, and can't leave the package.
- A program is built with `-O0`, or `-O2` with `--release` and by `eider build`, before the package's own flags.
- A file is compiled again only when it, a header that it includes, the flags or the compiler changed. Changes in the headers of
  the system don't count: after an update of those, `eider cache clean` starts afresh.
- The C compiler is `cc`, or `CC` (on Windows, clang). For C++ it is the C++ compiler of the same kind, or `CXX`. The C++ library is linked when there is C++ code.
- A package with C code needs the grant `ffi` from each project that uses it, whatever that project imports of it.
- A WebAssembly module, and `eider build --object`, can't have C code: the build says so.

`libs` takes the name of a library (`z`, as with `-l`), or a file when it has a `/`: `lib/libfast.a`. `[ffi.macos]` also takes
`frameworks = ["Cocoa"]`.

### Downloads

```toml
[download.zlib]
url = "https://github.com/madler/zlib/releases/download/v1.3.1/zlib-1.3.1.tar.gz"
sha256 = "9a93b2b7dfdac77ceba5a558a580e74667dd6fede4585b91eefb60f03b72df23"
```

`@zlib/...` in `sources`, `include` and `libs` is then a path in that file's contents, and `@zlib` alone its top folder.

- `.tar.gz`, `.tar.xz`, `.tar.bz2`, `.tar.zst`, `.tar` and `.zip` files are unpacked. When an archive has one folder at the top, as
  most do, the paths start inside it. Any other file keeps its name: `@header/stb_image.h`.
- `sha256` is required. A file with another checksum is refused, so what you build is what you checked. `sha256sum <file>` prints it
  (on macOS `shasum -a 256 <file>`).
- A build fetches what is missing, and `eider fetch` all that the project and its packages need on this system. Files are kept in
  `$EIDER_HOME/store/downloads`, for all projects, so later builds need no network.
- A file that only `[ffi.windows]` names is fetched only on Windows.
- Downloading needs `curl`, and on Linux `unzip` for `.zip` files.

## Calling C: `uses ffi` and `unsafe`

A call to an extern function needs both:

1. the `ffi` capability in the calling function's `uses` (E0201, with a fix), and
2. an `unsafe` context: an `unsafe { ... }` block around the call, or an `unsafe fn` (E0802).

`unsafe` is lexical: it covers the calls written inside the block, including inside a
closure written in the block. An `unsafe { ... }` block is an expression whose value is its
last expression, subject to the same positions rule as other blocks (as a statement, a final
expression, a call argument, or the right side of `let`, `=` or `return`; E0103 elsewhere).

```eider
extern "c" fn abs(n: i32) -> i32
extern "c" fn strlen(s: str) -> usize
extern "c" fn atoi(s: str) -> i32

fn main() uses io, ffi {
    let a = unsafe { abs(-42) }
    let n = unsafe { strlen("eider") }
    let v = unsafe { atoi("1234") }
    print(a)
    print(n)
    print(v + 1)
}
```

```output
42
5
1235
```

```eider,compile_fail=E0802
extern "c" fn abs(n: i32) -> i32

fn main() uses io, ffi {
    print(abs(-1))
}
```

### `unsafe fn`

`unsafe fn` declares a function whose body is an `unsafe` context; calling it needs an
`unsafe` context in turn (E0802), in every package (unlike `ffi`, `unsafe` doesn't stop at
a package boundary). Use it for a wrapper whose safety depends on its caller; otherwise
wrap the call in a safe function with an `unsafe` block inside, as std and core do.

```eider
extern "c" fn toupper(c: i32) -> i32

unsafe fn upper(c: u8) -> u8 uses ffi {
    toupper(c as i32) as u8
}

fn shout(c: u8) -> u8 uses ffi {
    unsafe { upper(c) }
}

fn main() uses io, ffi {
    print(shout(97))
}
```

```output
65
```

### `ffi` across packages

Inside a package, `ffi` propagates like any capability: `shout` above makes `main` declare
`ffi`. Across a package boundary it doesn't: a program calling core's or std's wrappers
needs only their real capabilities (`fs`, `io`, ...). A package with unmanaged code (an
`extern`, an `unsafe fn` or an `unsafe` block) must instead be granted `ffi` by the packages
that depend on it, in their `eider.toml` (E0204). See
[Capabilities](capabilities.md#ffi-stays-inside-its-package).

### Owning a C resource

A handle a C library gives out is released once, on every way out of its scope, by a record with its own `Drop`
(`std/fd`'s `fd.Owned` for descriptors; [the unsafe contract](unsafe-contract.md#owning-a-c-resource)). A record with its
own `Drop` is not C-safe (E0803) and has no `Default` (E0601).

> **Note:** An extern function or an `unsafe fn` can't be used as a function value (`let f: fn(i32) -> i32 = abs` is
> E0802), because the value could then be called without `unsafe`. Wrap it in a closure:
> `|n: i32| -> i32 { unsafe { abs(n) } }`.

## Exporting functions

`export fn` makes a function callable from C. An exported function:

- can't be generic (E0805);
- takes and returns C-safe types: integers, `f32`, `f64`, `bool`, `str`, `()` as the result, and records
  whose fields are C-safe (recursively), passed by value (E0803 otherwise). A record with
  its own `Drop` can't cross (E0803);
- takes and returns `String`, `List[u8]`, and `Mutex[T]` for a record or enum `T` without type parameters ([below](#text-bytes-and-state));
- is otherwise an ordinary function, callable from Eider as well.

```text
export_fn = "export" fn_item
```

`eider emit-header <file.ei>` prints the C header; `eider build --lib <file.ei> -o name`
builds `libname.a`, `libname.so` and `name.h`, printing `built libname.a, libname.so,
name.h`. A library has no `main` (one is not required, and is ignored) and needs at least
one `export fn` (E0805 at 1:1). The library contains everything it needs, so a
C program links only it. The shared library shows only the functions that the header declares. So it can be loaded into a
program that has its own copy of a C library that yours uses too, and each calls its own.

```eider
type Vec2 = { x: i32, y: i32 }

export fn add(a: i32, b: i32) -> i32 { a + b }

export fn dot(a: Vec2, b: Vec2) -> i64 {
    (a.x as i64) * (b.x as i64) + (a.y as i64) * (b.y as i64)
}

export fn is_even(n: u32) -> bool { n % 2 == 0 }

export fn greeting() -> str { "hello from eider" }

fn main() uses io {
    print(dot(Vec2(1, 2), Vec2(3, 4)))
}
```

```output
11
```

For a file `mathlib.ei` with these functions, `eider emit-header mathlib.ei` prints:

```c
/* generated by eider: C interface */
#ifndef EIDER_MATHLIB_H
#define EIDER_MATHLIB_H
#include <stdint.h>
#include <stdbool.h>
#ifdef EIDER_MATHLIB_PREFIXED
#define R_Vec2 mathlib_R_Vec2
#endif
#ifdef __cplusplus
extern "C" {
#endif
typedef struct R_Vec2 R_Vec2;
struct R_Vec2 { int32_t f_x; int32_t f_y; };
int32_t eider_add(int32_t a, int32_t b);
int64_t eider_dot(R_Vec2 a, R_Vec2 b);
bool eider_is_even(uint32_t n);
const char* eider_greeting(void);
#ifdef __cplusplus
}
#endif
#ifdef EIDER_MATHLIB_PREFIXED
#undef R_Vec2
#endif
#endif
```

and a C program uses it as:

```c
#include <stdio.h>
#include "mathlib.h"

int main(void) {
    R_Vec2 a = { 1, 2 }, b = { 3, 4 };
    printf("%d %lld\n", eider_add(40, 2), (long long)eider_dot(a, b));
    return 0;
}
```

### Text, bytes and state

```eider
type Counter = { total: i64 }

export fn shout(s: String) -> String { "{s}!" }
export fn counter_new() -> Mutex[Counter] { Mutex.new(Counter(0)) }
export fn counter_add(c: Mutex[Counter], n: i64) { c.modify(|inout v| { v.total += n }) }
fn main() {}
```

The header has, for these exports:

```c
typedef struct { char *ptr; size_t len; } eider_string;
void eider_free(void *ptr);
typedef struct eider_Counter eider_Counter;
void eider_Counter_release(eider_Counter *handle);
eider_string eider_shout(const char *s, size_t s_len);
eider_Counter *eider_counter_new(void);
void eider_counter_add(eider_Counter *c, int64_t n);
```

- **An argument** of type `String` or `List[u8]` is a pointer and a length. The bytes are copied, so C may change or free its own
  when the call returns. The pointer may be null when the length is 0. A `String` that isn't UTF-8 or has a zero byte in it is a trap.
- **A result** of these types is an `eider_string` or `eider_bytes` (`uint8_t *ptr`). C owns `ptr` and frees it once with
  `eider_free`, on any thread. A string's `ptr` is never null, and a zero byte that `len` doesn't count follows the text.
- **A `Mutex[T]`** is a pointer to `eider_<T>`, whose content C can't see. C owns a returned handle and gives it back once with
  `eider_<T>_release`, after every call that uses it has returned. An export only borrows a handle it is passed. A task that keeps
  the `Mutex` keeps the state alive after the release.
- **Threads.** Calls on one handle may come from several threads at the same time. Each `update`, `modify`, `get` and `set` is one
  step, and another thread may come between two of them.
- A null handle in a call is a trap; `eider_free` and the release functions ignore a null pointer. As with any pointer in C,
  nothing detects a handle used after its release or a pointer freed twice.
- An `export fn` can't have the name of one of these functions, such as `free` next to an export that returns a `String` (E0805).

WebAssembly exports take text and bytes too, but no handles ([WebAssembly](#webassembly)).

**Callbacks.** In a program (`build`, `run`, `test`) the same `eider_<name>` functions are defined for the C
code it links, so C can call the program back (not for WebAssembly). If the C code defines a function of the same name,
its definition is used, and an export whose
symbol an `extern "c"` of the program binds is not defined. In a callback there is no enclosing
`Task.catch` or test: a trap not contained inside it ends the process with 101. A wait blocks the
thread (the task is not parked). The capabilities of an export are not required of `main`. See the
[guide](../guide/ffi.md#calling-back-into-a-program) and [the unsafe
contract](unsafe-contract.md#what-you-promise).

### Names and the type mapping

The C function for `export fn f` in the entry module is `eider_f`; for a function of an
imported module it is `eider_<module>__f` (`eider_units__twice`). A record `R` becomes
`struct R_R` with a typedef `R_R`, and its fields `f_<name>`.

| Eider | C |
|---|---|
| `i16`, `i32`, `i64` | `int16_t`, `int32_t`, `int64_t` |
| `u8`, `u16`, `u32`, `u64` | `uint8_t`, `uint16_t`, `uint32_t`, `uint64_t` |
| `f32`, `f64` | `float`, `double` |
| `usize` | `uint64_t` |
| `bool` | `bool` (`<stdbool.h>`) |
| `str` | `const char *` (NUL-terminated; neither side frees it) |
| `String` (exports) | in: `const char *s, size_t s_len`; out: `eider_string` |
| `List[u8]` (exports) | in: `const uint8_t *b, size_t b_len`; out: `eider_bytes` |
| `Mutex[T]` (exports) | `eider_<T> *` |
| `()` result | `void` |
| record of C-safe fields | `struct R_<name>`, by value |

A trap inside an exported function (an overflow, a failed bounds check, a `panic`) prints
`eider: runtime error: <msg> (lib:<line>)` and exits the process with 101, as in an Eider
program; it doesn't return to C.

> **Note:** A header's include guard is `EIDER_<NAME>_H`, from the library's name (`-o`'s
> file name, else the source's stem; upper case, other bytes than letters and digits as `_`),
> so the headers of two Eider libraries can be included in one C file. When both export a record of the same name,
> define `EIDER_<NAME>_PREFIXED` before each include: the types are then called `<name>_R_<record>`.

## WebAssembly

`eider build --wasm <file.ei> [-o name]` compiles the program as a library to WebAssembly
(it needs clang with its wasm32 target, and wasm-ld) and writes `name.wasm`, `name.d.ts` and a JS
loader `name.js`. `check --wasm` and `emit-header --wasm` check and describe it. Exports
are more restricted (E0806, checked only with `--wasm`):

- parameters are integers, `f32`, `f64`, `bool`, `String` or `List[u8]`; the result is one of those or `()`;
- the program may not use threads (`spawn`, `Task`, `Mutex`, `Chan`; reported at 1:1).

Output goes through the host (`print` calls the loader's write function), and a trap
stops the module (a WebAssembly `unreachable`) after its message is printed.

> **Note:** Records, other Lists, `Option` and `Result` can't cross the WebAssembly boundary. The
> [WebAssembly guide](../guide/wasm.md) shows how to pass data as text or bytes instead.
