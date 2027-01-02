# Use C libraries, and use Eider from C

Eider programs can call functions of the C library or of any C library you have, and a C or C++ program can call functions written
in Eider. Use it to reach code that already exists, or to move one part of a C program to Eider. The compiler can't check C, so
calls to it are marked, and you always see where your program leaves the safe language.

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

## Call a C function

It takes three things:

1. **A declaration**, `extern "c" fn`, with the C function's name and types and no body.
2. **`uses ffi`** on the function that makes the call, so that callers can see it ([Capabilities](capabilities.md)).
3. **`unsafe { ... }`** around the call. With it you promise that the C function behaves with these arguments: that it doesn't
   read or write memory it shouldn't. Get this wrong and the program can crash or go on with damaged data.

Without the `unsafe` the program doesn't compile:

```eider,compile_fail=E0802
extern "c" fn abs(n: i32) -> i32

fn main() uses io, ffi {
    print(abs(-1))
}
```

```text
error[E0802]: call to C function `abs` is only allowed in an `unsafe` block or `unsafe fn`
  help: wrap the call: `unsafe { ... }`
```

Write the declaration with care. Nothing compares it with the C header, and a wrong type gives wrong values or a crash. These
types can cross:

| Eider | C |
|---|---|
| `i8` to `i64`, `u8` to `u64` | `int8_t` to `int64_t`, `uint8_t` to `uint64_t` |
| `usize` | `size_t` |
| `f32`, `f64`, `bool` | `float`, `double`, `bool` |
| `str` | `const char *`, text that ends with a zero byte |
| `List[u8]`, as a parameter | two parameters: `const uint8_t *data, uint64_t length` |
| `inout List[u8]`, as a parameter | `uint8_t *data, uint64_t length`, which C may write to |
| no result | `void` |

Any other type is error E0803. When a C function wants a struct, a pointer or a callback, write a small C function that takes the
types above and calls it.

### Keep the unsafe part small

Wrap the call in an ordinary function. The rest of your program then needs no `unsafe`:

```eider
extern "c" fn toupper(c: i32) -> i32

/// ASCII upper case, through the C library.
fn upper(c: u8) -> u8 uses ffi {
    unsafe { toupper(c as i32) as u8 }
}

fn shout(s: String) -> String uses ffi {
    let mut out = String.from("")
    for c in s.bytes() { out.push_byte(upper(c)) }
    out
}

fn main() uses io, ffi {
    print(shout(String.from("quiet please")))
}
```

```output
QUIET PLEASE
```

### Let C fill a buffer

Pass a list with `inout`. It must already have the length that C will write:

```eider
extern "c" fn getentropy(inout buf: List[u8]) -> i32

fn main() uses io, ffi {
    let mut key: List[u8] = List[0, 0, 0, 0, 0, 0, 0, 0]
    let status = unsafe { getentropy(inout key) }
    print(status)
    print(key.len())
}
```

```output
0
8
```

If C writes past the end of the list, your program stops with an error that names the C function. Even one byte too many is caught.

Eider can't catch every mistake in C code. It misses a write that lands far past the end, or before the start of the list.

## Link a C library

The C library itself is always there. For another one, pass its name with `-l`, and its directory through `EIDER_CFLAGS` if the
linker doesn't find it:

```sh
eider run app.ei -l z
EIDER_CFLAGS="-L/opt/foo/lib" eider run app.ei -l foo
```

In a package, write it down once in `eider.toml`. Everybody who uses the package then gets the library linked without doing
anything:

```toml
[ffi]
symbols = ["crc32", "zlibVersion"]
libs = ["z"]
```

`symbols` lists the C functions the package may declare. Another one is error E0814, so a reviewer sees every new C function in
this file. `eider lint` suggests the table when it is missing.

### Build C and C++ code with your package

When the C code is yours, or comes as source files, put it in the package and list it. `eider build`, `run` and `test` then compile
it. You need no Makefile, and neither does anyone who uses the package:

```toml
[ffi]
symbols = ["fast_sum"]
sources = ["c/*.c", "c/simd/*.cpp"]
include = ["c/include"]
flags = ["-DNDEBUG", "-std=c11"]

[ffi.windows]
sources = ["c/windows/clock.c"]
libs = ["ws2_32"]
```

`[ffi.windows]`, `[ffi.linux]` and `[ffi.macos]` add what only one system needs. Eider compiles a file again only when the
file, a header that it includes, or the flags changed. [The reference](../reference/ffi.md#c-and-c-code-in-a-package) has all the keys.

### Use C code from the internet

Name the file and its checksum, and use it with `@` and the name you gave it. This package builds zlib from its source code:

```toml
[ffi]
symbols = ["crc32", "zlibVersion"]
sources = ["@zlib/*.c"]
flags = ["-DHAVE_UNISTD_H"]

[download.zlib]
url = "https://github.com/madler/zlib/releases/download/v1.3.1/zlib-1.3.1.tar.gz"
sha256 = "9a93b2b7dfdac77ceba5a558a580e74667dd6fede4585b91eefb60f03b72df23"
```

The first build downloads it; later ones need no network. If the file ever changes at its source, the build stops. It works for
libraries that are built already, too: `libs = ["@engine/lib/libengine.a"]`.

### Give a package permission to call C

A package that calls C needs a grant from each project that depends on it. `eider add` writes it, and it looks like this:

```toml
[deps.zlib_binding]
path = "../zlib_binding"
uses = ["ffi"]
```

The project's own functions don't need `uses ffi` to call such a package: only what the package really reaches, such as `fs`,
shows ([more](capabilities.md#ffi-unmanaged-code-stays-in-its-package)).

## Call Eider from C and C++

Mark the functions with `export` and build a library:

```eider,ignore
// temps.ei
type Reading = { celsius: i32, sensor: u32 }

export fn to_fahrenheit(c: i32) -> i32 { c * 9 / 5 + 32 }

export fn warmer(a: Reading, b: Reading) -> u32 {
    if a.celsius >= b.celsius { a.sensor } else { b.sensor }
}

export fn unit() -> str { "Fahrenheit" }
```

```text
$ eider build --lib temps.ei -o temps
built libtemps.a, libtemps.so, temps.h
```

After an edit, only what changed is compiled again. For the library that you ship, add `--release`: it takes longer to build, and the
result is faster.

In C, each function has `eider_` in front of its name, and a record is a struct `R_<name>` whose fields begin with `f_`. The
header `temps.h` has them all:

```c
typedef struct R_Reading R_Reading;
struct R_Reading { int32_t f_celsius; uint32_t f_sensor; };
int32_t eider_to_fahrenheit(int32_t c);
uint32_t eider_warmer(R_Reading a, R_Reading b);
const char* eider_unit(void);
```

```c
#include <stdio.h>
#include "temps.h"

int main(void) {
    printf("%d %s\n", eider_to_fahrenheit(100), eider_unit());
    R_Reading a = { 21, 1 }, b = { 25, 2 };
    printf("warmer: sensor %u\n", eider_warmer(a, b));
    return 0;
}
```

```sh
cc -std=c11 -o app app.c libtemps.a              # static
cc -std=c11 -o app app.c -L. -ltemps             # shared: run it with LD_LIBRARY_PATH=.
```

```text
212 Fahrenheit
warmer: sensor 2
```

C++ includes the same header.

A library that uses `core.crypto`, or a package with C libraries of its own, needs more when you link the archive (`.a`). Eider then prints a
line for each argument to add:

```text
$ eider build --lib sign.ei -o sign
built libsign.a, libsign.so, sign.h
link with -L/home/you/.eider/lib/crypto/awslc
link with -leider_crypto
```

```sh
cc -std=c11 -o app app.c libsign.a -L/home/you/.eider/lib/crypto/awslc -leider_crypto
```

The shared library already has them.

- An exported function can't be generic (E0805). [The reference](../reference/ffi.md#exporting-functions) lists the types it can take and return.
- **An error that stops an Eider program also stops the C program.** An overflow or an index out of range ends the process with
  exit code 101, so check the input first.
- `eider check --lib temps.ei` checks a library without building it, and `eider emit-header temps.ei` prints the header.
- If two Eider libraries export a record of the same name, write `#define EIDER_TEMPS_PREFIXED` before you include `temps.h`. The
  record is then `temps_R_Reading`.

### Pass text and bytes, and keep state

A `String` or a `List[u8]` crosses in both directions. State that must live between calls goes in a `Mutex`, which C holds as a
pointer without seeing what is inside:

```eider,ignore
// notes.ei
import std.strings

type Notes = { lines: List[String] }

export fn notes_new() -> Mutex[Notes] { Mutex.new(Notes(List.new())) }

export fn notes_add(n: Mutex[Notes], line: String) {
    n.modify(|inout v| { v.lines.push(line) })
}

export fn notes_text(n: Mutex[Notes]) -> String { strings.join(n.get().lines, "\n") }
```

```c
#include <stdio.h>
#include <string.h>
#include "notes.h"

int main(void) {
    eider_Notes *n = eider_notes_new();
    const char *line = "buy bread";
    eider_notes_add(n, line, strlen(line));
    eider_notes_add(n, "call Ana", 8);
    eider_string s = eider_notes_text(n);
    printf("%s\n", s.ptr);
    eider_free(s.ptr);
    eider_Notes_release(n);
    return 0;
}
```

```text
buy bread
call Ana
```

- What goes in is copied. What comes out is yours: free it once with `eider_free`.
- Release a handle once, when no call uses it any more.
- Several threads may call with the same handle at the same time. Do a check and the change that depends on it in one `modify`.
- Text must be UTF-8, or the process ends. For text you can't trust, take a `List[u8]` and convert it with `String.from_utf8`.
- A call that waits, for example on a `Chan`, holds the thread that made it. In a program with an event loop, make that call from
  another thread.

## Calling back into a program

C code that your program links can call the program's own `export fn`s:

```c
/* sum.c */
#include <stdint.h>
int32_t eider_price(int32_t item);

int32_t total(int32_t n) {
    int32_t t = 0;
    for (int32_t i = 0; i < n; i++) t += eider_price(i);
    return t;
}
```

```eider,ignore
// app.ei
extern "c" fn total(n: i32) -> i32

export fn price(item: i32) -> i32 { item * 10 }

fn main() uses io, ffi {
    let t = unsafe { total(4) }
    print(t)
}
```

```sh
cc -c sum.c && ar rcs libsum.a sum.o
EIDER_CFLAGS="-L." eider run app.ei -l sum          # 60
```

What to know before you rely on it:

- The callback sees its arguments and nothing else. Eider has no global variables, and an `extern "c"` function can't take a handle to
  your program's data yet. A callback can return a handle that C passes to later ones.
- An error in the callback, such as an overflow, ends the process, even inside a `Task.catch` around the call to C.
- A callback that waits holds its thread. C may call back from a thread of its own, but not after `main` has returned.
- The compiler doesn't know that C calls the function. Declare what it `uses` on the function that calls C.
- A `str` that C passes must be UTF-8, end with a zero byte, and stay valid while the callback uses it.
- A library that the program opens later with `dlopen` doesn't find the function.

## Common errors

| Message | Cause, and what to do |
|---|---|
| ``expected the ABI string: `extern "c" fn ...` `` (E0001) | The `c` is a small letter |
| `only allowed in an unsafe block` (E0802) | Write `unsafe { abs(-42) }` |
| `requires capability ffi` (E0201) | Add `ffi` to the function's `uses` |
| ``undefined reference to `...` ``, then `linking the program failed` | The C function's name is misspelled, or its library isn't linked: see [Link a C library](#link-a-c-library) |
| ``no file matches `...` in `sources` `` | The path is misspelled. It starts at the folder of `eider.toml` |
| ``the flag `...` is not allowed in `flags` `` | Use `include` for folders with headers and `libs` for libraries; the reference has [the flags you can use](../reference/ffi.md#c-and-c-code-in-a-package) |
| The program crashes, or gives strange results | The declaration doesn't match the C function. Compare the types with [the table](../reference/ffi.md), then run it with [`--sanitize`](debugging.md#it-crashes-in-c-code) |

## Next

- [The unsafe contract](../reference/unsafe-contract.md): what `unsafe` promises, and how to own a C resource
- [C interop, the reference](../reference/ffi.md)
- [WebAssembly](wasm.md): the same `export fn`s, for JavaScript
