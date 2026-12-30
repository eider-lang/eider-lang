# Numbers: integers and floats

Eider stops your program when a number doesn't fit, instead of going on with a wrong one, and it never converts between number types
without being asked. This page helps you choose a type, convert safely, and avoid the usual surprises with floats.

## Choose a type

| You have | Use |
|---|---|
| a count, an identifier, money in cents | `i32` or `i64`; `u32` or `u64` if it is never negative |
| a size, a length or a position in a list | `usize`: what `len()` returns and `xs[i]` takes |
| bytes | `u8` |
| a measurement, a ratio, a coordinate | `f64` |
| very many floats, or a C or GPU interface that asks for them | `f32` |

Integers are exact. Floats are not, so don't keep money in one: `0.1 + 0.2` is not `0.3`. Keep the cents in an `i64` and convert when
you show them:

```eider
import std.math

fn main() uses io {
    let cents: i64 = 1999
    let price = (cents as f64) / 100.0
    print("{price:.2}")

    let a = 0.1 + 0.2
    print(a == 0.3)
    print((a - 0.3).abs() < 1e-9)
}
```

```output
19.99
false
true
```

As the last line shows, compare two computed floats with a tolerance and not with `==`.

There is no `i8`, no 128-bit integer, and no decimal or big integer type yet.

## Convert between types

Two different number types don't mix, so that no digits get lost where you don't see it:

```eider,compile_fail=E0401
fn main() uses io {
    let n = 2
    print(1.5 * n)
}
```

```text
error[E0401]: expected f64, found i32
  --> main.ei:3:17
  |
3 |     print(1.5 * n)
  |                 ^
  help: integers and floats don't mix implicitly; convert with `value as f64`
```

Write `1.5 * (n as f64)`. For the same reason a float needs its point: `let x: f64 = 1.0`, not `1`.

`as` also checks the value. If it doesn't fit the new type, the program stops with `integer conversion out of range` or `float
conversion out of range`. From a float to an integer, `as` cuts off the fraction: `3.9 as i32` is `3`.

When a number comes from outside the program, ask first instead. The conversions in `std/math` give an `Option`:

```eider
import std.math

fn main() uses io {
    let inputs = [3.9, -2.5, 1e20, 0.0 / 0.0]
    for x in inputs {
        match x.to_i32() {
            Some(n) => print("{x} -> {n}")
            None => print("{x} does not fit")
        }
    }
}
```

```output
3.9 -> 3
-2.5 -> -2
1e20 does not fit
NaN does not fit
```

## Handle overflow

`+`, `-` and `*` stop the program when the result doesn't fit (`integer overflow in +`), and so does a division by zero. When a user can
cause that, check the calculation with `std/checked`. When you want the number to wrap around, as in a hash, use `+%`, `-%` and `*%`:

```eider
import std.checked

fn main() uses io {
    let stock: u8 = 250
    print(stock.checked_add(10))
    print(stock.checked_add(5))
    print(stock +% 10)
    print(u8.MAX)
}
```

```output
None
Some(255)
4
255
```

`u8.MAX` is one of the [limits that each type has](../reference/types.md#limits-of-the-numeric-types), such as `i64.MIN` and
`f64.INFINITY`.

## Read and print numbers

`print` writes a float as the shortest text that gives the same number when it is read back. A format after `:` sets the decimals, the
width and the sign. `std/strings` reads numbers from text and gives a `Result`:

```eider
import std.strings

fn main() uses io {
    let x = 2.0 / 3.0
    print(x)
    print("{x:.2}|{x:8.3}|{x:+.1}|{x:08.2}")

    match strings.parse_f64("1.5e3") {
        Ok(v) => print(v)
        Err(e) => print(e)
    }
    print(strings.parse_i64("12 apples").is_err())
}
```

```output
0.6666666666666666
0.67|   0.667|+0.7|00000.67
1500.0
true
```

[Interpolation](../reference/lexical.md#interpolation) lists the formats.

## Calculate

`import std.math` adds methods to floats: `sqrt`, `pow`, `sin`, `ln`, `floor`, `round`, `abs`, `min`, `max`, `clamp`, `is_nan` and more. It
also has constants such as `math.PI`. See [std/math](api:std/math).

## Sort floats, and find the largest

A calculation with no answer, such as `0.0 / 0.0`, gives NaN ("not a number"). A NaN is not smaller, larger or equal to anything, itself
included, so a list that contains one has no natural order. That is why the compiler refuses to sort floats, or to use them as the keys
of a map, until you say what you want:

```text
error[E0601]: type f64 doesn't implement trait `Ord` (required by `sort.sort`)
```

Leave the NaNs out, and sort with `total_cmp`, which orders any two floats. `max` ignores a NaN by itself:

```eider
import std.math
import std.sort

fn main() uses io {
    let xs = List[2.5, 0.0 / 0.0, -1.0, 7.0]
    let known = xs.filter(|x| !x.is_nan())
    print(sort.sort_by(known, |a: f64, b: f64| -> Ordering a.total_cmp(b)))

    let mut best = xs[0]
    for x in xs { best = best.max(x) }
    print(best)
}
```

```output
[-1.0, 2.5, 7.0]
7.0
```

If you leave the NaNs in, `total_cmp` puts each at the start or at the end. Which one can differ between a debug and a release build.

As the key of a map, use a rounded integer, such as the cents.

## Common errors

| Message | Cause, and what to do |
|---|---|
| `expected f64, found i32` (E0401) | Convert one side: `1.5 * (count as f64)` |
| `expected usize, found i32` (E0401) | Convert it, or declare the number as `usize` from the start |
| `integer overflow in -`, when the program runs | Often `xs.len() - 1` for an empty list: a `usize` can't go below 0. Check `xs.len() > 0` first |
| `integer conversion out of range`, when the program runs | `as` stops the program when the value doesn't fit the new type. Use a larger type, or [check first](#convert-between-types) |
| `expected Result[i32, ...], found i32` (E0401) | Reading a number from text can fail: `strings.parse_i32(text)?`, or handle it with `match` |

## Where to go next

- [Types](../reference/types.md#integer-types): the exact rules for every operation.
- [WebAssembly](wasm.md): what numbers become in JavaScript.
