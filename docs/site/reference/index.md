# Language reference

Use the reference when you know what you want to do and need the exact rule: what a construct accepts, what it does in an
edge case, what an error means. To learn Eider, start with [Getting started](../guide/getting-started.md) and
[the tour](../guide/tour.md); the guides explain how to get a job done.

**You have an error message with a code?** Go to [Error codes](errors.md): each has its reason and its fix.

## Contents

Find your question; the page answers it.

| Your question | Page |
|---|---|
| **Writing code** | |
| How do I write a string with quotes, several lines, or a number with two decimals in it? | [Lexical structure](lexical.md#string-literals) |
| Which number types are there, and what happens on overflow? | [Types](types.md#integer-types) |
| What can I do with a `String`, a `List`, a `Map`? | [Types](types.md#listt) |
| How do I convert one type to another? | [Types](types.md#conversions-as) |
| How do I declare a function, a record, an enum, a constant, a method? | [Items](items.md) |
| How do I give a parameter a default value? | [Items](items.md#default-and-named-arguments) |
| Which operator goes first? Where can I use an `if` as a value? | [Expressions](expressions.md#operator-precedence) |
| How do loops, `defer` and `let ... else` work? | [Statements](statements.md) |
| What can stand in a `match` arm? | [Patterns](patterns.md) |
| **Values and memory** | |
| Is this a copy, or a second name for the same thing? | [Memory model](memory.md#let-references-and-owned-values) |
| Why can't I change this variable here? | [Memory model](memory.md#the-protection-rule) |
| How do I share a value that changes? | [`Ref[T]`](memory.md#reft), [`Mutex[T]`](concurrency.md#mutext) |
| When is a file or a lock released? | [Memory model](memory.md#drop-order), [Drop](traits.md#drop) |
| **Code for many types** | |
| How do I write one function for several types? | [Traits and generics](traits.md) |
| How does my type print, compare, sort, or become a Map key? | [Traits and generics](traits.md#own-impls) |
| How do I produce values one at a time? | [Generators](generators.md) |
| **What a program may do** | |
| What does `uses io` mean, and what may a library do? | [Capabilities](capabilities.md) |
| How do I run things at the same time? | [Concurrency](concurrency.md) |
| What do the exit code and `eider: runtime error` mean? | [Runtime behaviour](runtime.md) |
| **Files, packages and C** | |
| How do I split a program over files? What goes in `eider.toml`? | [Modules and packages](modules.md) |
| How do I call C, or call Eider from C? | [C interop](ffi.md) |
| What must I check before I write `unsafe`? | [The unsafe contract](unsafe-contract.md) |
| **At compile time** | |
| How do I compute a table, or embed a file, when I build? | [Compile-time evaluation](comptime.md) |
| How do I attach data to a field? | [Attributes](attributes.md) |
| How do I write code that works on any record's fields? | [Comptime reflection](reflection.md) |
| **For tools and for checking the language** | |
| What is the complete syntax? | [Grammar](grammar.md) |
| What are the exact ownership rules, and their known gaps? | [Ownership: the specification](ownership.md) |

For the functions of the standard library, see [std](api:std) and [core](api:core).

## The language in brief

- **Values.** Everything is a value; there are no pointers and no null. `let` of something stored gives it a second,
  read-only name, `let mut` a name that can change it, and `.copy()` makes an independent value. Passing and returning
  large values is cheap.
- **Safety.** Integer overflow, an index out of bounds and a failed conversion stop the program in every build. A write
  that would change or free something still in use is a compile error. Threads share data only through `Mutex` and `Chan`.
- **Errors and absence** are `Result` and `Option`, with `?` to pass them on. Every `match` handles every case.
- **Effects** are declared: a function that does I/O says `uses io`, and a dependency gets only the capabilities you grant
  it.
- **Generics.** A generic function is compiled separately for each type you use it with; `dyn Trait` is the choice for
  values of mixed types. Printing, comparing, copying and the other built-in operations are traits, and
  ordinary types have them without any code.

## Not yet in the language

Eider is alpha, and these are missing today:

- a `char` type, built-in `Decimal` and `BigInt`, and the integer types `i8`, `i128`, `u128` and `isize`;
- `select` as part of the language: use the one in [`std/chan`](api:std/chan);
- records, Lists other than `List[u8]`, `Option` and `Result` across the WebAssembly boundary.

## Compiler versions

The examples in this reference are tested: programs are compiled and run and their output compared, and examples that must
not compile are checked to fail with the code shown. The version you have may differ from the one described here:
`eider version` shows yours, and [Compatibility and migration](../tooling/compatibility.md) lists what changed.
