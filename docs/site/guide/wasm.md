# Run Eider in the browser and in Node

Write a function once in Eider and call it from JavaScript or TypeScript. This is useful for rules that the server and the page
must agree on, such as prices and checks, and for work that is slow in JavaScript. You get a WebAssembly module, a small loader
and TypeScript types; there is no other runtime to install.

```eider,ignore
// calc.ei
export fn add(a: i32, b: i32) -> i32 { a + b }

export fn greet(name: String) -> String { "hello, {name}" }

export fn checksum(data: List[u8]) -> u64 {
    let mut t: u64 = 0
    for b in data { t += b as u64 }
    t
}

export fn div(a: i32, b: i32) -> i32 { a / b }

export fn log_twice(n: i32) uses io {
    print(n)
    print(n * 2)
}
```

```text
$ eider build --wasm calc.ei
built calc.wasm, calc.d.ts, calc.js
```

```js
// main.mjs
import { readFileSync } from "node:fs";
import { load } from "./calc.js";

const calc = await load(readFileSync("calc.wasm"));
console.log(calc.add(2, 3), calc.greet("world"), calc.checksum(new Uint8Array([1, 2])));
calc.log_twice(21);
```

```text
$ node main.mjs
5 hello, world 3n
21
42
```

In a browser, give `load` the bytes that `fetch` gets:

```js
const calc = await load(await (await fetch("calc.wasm")).arrayBuffer());
```

`eider new shared --template wasm` starts a package like this.

## What you need

clang with the `wasm32` target, and `wasm-ld`, which is in the `lld` package of most Linux distributions. If your default clang
can't do it, name another in `WASM_CC`. When something is missing, the build says so:

```text
eiderc: wasm build failed (needs clang with the wasm32 target and wasm-ld; set WASM_CC to override)
```

## Which types can cross

Inside the module everything works as usual: records, lists, maps, closures. The exported functions are limited to these:

| Eider | JavaScript |
|---|---|
| integers up to 32 bits, `f32`, `f64` | `number` |
| `i64`, `u64`, `usize` | `bigint`: write `5n` |
| `bool` | `boolean` |
| `String` | `string` |
| `List[u8]` | `Uint8Array` |
| no result | `undefined` |

Records, other lists, `Option` and `Result` can't cross yet. Pass JSON text for those: take a `String`, read it with
[eider-json](json.md), and return a `String`. The [Eider Shop](https://github.com/eider-lang/eider-example-shopping-service) runs
its prices and checks that way, in the server and in the page.

Any other type is an error, also from `eider check --wasm calc.ei`, which builds nothing:

```text
error[E0806]: parameter `name` has type str; WebAssembly exports take only integers, f32, f64, bool, String and List[u8]
```

Text and bytes are copied in and out, and freed for you. The loader throws a `TypeError` for a wrong value where a string or bytes
belong, and for a string with a NUL character in it. It doesn't check numbers, so let TypeScript do that.

## When something goes wrong inside

An error that would stop a native program, such as a division by zero, becomes a JavaScript exception:

```js
try {
  calc.div(1, 0);
} catch (e) {
  console.log("trapped:", e.constructor.name);
}
```

```text
eider: runtime error: division by zero (lib:12)
trapped: RuntimeError
```

Load the module again after that. The function stopped in the middle, so its data may be half changed.

## Give the module something from the page

A module has no files, no network and no environment. What it needs from outside, you give it as a function. Declare it in Eider
without a body:

```eider,ignore
extern "c" fn host_scale(v: i32) -> i32

export fn scaled_sum(n: i32) -> i32 uses ffi {
    let mut t: i32 = 0
    for i in 0..n {
        let s = unsafe { host_scale(i) }
        t += s
    }
    t
}
```

and pass it when you load the module:

```js
const m = await load(wasm, { host_scale: (v) => v * 10 });
console.log(m.scaled_sum(4));    // 60
```

The call needs `ffi` and `unsafe` because the compiler can't check what the page does ([Use C libraries](ffi.md)). TypeScript
knows the function's type, and leaving it out is a clear error:

```text
imports.host_scale is missing: the module declares it `extern`, so the host supplies it
```

A `str` argument arrives as a number, the address of text that ends with a zero byte in the module's `memory`.

## Catch what the module prints

`print` goes to standard output in Node and to `console.log` elsewhere. To send it somewhere else, pass `eider_write`:

```js
let text = "";
const calc = await load(wasm, {
  eider_write(address, length, memory) {
    text += new TextDecoder().decode(new Uint8Array(memory.buffer, address, length));
  },
});
```

## Limits

- No tasks and no threads: `spawn`, `Task`, `Mutex` and `Chan` are error E0806.
- No files, sockets, processes or environment variables. A module that uses them, also through a library, doesn't build (E0806).
- A module has no `main` and needs at least one `export fn` (E0805).
- `exp`, `sin`, `pow` and the like come from JavaScript's `Math`, so their last digits can differ from a native program's.

## Common errors

| Message | Cause, and what to do |
|---|---|
| `WebAssembly exports take only integers, f32, f64, bool, String and List[u8]` (E0806) | Pass other data as text, such as JSON, or as bytes |
| `` `std.fs` isn't available when targeting WebAssembly `` (E0806) | The program imports a module for files, the network or threads. Let the page read the file and pass the text |
| `threads ... aren't available when targeting WebAssembly` (E0806) | The program starts tasks itself. Do the work in one function, and let the page call it |
| ``a library needs at least one `export fn` `` (E0805) | Write `export` before the functions that JavaScript calls |

## Next

- [The Eider Shop](https://github.com/eider-lang/eider-example-shopping-service): one set of rules for the server and the page
- [Use C libraries, and use Eider from C](ffi.md)
