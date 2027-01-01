# Error codes

Did an error message bring you here? Find its code below. Each entry says what is wrong, why Eider refuses it, and how
to fix it, with a small program that fails and one that works.

## Reading a diagnostic

`eider check`, `build`, `run` and `test` print each error with its code, its message, and the line with a mark under the
place. A `help` or a `fix` follows when there is one:

```text
error[E0201]: call to `print` requires capability `io`
  --> main.ei:2:5
  |
2 |     print(1)
  |     ^
  fix: at 1:10 delete 0 insert " uses io"
error[E0401]: expected i32, found bool
  --> main.ei:3:18
  |
3 |     let x: i32 = true
  |                  ^
error: 2 errors
```

- **Start with the first error.** Several are reported at once, but not the ones that only follow from an earlier one.
- **A `fix:` can be applied as it stands:** at line 1, column 10, delete 0 bytes and insert ` uses io`. Editors offer it as
  a quick fix.
- **`--max-errors N`** shows at most N errors (default 100; `0` shows all). When some are left out, a final note says so.
- **Exit code.** A program that doesn't compile exits with 1, and nothing is built.
- Columns count characters (Unicode scalar values), not bytes.

For a tool, `--json` prints one JSON object per line on stdout, with the fix (if any) as data:

```json
{"error":"E0201","span":{"file":"main.ei","line":2,"col":5},"message":"call to `print` requires capability `io`","fix":{"at":{"line":1,"col":10},"delete":0,"insert":" uses io"}}
{"error":"E0401","span":{"file":"main.ei","line":3,"col":18},"message":"expected i32, found bool"}
```

An error marked `unsupported` instead of a code means that this version of Eider can't compile something yet.

## All codes

**Syntax**

| Code | What is wrong |
|---|---|
| [E0001](#e0001) | syntax error |
| [E0002](#e0002) | bitwise operators without parentheses |

**Names, types and matches**

| Code | What is wrong |
|---|---|
| [E0101](#e0101) | a match misses a case |
| [E0102](#e0102) | an arm that can never run |
| [E0103](#e0103) | if or match inside a larger expression |
| [E0107](#e0107) | a name defined twice |
| [E0108](#e0108) | a type that contains itself |
| [E0110](#e0110) | an unknown name |
| [E0111](#e0111) | an invalid type |
| [E0112](#e0112) | an unknown function, or no main |
| [E0113](#e0113) | an unknown field |
| [E0114](#e0114) | an unknown variant |
| [E0115](#e0115) | no such method |
| [E0116](#e0116) | a method named like a built-in one |
| [E0117](#e0117) | alternatives that bind different names |
| [E0118](#e0118) | a range pattern that matches nothing |
| [E0119](#e0119) | a method that two traits define |
| [E0120](#e0120) | an else that falls through |
| [E0121](#e0121) | a named argument that doesn't fit |
| [E0122](#e0122) | a default argument that is not allowed |
| [E0123](#e0123) | a generic type that never stops growing |
| [E0124](#e0124) | a closure or value that nothing uses |

**Capabilities**

| Code | What is wrong |
|---|---|
| [E0201](#e0201) | a missing capability |
| [E0203](#e0203) | an unknown capability |
| [E0204](#e0204) | a capability not granted to a package |

**Changing values, `inout`, references**

| Code | What is wrong |
|---|---|
| [E0301](#e0301) | a variable used twice in an inout call |
| [E0302](#e0302) | inout outside a parameter |
| [E0303](#e0303) | changing something read-only |
| [E0304](#e0304) | inout missing at the call |
| [E0305](#e0305) | a name declared twice in one block |
| [E0306](#e0306) | break or continue without a loop |
| [E0307](#e0307) | a mutable name for something read-only |
| [E0308](#e0308) | a change to something still in use |
| [E0309](#e0309) | a defer that leaves |
| [E0310](#e0310) | errdefer in a function that can't fail |

**Type checking**

| Code | What is wrong |
|---|---|
| [E0401](#e0401) | the wrong type |
| [E0402](#e0402) | `null` |
| [E0405](#e0405) | the wrong number of arguments |
| [E0406](#e0406) | a question mark that can't return |
| [E0409](#e0409) | a type that can't be worked out |
| [E0410](#e0410) | a pattern with the wrong number of parts |
| [E0411](#e0411) | a Ref shared between threads |
| [E0412](#e0412) | a format that doesn't fit the value |

**Constants**

| Code | What is wrong |
|---|---|
| [E0501](#e0501) | a constant that doesn't fit |
| [E0502](#e0502) | division by zero |
| [E0503](#e0503) | an index past the end of an array |
| [E0504](#e0504) | a constant that must be computed |
| [E0505](#e0505) | a shift by too many bits |
| [E0506](#e0506) | push_byte of a byte that isn't text |

**Traits**

| Code | What is wrong |
|---|---|
| [E0601](#e0601) | a trait the type doesn't have |
| [E0602](#e0602) | an impl that doesn't match its trait |
| [E0603](#e0603) | an unknown trait |
| [E0604](#e0604) | a built-in trait for someone else's type |
| [E0605](#e0605) | a missing bound |
| [E0606](#e0606) | a Drop that isn't allowed |
| [E0607](#e0607) | a trait that can't be dyn |
| [E0608](#e0608) | a capability hidden behind dyn |

**Map keys**

| Code | What is wrong |
|---|---|
| [E0701](#e0701) | a type that can't be a Map key |

**Modules, packages, C, WebAssembly, `comptime`, attributes, reflection, generators**

| Code | What is wrong |
|---|---|
| [E0801](#e0801) | something private to another file, package or type |
| [E0802](#e0802) | a C call outside unsafe |
| [E0803](#e0803) | a type that C doesn't have |
| [E0804](#e0804) | a module that can't be found |
| [E0805](#e0805) | an invalid export |
| [E0806](#e0806) | not available on WebAssembly |
| [E0807](#e0807) | a failed comptime evaluation |
| [E0808](#e0808) | two modules with one identity |
| [E0809](#e0809) | a package that isn't a dependency |
| [E0810](#e0810) | a package that can't be located |
| [E0811](#e0811) | a package for another Eider version |
| [E0812](#e0812) | an ambiguous package name |
| [E0813](#e0813) | one alias for two modules |
| [E0814](#e0814) | a C function the package doesn't list |
| [E0820](#e0820) | an unknown attribute |
| [E0821](#e0821) | an unknown attribute key |
| [E0822](#e0822) | a wrong attribute value or declaration |
| [E0823](#e0823) | something that its author has retired |
| [E0830](#e0830) | reflection on the wrong kind of type |
| [E0831](#e0831) | a compile-time name used as a value |
| [E0832](#e0832) | a condition not known at compile time |
| [E0833](#e0833) | a derived trait that a field lacks |
| [E0834](#e0834) | something a generator can't do |

## E0001

**The compiler can't read this line.** The message says what it expected at that place: a `)`, a `}`, a newline
between two statements, a name.

**Why:** the text isn't valid Eider, so its meaning can't be known. Often the mistake is a little before the
position shown: an unclosed bracket or string on the line above.

```eider,compile_fail=E0001
fn main() uses io {
    let x = 1 let y = 2
    print(x + y)
}
```

**Fix:** put each statement on its own line, or separate them with `;`.

```eider
fn main() uses io {
    let x = 1; let y = 2
    print(x + y)
}
```

```output
3
```

Eider has no `var`: a variable that changes is `let mut n = 1`. When the value is a variable, field or element, add
`.copy()` (`let mut n = p.x.copy()`), because `let mut` of a stored value is another name for it:

```eider,compile_fail=E0001
fn main() uses io {
    var n = 1
    n += 1
    print(n)
}
```

**Also E0001:**

- an unexpected character, an unterminated string or block comment, an unknown or refused string escape (`\0`, `\x80`,
  `\u{d800}`, ...; see [Lexical structure](lexical.md#string-literals)), a number that is too large, `0x` without digits;
- a keyword used as a name;
- `pub`, which older versions had: remove it ([Visibility](modules.md#visibility)); `private` or `internal` on a `test` or an
  `impl`, bounds on the type parameters of a type declaration, an `extern "c"` function with a
  body;
- a call of something that isn't a name (`only named functions can be called`): bind the function to a name first.

## E0002

**A bitwise operator (`&`, `|`, `^`, `<<`, `>>`) is mixed with another operator without parentheses.**

**Why:** languages disagree about what `x & 1 == 0` means, and a wrong guess is a silent bug. Eider asks you to
write what you mean.

```eider,compile_fail=E0002
fn is_even(x: u32) -> bool {
    x & 1 == 0
}
fn main() uses io { print(is_even(4)) }
```

**Fix:** the compiler suggests it.

```eider
fn is_even(x: u32) -> bool {
    (x & 1) == 0
}
fn main() uses io { print(is_even(4)) }
```

```output
true
```

The compiler's fix adds the parentheses that C and Rust would imply. Check that they are the ones you want.

What needs no parentheses: a shift as an operand of `&`, `|` or `^`, a comparison of shifts, and a chain of one operator
(`a | b | c`). See [Expressions](expressions.md#bitwise-operators-need-parentheses).

## E0101

**A `match` doesn't handle every value.** The message names a case that is missing: ``non-exhaustive match:
`Medium` is not handled``.

**Why:** without an arm for it, the program would have nothing to do when that value comes. When you add a variant to
an enum, this error shows you every `match` to update.

```eider,compile_fail=E0101
type Size = | Small | Medium | Large
fn limit(s: Size) -> u32 {
    match s {
        Small => 1
        Large => 3
    }
}
fn main() uses io { print(limit(Small)) }
```

**Fix:** add an arm for each missing case, or a `_` arm.

```eider
type Size = | Small | Medium | Large
fn limit(s: Size) -> u32 {
    match s {
        Small => 1
        Medium => 2
        Large => 3
    }
}
fn main() uses io { print(limit(Medium)) }
```

```output
2
```

Integers, text and other types with too many values to list need a `_` arm.

**Also E0101:** a `match` with no arms, and a pattern that can fail where nothing handles the failure: `let Some(x) = o`
without an `else`, `let (...) = e`, `for PATTERN in e`. Use `if let`, `match` or [`let ... else`](statements.md#let-else).

## E0102

**A `match` arm can never run,** because the arms above it already handle everything it matches: a variant or literal
repeated, or a pattern after `_`.

**Why:** arms are tried from top to bottom, so this code is dead, and that is usually a mistake in the order.

```eider,compile_fail=E0102
fn name(n: i32) -> str {
    match n {
        0 => "zero"
        _ => "many"
        1 => "one"
    }
}
fn main() uses io { print(name(1)) }
```

**Fix:** remove the arm, or move it above the arm that covers it.

```eider
fn name(n: i32) -> str {
    match n {
        0 => "zero"
        1 => "one"
        _ => "many"
    }
}
fn main() uses io { print(name(1)) }
```

```output
one
```

**Also E0102:** a `let ... else` whose pattern always matches, so that the `else` could never run. Remove the `else`.

## E0103

**An `if`, a `match` or a block is used in the middle of an expression.**

**Why:** their values are allowed only where they are easy to read: as a statement, as the last expression of a block or
function, as an argument of a call, and on the right side of `let`, `=` or `return`. An operand of `+`, for example, is
not one of these places.

```eider,compile_fail=E0103
fn sign(n: i32) -> i32 {
    return 10 * if n < 0 { -1 } else { 1 }
}
fn main() uses io { print(sign(-4)) }
```

**Fix:** bind the value to a name first.

```eider
fn sign(n: i32) -> i32 {
    let s = if n < 0 { -1 } else { 1 }
    return 10 * s
}
fn main() uses io { print(sign(-4)) }
```

```output
-10
```

## E0107

**Two things in the same place have the same name.** In the example, two enums of one file both have a variant `Red`.

**Why:** a use of the name could mean either. Variants are written without their enum's name, so they must be unique among
all enums, functions and constants of a file.

```eider,compile_fail=E0107
type Light = | Red | Green
type Signal = | Red | Stop
fn main() {}
```

**Fix:** rename one of them.

```eider
type Light = | Red | Green
type Signal = | Halt | Stop
fn main() uses io {
    let l = Red
    print(l)
}
```

```output
Red
```

**Also E0107:**

- two functions, types, constants or traits with one name in a file, or two fields of one record or variant;
- a method defined twice for a type (in its own impls, or in impls of one trait);
- a trait implemented twice for a type (`From`: once per source type);
- a constant of a type with the name of one of its variants, methods or other constants (or of a built-in one: `u32.MAX`);
- a loop label that an enclosing loop already uses;
- two `extern "c"` declarations of one C function.

## E0108

**A type contains itself,** directly or through other records, enums, tuples or arrays.

**Why:** a value of it would have to hold another value of it, and so on without end: it would have infinite size. A
`Box[T]`, a `List[T]` or a `Map[K, V]` stores its content elsewhere, so it can end the chain.

```eider,compile_fail=E0108
type Node = { value: i32, next: Option[Node] }
fn main() {}
```

**Fix:** put a `Box`, a `List` or a `Map` where the type refers to itself.

```eider
type Node = { value: i32, next: Option[Box[Node]] }
fn main() uses io {
    let n = Node(1, Some(Box.new(Node(2, None))))
    print(n.value)
}
```

```output
1
```

## E0110

**The name isn't known here:** no variable, constant or function in scope has it.

**Why:** most often it is a typing mistake, a variable declared in an inner block, or an import that is missing.

```eider,compile_fail=E0110
fn main() uses io {
    let count = 3
    print(cuont)
}
```

**Fix:** spell the name as declared, or declare it before the use.

```eider
fn main() uses io {
    let count = 3
    print(count)
}
```

```output
3
```

**Also E0110:**

- "`f` is a function; call it with `f(...)`": a function's name used as a value where no function type is expected. Call it,
  or annotate the variable: `let g: fn(i32) -> i32 = f`;
- "unknown constant `u32.max`": the type has constants, but none of this name (or it is declared further down in the
  file);
- `comptime` constants that need each other's values.

## E0111

**The type written here doesn't exist or isn't complete.** In the example, `List` lacks its element type.

**Why:** the compiler must know exactly what a value is: how large it is and what it can do.

```eider,compile_fail=E0111
fn total(xs: List) -> i32 {
    0
}
fn main() {}
```

**Fix:** give the type its arguments.

```eider
fn total(xs: List[i32]) -> i32 {
    let mut t = 0
    for x in xs { t += x }
    t
}
fn main() uses io {
    let mut xs: List[i32] = List.new()
    xs.push(1)
    xs.push(5)
    print(total(xs))
}
```

```output
6
```

**Also E0111:**

- an unknown type name, or a wrong number of type arguments;
- an associated type (`T.Item`) that the type doesn't have;
- an array of length 0, or a record with no fields;
- `()` where a value is needed: a parameter of type `()`, `List[()]`;
- a type alias that refers to itself or to an unknown type, and an `impl` that names an alias instead of the type;
- a `main` that isn't `fn main()`, `fn main() -> i32` or `fn main() -> Result[(), E]`
  ([Runtime behaviour](runtime.md#the-entry-point)).

## E0112

**You call a function that doesn't exist,** or the program has no `main`.

**Why:** there is nothing to run. Look for a typing mistake, a missing import, or a name that needs its module
(`strings.repeat`).

```eider,compile_fail=E0112
fn main() uses io {
    print(sqaure(3))
}
fn square(n: i32) -> i32 { n * n }
```

**Fix:** spell the name as it is declared.

```eider
fn main() uses io {
    print(square(3))
}
fn square(n: i32) -> i32 { n * n }
```

```output
9
```

**Also E0112:**

- a call of a variable that doesn't hold a function;
- "no `main` function", reported at line 1: a program starts at `main`. A library (`--lib`) and a test run
  (`eider test`) need none.

## E0113

**The value has no field of this name.**

**Why:** a record has only the fields its type declares.

```eider,compile_fail=E0113
type Point = { x: i32, y: i32 }
fn main() uses io {
    let p = Point(1, 2)
    print(p.z)
}
```

**Fix:** use a field that the type has.

```eider
type Point = { x: i32, y: i32 }
fn main() uses io {
    let p = Point(1, 2)
    print(p.y)
}
```

```output
2
```

**Also E0113:** a tuple element past the end (`t.3`), a field of a type that has none (an enum's payload is read with a
[pattern](patterns.md)), and an unknown field in a pattern.

## E0114

**The enum has no variant of this name.**

**Why:** an enum's values are only the variants its type declares.

```eider,compile_fail=E0114
type Color = | Red | Green
fn main() uses io {
    let c = Color.Blue
    print(c)
}
```

**Fix:** use a variant that the enum has.

```eider
type Color = | Red | Green
fn main() uses io {
    let c = Color.Green
    print(c)
}
```

```output
Green
```

**Also E0114:** a pattern that names a variant or record the matched type doesn't have.

## E0115

**The type has no method of this name.**

**Why:** a value has the methods built into its type, those of its `impl` blocks and those of its traits, and none of them
has this name. The [Types](types.md) page lists the built-in ones.

```eider,compile_fail=E0115
fn main() uses io {
    let name = String.from("eider")
    print(name.length())
}
```

**Fix:** use a method that the type has.

```eider
fn main() uses io {
    let name = String.from("eider")
    print(name.len())
}
```

```output
5
```

**Also E0115:**

- `T.f()` where `T` has no associated function `f`;
- an associated function called on a value (`x.default()`): write `Type.default()`;
- `.drop()`: it runs by itself when the value goes away.

A field that holds a function can be called like a method only when no method has its name.

## E0116

**You define a method that a built-in type already has:** `len` on `String`, `new` on `List`, `keys` on `Map`.

**Why:** the built-in method is always found first, so yours could never be called.

```eider,compile_fail=E0116
impl String {
    fn len(self) -> usize { 0 }
}
fn main() {}
```

**Fix:** give the method another name.

```eider
impl String {
    fn shout(self) -> String {
        let mut s = self.copy()
        s.push_str("!")
        s
    }
}
fn main() uses io { print(String.from("hi").shout()) }
```

```output
hi!
```

## E0117

**The alternatives of a pattern `p | q` don't bind the same names.**

**Why:** the arm's code runs whichever alternative matched, so every name it uses must have a value, of the same type, in
each of them.

```eider,compile_fail=E0117
type M = | A(x: i32) | B(y: i32)

fn f(m: M) -> i32 {
    match m {
        A(x) | B(y) => x
    }
}

fn main() {}
```

**Fix:** bind the same name in each alternative.

```eider
type M = | A(x: i32) | B(y: i32)

fn f(m: M) -> i32 {
    match m {
        A(v) | B(v) => v
    }
}

fn main() uses io { print(f(B(2))) }
```

```output
2
```

A binding in such a pattern can't be `mut`: it holds a copy of the part that matched.

## E0118

**A range pattern starts above its end,** so it matches no value.

**Why:** the arm could never run, which is surely not what you meant.

```eider,compile_fail=E0118
fn f(n: i32) -> i32 {
    match n {
        9..=0 => 1
        _ => 0
    }
}

fn main() {}
```

**Fix:** write the smaller bound first, `0..=9`.

```eider
fn f(n: i32) -> i32 {
    match n {
        0..=9 => 1
        _ => 0
    }
}

fn main() uses io { print(f(5)) }
```

```output
1
```

## E0119

**Two traits of the type both have the method you call,** and the type has none of its own.

**Why:** `value.name()` could mean either, and the compiler doesn't choose for you.

```eider,compile_fail=E0119
trait Greeter { fn hello(self) -> str }
trait Waver { fn hello(self) -> str }
type Cat = { n: i32 }
impl Greeter for Cat { fn hello(self) -> str { "g" } }
impl Waver for Cat { fn hello(self) -> str { "w" } }
fn main() uses io {
    let c = Cat(1)
    print(c.hello())
}
```

**Fix:** name the trait.

```eider
trait Greeter { fn hello(self) -> str }
trait Waver { fn hello(self) -> str }
type Cat = { n: i32 }
impl Greeter for Cat { fn hello(self) -> str { "g" } }
impl Waver for Cat { fn hello(self) -> str { "w" } }
fn main() uses io {
    let c = Cat(1)
    print(Greeter.hello(c))
    print(Waver.hello(c))
}
```

```output
g
w
```

An associated function (one without `self`) can't be called by its trait: rename one of them.

**Also E0119:** an associated type (`X.Item`) that two traits of `X` both define.

## E0120

**The `else` block of a `let ... else` reaches its end.**

**Why:** the block runs when the pattern does not match. If the program went on after it, the statements below would use
names that were never bound. So the block must end with `return`, `break`, `continue`, `panic` or a call that never
returns.

```eider,compile_fail=E0120
fn first_even(xs: List[i32]) -> Option[i32] {
    for x in xs {
        if x % 2 == 0 { return Some(x) }
    }
    None
}

fn main() uses io {
    let xs: List[i32] = List.new()
    let Some(n) = first_even(xs) else { print("none") }
    print(n)
}
```

**Fix:** leave the scope.

```eider
fn first_even(xs: List[i32]) -> Option[i32] {
    for x in xs {
        if x % 2 == 0 { return Some(x) }
    }
    None
}

fn main() uses io {
    let xs: List[i32] = List.new()
    let Some(n) = first_even(xs) else {
        print("none")
        return
    }
    print(n)
}
```

```output
none
```

## E0121

**A named argument (`retries = 5`) can't be matched to a parameter.** In the example, the names are not in the order of the
parameters.

**Why:** named arguments follow the order of the declaration, so that a call reads like the function and its arguments are
evaluated in the order you see.

```eider,compile_fail=E0121
fn connect(host: str, port: i64 = 80, retries: i32 = 3) -> i64 { port + retries as i64 }

fn main() uses io {
    print(connect("a", retries = 5, port = 1))
}
```

**Fix:** name the arguments in the order of the parameters.

```eider
fn connect(host: str, port: i64 = 80, retries: i32 = 3) -> i64 { port + retries as i64 }

fn main() uses io {
    print(connect("a", port = 1, retries = 5))
}
```

```output
6
```

**Also E0121:** the function has no parameter of that name; the parameter is already given, by position or by name; a
positional argument follows a named one; or the call is not of a function or method declared with `fn` (a
built-in, a function value). A record or enum variant that is built by field name follows the same rules, with its fields as the parameters. See [Default and named arguments](items.md#default-and-named-arguments).

## E0122

**This parameter can't have this default.** In the example, the default is a call.

**Why:** a default is filled in at each call, so it must be a constant: a literal, a negative number or the name of a
`const`.

```eider,compile_fail=E0122
fn one() -> i64 { 1 }

fn add(a: i64, b: i64 = one()) -> i64 { a + b }

fn main() uses io {
    print(add(1))
}
```

**Fix:** use a constant.

```eider
const ONE: i64 = 1

fn add(a: i64, b: i64 = ONE) -> i64 { a + b }

fn main() uses io {
    print(add(1))
}
```

```output
2
```

**Also E0122:** a default on a method of a trait or of an impl of one, on an `extern` or `export` function, on an `inout`
parameter, or on a parameter whose type mentions a type parameter or `Self`.

## E0123

**A generic type or function needs ever larger versions of itself.**

**Why:** the compiler makes one version for each set of type arguments. `P[i32]` that needs `P[List[i32]]`, which needs
`P[List[List[i32]]]`, never ends. Recursion with the same type arguments is fine.

```eider,compile_fail=E0123
type Nest[T] = { value: T, next: Option[Box[Nest[List[T]]]] }
fn main() uses io {
    let n = Nest(1, None)
    print(n.value)
}
```

**Fix:** recurse with the type arguments the type was given; keep what grows in a value.

```eider
type Nest[T] = { value: List[T], next: Option[Box[Nest[T]]] }
fn main() uses io {
    let n = Nest(List[1], None)
    print(n.value.len())
}
```

```output
1
```

The compiler reports this when 64 versions with ever larger arguments are nested in each other, or when the arguments
become enormous.

## E0124

**A line starts with `||` or `-`, and its value goes nowhere.** You probably meant to continue the line above.

**Why:** `|| b` on a line of its own is a closure without parameters that is never called, and `- b` is a negation. The
line would do nothing.

```eider,compile_fail=E0124
fn either(a: bool, b: bool) -> bool {
    let x = a
        || b
    x
}
fn main() uses io { print("{either(false, true)}") }
```

```eider,compile_fail=E0124
fn less(a: i32, b: i32) -> i32 {
    let x = a
        - b
    x
}
fn main() uses io { print("{less(3, 1)}") }
```

**Fix:** put `||` or `-` at the end of the line above. For a closure that is meant, bind it with `let`, pass
it or return it.

```eider
fn either(a: bool, b: bool) -> bool {
    let x = a ||
        b
    x
}
fn main() uses io { print("{either(false, true)}") }
```

```output
true
```

It is reported wherever the value goes nowhere: a statement, and the last line of a loop body, of a function without a
result, or of a block, branch or arm whose own value is dropped.

## E0201

**The function calls something that needs a capability it doesn't declare.** `print` needs `io`, `spawn` needs `threads`,
a C function needs `ffi`.

**Why:** a function's `uses` tells its callers everything it can do to the outside world. If one function could leave
something out, the signature could not be trusted. The [capabilities guide](../guide/capabilities.md) shows how this
helps.

```eider,compile_fail=E0201
fn log(n: i32) uses io { print(n) }
fn work() {
    log(1)
}
fn main() { work() }
```

**Fix:** declare the capability on every function on the path (the compiler fixes one at a
time).

```eider
fn log(n: i32) uses io { print(n) }
fn work() uses io {
    log(1)
}
fn main() uses io { work() }
```

```output
1
```

The compiler's fix adds the capability to the function that makes the call. The error then moves to that function's
callers, until `main` declares it.

**Also E0201:**

- calling a function value whose type lists a capability (`f: fn() uses io`), or passing such a value for a plain fn
  parameter, which calls it unchecked;
- calling a function with a capability parameter (`uses E`): it needs what `E` stands for at that call;
- a `comptime` initializer that needs any capability: none is available while compiling.

Across a package boundary, `ffi` is the exception: it is granted to the package instead
([Capabilities](capabilities.md#ffi-stays-inside-its-package)).

## E0203

**A name after `uses` is not a capability.**

**Why:** the capabilities are a fixed list: `io`, `clock`, `fs`, `net`, `threads`, `ffi`, `sysadmin`, `python`, `js`, `wasm`
([what each covers](capabilities.md#the-capabilities)). The name of a type parameter with a trait bound is allowed too,
for what its implementation needs.

```eider,compile_fail=E0203
fn main() uses console {}
```

**Fix:** use one of the known names.

```eider
fn main() uses io { print("hello") }
```

```output
hello
```

## E0204

**A package uses a capability that you haven't granted it.** The message names the package, the capability and the first
place that uses it:

```text
error[E0204]: package `fsdep` uses capability `fs` in `here` (fsdep.ei:5) but is only granted []
  --> grantee.ei:2:1
  |
2 | import fsdep
  | ^
  help: to allow it, run `eider grant fsdep fs` in <dir>/grantee (it adds "fs" to `uses` in [deps.fsdep] of its eider.toml)
```

**Why:** a library runs with all the rights of your program. If one that parses text starts to read files, you should
know before it runs.

**Fix:** decide whether the package should have it. If yes, grant it with `eider grant fsdep fs`, or grant everything it
uses with `eider fetch --grant fsdep`. That changes your `eider.toml`:

```toml
[deps.fsdep]
path = "../fsdep"
uses = ["fs"]
```

If not, use another package, or an earlier version of this one.

What counts as a use: a `uses` clause anywhere in the modules your program loads from the package, and `ffi` when it has
`extern` functions, an `unsafe fn` or an `unsafe` block. The error is at the import, once for each package and capability.
Your program's own package, `core` and `std` need no grant. See [Grants to packages](capabilities.md#grants-to-packages).

## E0301

**A call changes a variable through `inout` and uses the same variable in another argument.**

**Why:** while the function runs, one parameter would change under the other. So a place passed `inout` can't be used
again in the same call, neither `inout` nor as an ordinary argument or receiver.

```eider,compile_fail=E0301
fn add_to(inout total: List[i32], more: List[i32]) { total.push(more.len() as i32) }
fn main() uses io {
    let mut t: List[i32] = List.new()
    add_to(inout t, t)
    print(t.len())
}
```

**Fix:** copy the value first.

```eider
fn add_to(inout total: List[i32], more: List[i32]) { total.push(more.len() as i32) }
fn main() uses io {
    let mut t: List[i32] = List.new()
    let n = t.copy()
    add_to(inout t, n)
    print(t.len())
}
```

```output
1
```

What is allowed: two different fields of one record are separate places, and a number, `bool`, `str` or enum without
payloads is copied before the call starts.


```eider
type D = { n: i32, log: List[String] }
type S = { d: D, pending: List[String], k: i32 }

fn feed(inout d: D, inout buf: List[String]) {
    d.n += 1
    buf.push(String.from("fed"))
}
fn grow(inout s: S, by: i32) { s.k += by }

fn main() uses io {
    let mut s = S(D(0, List.new()), List.new(), 2)
    feed(inout s.d, inout s.pending)
    grow(inout s, s.k)
    print(s.pending.len())
    print(s.k)
}
```

```output
1
4
```

What conflicts:

- overlapping places: `s` and `s.d`, or `s.d` and `s.d.tags`;
- two elements of one List (`xs[0]`, `xs[1]`), because the compiler doesn't compare indices;
- a name that refers to a part of the variable (`let o = xs[0]`): it counts as the whole variable. The compiler offers a
  `.copy()` where the name is bound.

The full rule: [Exclusivity](memory.md#exclusivity).

## E0302

**`inout` is written in a type:** a field, a result, a type argument.

**Why:** `inout` is a way to pass an argument, not a kind of value. A value that held a reference could outlive what it
refers to.

```eider,compile_fail=E0302
type Cache = { items: inout List[i32] }
fn main() {}
```

**Fix:** store the value itself.

```eider
type Cache = { items: List[i32] }
fn main() uses io {
    let mut c = Cache(List.new())
    c.items.push(7)
    print(c.items.len())
}
```

```output
1
```

To share something that several holders change, use a [`Ref[T]`](memory.md#reft), or a
[`Mutex[T]`](concurrency.md#mutext) between threads. To point at an element of a List, store its index.

## E0303

**You change something that can't be changed:** a `let` variable, a parameter, a constant.

**Why:** a name without `mut` promises that its value stays as it is.

```eider,compile_fail=E0303
fn main() uses io {
    let xs: List[i32] = List.new()
    xs.push(1)
    print(xs.len())
}
```

**Fix:** declare the variable `let mut`. The compiler offers this fix.

```eider
fn main() uses io {
    let mut xs: List[i32] = List.new()
    xs.push(1)
    print(xs.len())
}
```

```output
1
```

A parameter can't be made `let mut`: declare it `inout` when the caller should see the change, or work on a copy
(`let mut mine = xs.copy()`).

**Also E0303:**

- calling a method that changes its value (`push`, `insert`, `clear`, ...) on something read-only, or passing it `inout`;
- `take` or `replace` on a value that isn't stored anywhere: they need a place to move the value out of;
- assigning to a variable that a closure captured. The closure has a copy, so give it an `inout` parameter or capture a
  [`Ref[T]`](memory.md#reft).

## E0304

**`inout` is missing before an argument, or is there when it shouldn't be.**

**Why:** `inout` at the call shows the reader that this call may change the variable.

```eider,compile_fail=E0304
fn bump(inout n: i32) { n += 1 }
fn main() uses io {
    let mut n = 1
    bump(n)
    print(n)
}
```

**Fix:** write `inout` where the parameter has it. The compiler offers this fix.

```eider
fn bump(inout n: i32) { n += 1 }
fn main() uses io {
    let mut n = 1
    bump(inout n)
    print(n)
}
```

```output
2
```

**Also E0304:** a closure whose parameters don't say `inout` where the expected function type does (`|inout x|`), or the
reverse. (A named function that doesn't match the expected function type is E0401.)

## E0305

**The same block already has a variable of this name.**

**Why:** the first one could no longer be reached, which usually means that you wanted to assign to it. An inner block may
reuse a name of an outer one.

```eider,compile_fail=E0305
fn main() uses io {
    let n = 1
    let n = 2
    print(n)
}
```

**Fix:** assign to it (declared `let mut`), or pick another name.

```eider
fn main() uses io {
    let mut n = 1
    n = 2
    print(n)
}
```

```output
2
```

## E0306

**`break` or `continue` has no loop to act on.** In the example, no loop is labeled `rows`.

**Why:** they leave or continue a loop around them in the same function.

```eider,compile_fail=E0306
fn main() uses io {
    for i in 0..3 {
        for j in 0..3 {
            if j == 1 { continue rows }
            print(i * 10 + j)
        }
    }
}
```

**Fix:** label the loop.

```eider
fn main() uses io {
    rows: for i in 0..2 {
        for j in 0..3 {
            if j == 1 { continue rows }
            print(i * 10 + j)
        }
    }
}
```

```output
0
10
```

**Also E0306:** `break` or `continue` outside any loop. The body of a closure is a function of its own, so it can't leave a
loop around the closure.

## E0307

**`let mut x = p` makes `x` another name for `p`, and `p` can't be changed.**

**Why:** a `let mut` of something stored is not a copy: writes through `x` change `p`. A parameter or a `let` variable is
read-only, and a second name can't change that.

```eider,compile_fail=E0307
type P = { x: i32 }
fn bumped(p: P) -> i32 {
    let mut q = p
    q.x += 1
    q.x
}
fn main() uses io { print(bumped(P(1))) }
```

**Fix:** take a copy. The compiler offers this fix.

```eider
type P = { x: i32 }
fn bumped(p: P) -> i32 {
    let mut q = p.copy()
    q.x += 1
    q.x
}
fn main() uses io { print(bumped(P(1))) }
```

```output
2
```

The fix makes an independent value: later writes change only the copy. A number, `bool`, `str` or enum without payloads
is always copied, so `let mut left = c.bits` is fine.

**Also E0307:** a `mut x` binding in a pattern over something read-only. See [Memory
model](memory.md#let-mut-mutable-aliases-and-mutable-locals).

## E0308

**You change something while a name still refers to it, and use that name afterwards.** In the example, `first` names an
element of `names`, `push` may move the elements, and then `first` is printed.

**Why:** `let first = names[0]` is not a copy. After the write, `first` would show a different value, or memory that has been
freed.

```eider,compile_fail=E0308
fn main() uses io {
    let mut names: List[String] = List.new()
    names.push(String.from("a"))
    let first = names[0]
    names.push(String.from("b"))
    print(first)
}
```

**Fix:** take a copy, so that the name owns its value.

```eider
fn main() uses io {
    let mut names: List[String] = List.new()
    names.push(String.from("a"))
    let first = names[0].copy()
    names.push(String.from("b"))
    print(first)
}
```

```output
a
```

You can also use the reference before the write instead of copying.

What counts as a write: an assignment to the place, to a part of it or to what it is part of; `push`, `pop`, `clear`,
`insert`, `remove`, `push_str`, `append` and `push_byte`; `take` and `replace`; and passing the place `inout` (also as
`inout self`). All indices count as the same, so a write to `orders[1]` conflicts with a reference to `orders[0]`. A number,
`bool`, `str` or enum without payloads is copied by `let`, so it never conflicts.

The message says `refers into it` when the write would free or move the memory, and `refers to` when it would change the
value. The compiler offers `.copy()` as a fix, except in a generic body and for a type without `Copy`. The full rule:
[the protection rule](memory.md#the-protection-rule).

## E0309

**The code of a `defer` or `errdefer` tries to leave:** with `return`, `?`, or a `break` or `continue` of a loop outside it.

**Why:** deferred code runs while the block is already being left, so it can't leave again. A loop inside the deferred code
may use `break` and `continue`.

```eider,compile_fail=E0309
fn first(xs: List[i32]) -> i32 {
    defer { return 0 }
    xs[0]
}

fn main() {}
```

**Fix:** decide before the `defer`, and leave from the function's own code.

```eider
fn first(xs: List[i32]) -> i32 {
    if xs.len() == 0 { return 0 }
    xs[0]
}

fn main() uses io {
    print(first(List.new()))
}
```

```output
0
```

See [Statements](statements.md#defer-and-errdefer).

## E0310

**`errdefer` is used in a function that returns neither a `Result` nor an `Option`.**

**Why:** an `errdefer` runs only when its function fails, with an `Err` or a `None`. This function never does, so the code
would never run.

```eider,compile_fail=E0310
fn work() uses io {
    errdefer print("undo")
    print("work")
}

fn main() uses io { work() }
```

**Fix:** use `defer`, which runs on every way out. The compiler offers this fix.

```eider
fn work() uses io {
    defer print("undo")
    print("work")
}

fn main() uses io { work() }
```

```output
work
undo
```

## E0401

**A value has a different type than its place needs.** This is the general type error; the message says which type was
expected and which was found.

**Why:** Eider converts nothing by itself, because a silent conversion can lose data. In the example, `w * h` mixes a
`u32` and a `u64`.

```eider,compile_fail=E0401
fn area(w: u32, h: u64) -> u64 {
    w * h
}
fn main() uses io { print(area(2, 3)) }
```

**Fix:** convert explicitly.

```eider
fn area(w: u32, h: u64) -> u64 {
    (w as u64) * h
}
fn main() uses io { print(area(2, 3)) }
```

```output
6
```

Common cases:

| You have | You need | Write |
|---|---|---|
| a number of another type | | `x as i64` |
| `"text"` | a `String` | `String.from("text")` |
| `"text"` | bytes | `"text".bytes()` |
| a value | an `Option` or `Result` | `Some(x)`, `Ok(x)` |
| an `Option` or `Result` | the value in it | `match`, `?` or `unwrap_or` |
| two texts to join with `+` | | `"{a}{b}"`, or `append` |
| an `i32` index | a `usize` | `i as usize` |

**Also E0401:**

- a function whose body can end without a value of its result type, `return` without a value, or with one in a function
  that returns `()`;
- branches of an `if` or `match` with different types;
- binding a `()` value, or a pattern of the wrong shape for the value;
- an operation the type doesn't have: `==` without `Eq`, `<` without `Ord`, printing without `Show`, a `for` over
  something that isn't a sequence, indexing something that isn't an array or List, negating an unsigned number;
- `[x; n]` of a type that owns memory (a `String`, a `List`);
- an argument that doesn't match a generic parameter's type;
- `?` with an error type that has no conversion: write an [`impl From`](traits.md#from-and);
- a closure whose body has the wrong type, and a function value that needs a capability the expected type doesn't list
  (`expected fn() uses fs, found fn() uses io`): add it to the type's `uses`.

## E0402

**`null` doesn't exist in Eider.**

**Why:** a missing value that looks like an ordinary one is easy to forget. `Option[T]` says in the type that a value may be
missing, and the compiler makes you handle it.

```eider,compile_fail=E0402
fn find(n: i32) -> i32 {
    if n > 0 { return n }
    null
}
fn main() {}
```

**Fix:** return an `Option`.

```eider
fn find(n: i32) -> Option[i32] {
    if n > 0 { return Some(n) }
    None
}
fn main() uses io { print(find(-1).is_none()) }
```

```output
true
```

The [errors guide](../guide/errors.md) shows how to work with `Option`.

## E0405

**The call has too many or too few arguments.**

**Why:** each parameter needs exactly one value, unless it has a default.

```eider,compile_fail=E0405
fn add(a: i32, b: i32) -> i32 { a + b }
fn main() uses io {
    print(add(1, 2, 3))
}
```

**Fix:** pass one argument per parameter.

```eider
fn add(a: i32, b: i32) -> i32 { a + b }
fn main() uses io {
    print(add(add(1, 2), 3))
}
```

```output
6
```

**Also E0405:** a record or variant built with the wrong number of values; a parameter without a default that a call with
named arguments leaves out ("`f` is missing the argument for `b`"); a closure with a different number of parameters than
expected; more type arguments than the function has.

## E0406

**`?` is used where it can't return the error.** In the example, `main` returns nothing.

**Why:** `x?` leaves the function with the `Err` or `None` it finds, so the function must return the same kind: a `Result` for
a `Result`, an `Option` for an `Option`.

```eider,compile_fail=E0406
fn half(n: u32) -> Result[u32, str] {
    if n % 2 == 1 { return Err("odd") }
    Ok(n / 2)
}
fn main() uses io {
    let h = half(4)?
    print(h)
}
```

**Fix:** handle the error with `match`, or return a `Result` from the function (`main` may return
`Result[(), E]`).

```eider
fn half(n: u32) -> Result[u32, str] {
    if n % 2 == 1 { return Err("odd") }
    Ok(n / 2)
}
fn main() -> Result[(), str] uses io {
    let h = half(4)?
    print(h)
    Ok(())
}
```

```output
2
```

To use `?` on an `Option` in a function that returns a `Result`, turn it into one first: `x.ok_or("missing")?`.

**Also E0406:** `?` on a value that is neither a `Result` nor an `Option`.

## E0409

**The compiler can't tell which type you mean.** An empty `List.new()` doesn't say what it will hold.

**Why:** every value has one type, known when the program is compiled, and nothing near this expression decides it.

```eider,compile_fail=E0409
fn main() uses io {
    let xs = List.new()
    print(xs.len())
}
```

**Fix:** annotate the binding.

```eider
fn main() uses io {
    let xs: List[i32] = List.new()
    print(xs.len())
}
```

```output
0
```

**Also E0409:** `None`, `Map.new()`, `Chan.new()` and `T.default()` without a type; a closure whose parameter or result type
nothing determines (write `|x: i32| -> i32 { ... }`); a type parameter that no argument fixes (write `make[i32]()`); a
generic function used as a value; the target of a `From` conversion.

## E0410

**The pattern has more or fewer parts than the value.** `Rect` has two fields, and the pattern names one.

**Why:** parts are matched by position, so a missing one would leave it unclear which is meant.

```eider,compile_fail=E0410
type Shape = | Rect(w: u32, h: u32) | Empty
fn width(s: Shape) -> u32 {
    match s {
        Rect(w) => w
        Empty => 0
    }
}
fn main() {}
```

**Fix:** one sub-pattern per field (`_` for the ones not needed).

```eider
type Shape = | Rect(w: u32, h: u32) | Empty
fn width(s: Shape) -> u32 {
    match s {
        Rect(w, _) => w
        Empty => 0
    }
}
fn main() uses io { print(width(Rect(3, 4))) }
```

```output
3
```

To name only some fields, use a field pattern: `Rect { w, .. }`.

**Also E0410:** a variant with a payload written without its parentheses, and a tuple pattern of the wrong length.

## E0411

**A `Ref` would reach another thread.**

**Why:** a `Ref[T]` has no lock. Two threads that use it at once could damage the value.

```eider,compile_fail=E0411
fn main() {
    let counts = Ref.new(0)
    let m = Mutex.new(counts)
}
```

**Fix:** state that threads share goes in a `Mutex` holding the value itself.

```eider
fn main() uses io {
    let m = Mutex.new(0)
    m.update(|n| n + 1)
    print(m.get())
}
```

```output
1
```

This is reported for a `Task[T]`, `Mutex[T]` or `Chan[T]` whose `T` holds a `Ref` anywhere in it, for `Mutex.new` of such a
value, and for a closure written at `spawn(...)` that captures or returns one. A closure that is stored first and spawned
later is caught when the program runs: it traps. See [Concurrency](concurrency.md#sendability).

## E0412

**The format after `:` in a `{...}` doesn't work for this type of value.**

**Why:** hexadecimal, a sign or zero padding mean something for a number, not for a text.

```eider,compile_fail=E0412
fn main() uses io {
    let name = "Ada"
    print("{name:x}")
}
```

**Fix:** format integers with those, and pad anything with a width.

```eider
fn main() uses io {
    let name = "Ada"
    print("[{name:>5}] [{255:#x}]")
}
```

```output
[  Ada] [0xff]
```

| Format | Works for |
|---|---|
| a width, a fill, an alignment | any type |
| `+` and `0` | integers and floats |
| `#`, `x`, `X`, `b`, `o` | integers |
| a precision (`.2`) | floats |

The compiler's fix deletes the format. See [Interpolation](lexical.md#interpolation).

## E0501

**A number in the program doesn't fit its type.** A `u8` holds 0 to 255.

**Why:** the value would have to be cut off. At run time that is a trap; for a constant the compiler can tell you now.

```eider,compile_fail=E0501
fn main() uses io {
    let level: u8 = 300
    print(level)
}
```

**Fix:** use a type that holds the value.

```eider
fn main() uses io {
    let level: u32 = 300
    print(level)
}
```

```output
300
```

**Also E0501:** a constant expression that overflows (`200 + 100` as a `u8`), a float literal too large for its type
(`let x: f32 = 1e39`), a literal in a pattern that doesn't fit the matched type, and a constant outside a
[range type](types.md#range-types) (`let p: Port = 0` with `range 1..=65535`).

If you want the number to wrap around, use `+%`, `-%` or `*%`.

## E0502

**You divide by a constant zero.**

**Why:** the result doesn't exist, and the program would always trap here.

```eider,compile_fail=E0502
fn per_item(total: i32) -> i32 {
    total / 0
}
fn main() {}
```

**Fix:** divide by the intended value, or check a variable divisor before dividing.

```eider
fn per_item(total: i32, n: i32) -> i32 {
    if n == 0 { return 0 }
    total / n
}
fn main() uses io { print(per_item(10, 0)) }
```

```output
0
```

`x % 0` is E0502 too. `x /= 0` is not detected while compiling; it traps when it runs.

## E0503

**A constant index is past the end of an array.** Indices start at 0, so the last one of `[1, 2, 3]` is 2.

**Why:** an array's length is part of its type, so the compiler knows that this always fails.

```eider,compile_fail=E0503
fn main() uses io {
    let a = [1, 2, 3]
    print(a[3])
}
```

**Fix:** use an index below the length.

```eider
fn main() uses io {
    let a = [1, 2, 3]
    print(a[2])
}
```

```output
3
```

Lists, and indices that are variables, are checked when the program runs.

## E0504

**The value of this `const` isn't a plain constant.** In the example, it calls a function.

**Why:** a plain `const` is a literal, or an integer or `bool` expression over other constants. It takes no work and no memory
at run time.

```eider,compile_fail=E0504
fn base() -> i32 { 40 }
const ANSWER: i32 = base() + 2
fn main() uses io { print(ANSWER) }
```

**Fix:** compute it with `comptime`.

```eider
fn base() -> i32 { 40 }
const ANSWER: i32 = comptime base() + 2
fn main() uses io { print(ANSWER) }
```

```output
42
```

[`comptime`](comptime.md) runs the code while the program is compiled. It can also make whole tables, records and Lists. You
can also build the value in a function.

**Also E0504:** a plain `const` of a type that owns memory (`String`, `List`, ...), and arithmetic on floats: a float constant
is a literal, possibly negated.

## E0505

**A value is shifted by a negative number of bits, or by as many bits as it has or more.** A `u32` can be shifted by 0 to
31.

**Why:** machines disagree about the result, so there is no right answer.

```eider,compile_fail=E0505
fn high_bit(x: u32) -> u32 {
    x >> 32
}
fn main() {}
```

**Fix:** shift by less than the width of the type.

```eider
fn high_bit(x: u32) -> u32 {
    x >> 31
}
fn main() uses io { print(high_bit(4294967295)) }
```

```output
1
```

This holds for `<<`, `>>`, `<<=` and `>>=`. A count that is a variable is checked when the program runs, and traps.

## E0506

**`push_byte` is given a constant that isn't ASCII** (1 to 127).

**Why:** a `String` is always valid UTF-8 text. A character such as `é` takes several bytes there, so one of them alone would
make the text invalid.

```eider,compile_fail=E0506
fn main() uses io {
    let mut s = String.from("caf")
    s.push_byte(233)
    print(s)
}
```

**Fix:** append the character as text.

```eider
fn main() uses io {
    let mut s = String.from("caf")
    s.push_str("\u{e9}")
    print(s)
}
```

```output
café
```

For bytes that you read from somewhere, collect them in a `List[u8]` and convert them with `String.from_bytes`.

## E0601

**The type doesn't have the trait that this use needs.** The message names the trait, what asks for it, and the part of the
type that lacks it.

**Why:** `total` calls `area()` on its argument, and an `i32` has no `area()`.

```eider,compile_fail=E0601
trait Area { fn area(self) -> u32 }
type Sq = { s: u32 }
impl Area for Sq { fn area(self) -> u32 { self.s * self.s } }
fn total[T: Area](a: T) -> u32 { a.area() }
fn main() uses io {
    print(total(5))
}
```

**Fix:** pass a type that implements the trait, or implement it for the type (in its own
package).

```eider
trait Area { fn area(self) -> u32 }
type Sq = { s: u32 }
impl Area for Sq { fn area(self) -> u32 { self.s * self.s } }
fn total[T: Area](a: T) -> u32 { a.area() }
fn main() uses io {
    print(total(Sq(5)))
}
```

```output
25
```

**Also E0601:**

- `.copy()` on a type that can't be copied: anything that holds a `Task` or a `Chan`;
- `T.default()` or `take()` on a type without a default: most enums, a record with its own `Drop`;
- your own `Ord` or `Hash` on a type that has no `Eq`;
- `.context(...)` of `std/error` on an error type that isn't an `error.Error`;
- a value used as a `dyn Trait` whose type doesn't implement the trait.

## E0602

**The `impl` isn't what the trait asks for.** In the example, `area` returns a `u64` and the trait says `u32`.

**Why:** code that uses the trait relies on its exact methods and types.

```eider,compile_fail=E0602
trait Area { fn area(self) -> u32 }
type Sq = { s: u32 }
impl Area for Sq {
    fn area(self) -> u64 { 0 }
}
fn main() {}
```

**Fix:** use the trait's signature.

```eider
trait Area { fn area(self) -> u32 }
type Sq = { s: u32 }
impl Area for Sq {
    fn area(self) -> u32 { self.s * self.s }
}
fn main() uses io { print(Sq(3).area()) }
```

```output
9
```

**Also E0602:**

- a method the trait requires is missing, or the impl has one the trait doesn't know (put that in the type's own `impl`);
- an associated type that is missing, that the trait doesn't declare, or that stands in an impl without a trait;
- an `Iter` whose `next` doesn't return an `Option`;
- a `From` whose function isn't `fn from(value: Source) -> Target`, or that declares capabilities.

## E0603

**No trait has this name.**

**Why:** look for a typing mistake, or a trait of another module that needs its name in front (`T: geo.Area`).

```eider,compile_fail=E0603
fn twice[T: Printable](x: T) -> T { x }
fn main() {}
```

**Fix:** name an existing trait (here the built-in `Show`), or declare it.

```eider
fn show_twice[T: Show](x: T) uses io {
    print(x)
    print(x)
}
fn main() uses io { show_twice(7) }
```

```output
7
7
```

**Also E0603:** type arguments on a trait that takes none (`impl Shape[i32] for X`), and `impl From for X` without the source
type: write `impl From[Source] for X`.

## E0604

**You implement a built-in trait for a type that isn't yours.** The built-in traits are `Copy`, `Eq`, `Ord`, `Hash`, `Show`,
`Iter`, `Drop`, `Default` and `From`.

**Why:** only the package that defines a type decides how it prints, compares or copies. Otherwise the same value could
behave differently depending on which modules are imported.

```eider,compile_fail=E0604
impl Show for i32 {
    fn show(self, inout out: String) { out.push_str("an int") }
}
fn main() {}
```

**Fix:** wrap the type in a record of your own.

```eider
type Count = { n: i32 }
impl Show for Count {
    fn show(self, inout out: String) {
        out.push_str("count ")
        out.append(self.n.to_string())
    }
}
fn main() uses io { print(Count(3)) }
```

```output
count 3
```

Built-in types (integers, `String`, `List`, `Option`, `Result`, ...), types of other packages and bare type parameters
(`impl[T] Eq for T`) are refused. Files in no package count as one package, the program's own. A trait of your own has no
such limit: `impl MyTrait for i32` is fine.

## E0605

**Generic code uses something that not every type has.** `a == b` needs a type that can be compared.

**Why:** a generic function must work for every type its signature allows. A bound such as `T: Eq` narrows that down, and
tells callers what is needed.

```eider,compile_fail=E0605
fn same[T](a: T, b: T) -> bool { a == b }
fn main() uses io { print(same(1, 2)) }
```

**Fix:** the compiler suggests it.

```eider
fn same[T: Eq](a: T, b: T) -> bool { a == b }
fn main() uses io { print(same(1, 2)) }
```

```output
false
```

What needs which bound:

| Use | Bound |
|---|---|
| `==`, `contains` on a `List[T]` | `T: Eq` |
| `<`, `compare` | `T: Ord` |
| `print` | `T: Show` |
| `.copy()` | `T: Copy` |
| `for` over it | `T: Iter` |
| `T.default()`, `take()` | `T: Default` |
| a `Map[K, V]`, also in a signature | `K: Hash + Eq` |
| an associated type `T.Item` | a trait that declares `Item` |

These errors are found after every other check, so they come last.

## E0606

**This type can't have a `Drop`, or `drop` declares a capability.**

**Why:** `Drop` is for records, which own a resource and release it. It applies to every version of a generic record
(`impl[T] Drop for R[T]`, without bounds). `drop` runs wherever the last holder of a value goes, so no caller could be
asked for a capability.

```eider,compile_fail=E0606
type Handle = | Open(fd: i32) | Closed
impl Drop for Handle {
    fn drop(inout self) {}
}
fn main() {}
```

**Fix:** put the resource in a record.

```eider
type Handle = { fd: i32 }
impl Drop for Handle {
    fn drop(inout self) { self.fd = -1 }
}
fn main() uses io {
    let h = Handle(3)
    print(h.fd)
}
```

```output
3
```

The one capability `drop` may declare is `ffi`, to [release a C resource](unsafe-contract.md#owning-a-c-resource). To log
or save something when a value goes, do it in an ordinary function, or with
[`defer`](statements.md#defer-and-errdefer).

## E0607

**This trait can't be used as `dyn Trait`.** The message names the method and what is wrong with it.

**Why:** through a `dyn` value the compiler doesn't know the actual type, so it must be able to call every method without
knowing it.

```eider,compile_fail=E0607
trait Pick {
    fn pick[T](self, a: T, b: T) -> T
}

fn first(p: dyn Pick) {}

fn main() {}
```

**Fix:** take the generic part out of the trait (a method without type parameters, or a generic
function that takes the trait as a bound).

```eider
trait Pick {
    fn pick(self, first: bool) -> i32
}

type Two = { a: i32, b: i32 }

impl Pick for Two {
    fn pick(self, first: bool) -> i32 { if first { self.a } else { self.b } }
}

fn first_of(p: dyn Pick) -> i32 { p.pick(true) }

fn main() uses io {
    print(first_of(Two(1, 2)))
}
```

```output
1
```

The full rule: every method takes `self` or `inout self`, has no type parameters and mentions `Self` only as its receiver; no
method has another `inout` parameter; the trait has no associated types. The built-in traits (`Show`, `Eq`, `Drop`, ...)
are never `dyn`. See [`dyn Trait`](traits.md#dyn-trait).

## E0608

**A value becomes a `dyn Trait`, and one of its methods needs a capability that the trait doesn't declare.**

**Why:** a call through `dyn Run` sees only the trait. If the trait says nothing about `io`, the caller would print without
knowing it.

```eider,compile_fail=E0608
trait Run {
    fn go(self)
}

type Hello = { n: i32 }

impl Run for Hello {
    fn go(self) uses io { print(self.n) }
}

fn main() uses io {
    let r: dyn Run = Hello(1)
    r.go()
}
```

**Fix:** declare the capability in the trait, so every call through `dyn Run` needs it.

```eider
trait Run {
    fn go(self) uses io
}

type Hello = { n: i32 }

impl Run for Hello {
    fn go(self) uses io { print(self.n) }
}

fn main() uses io {
    let r: dyn Run = Hello(1)
    r.go()
}
```

```output
1
```

Called on the concrete type, a method may declare more than its trait does.

## E0701

**This type can't be the key of a Map.** The message names the part that is the problem.

**Why:** a Map finds its keys by hash and equality, so a key needs `Hash` and `Eq`. Maps, floats, functions, thread
handles and `Ref`s don't have both, and neither does anything that holds one.

```eider,compile_fail=E0701
fn main() {
    let m: Map[Map[i32, i32], i32] = Map.new()
}
```

**Fix:** key by a type that hashes (integers, `bool`, `str`, `String`, and records, enums,
tuples and Lists of them).

```eider
fn main() uses io {
    let mut m: Map[(i32, i32), str] = Map.new()
    m.insert((1, 2), "a")
    print(m.len())
}
```

```output
1
```

For a float, use `x.to_bits()` as the key.

**Also E0701:** a key type with its own `Eq` but without its own `Hash`. Equal keys must have equal hashes, so write both
([Hash and Map keys](traits.md#hash-and-map-keys)).

## E0801

**You use something that another file, package or type keeps to itself.**

**Why:** it is marked `private` or `internal`, so that its author can change it without breaking your code, or because a rule of
the type depends on it.

```eider,compile_fail=E0801
import std.strings
fn main() uses io {
    print(strings.empty())
}
```

**Fix:** use the public functions of the module or the type. In your own code, remove the word, or write `internal` to share it
within the package.

```eider
fn main() uses io {
    print(String.from("").len())
}
```

```output
0
```

**Also E0801:** making a record with `Name(...)`, or naming a field in a pattern, when a field is private: call a function of the
type. And a private type in a public function, field or alias that another module uses: make the type public too. See [Visibility](modules.md#visibility).

## E0802

**You call a C function, or an `unsafe fn`, outside `unsafe`.**

**Why:** the compiler can't check what C code does with memory. `unsafe` marks the places where you have checked it
yourself; [the unsafe contract](unsafe-contract.md#what-you-promise) lists what to check.

```eider,compile_fail=E0802
extern "c" fn abs(n: i32) -> i32
fn main() uses io, ffi {
    print(abs(-3))
}
```

**Fix:** put the call in an `unsafe` block, after checking that it is safe for these arguments.

```eider
extern "c" fn abs(n: i32) -> i32
fn main() uses io, ffi {
    let a = unsafe { abs(-3) }
    print(a)
}
```

```output
3
```

**Also E0802:** a C function or an `unsafe fn` used as a value. Wrap it in a closure:
`|n: i32| -> i32 { unsafe { abs(n) } }`.

## E0803

**A C function is declared with a type that C can't take or return.**

**Why:** a `String` or an `Option` has a layout that only Eider knows. C code would misread it.

```eider,compile_fail=E0803
extern "c" fn puts(s: String) -> i32
fn main() {}
```

**Fix:** use a type that C has, here `str`.

```eider
extern "c" fn puts(s: str) -> i32
fn main() uses ffi {
    let r = unsafe { puts("from C") }
}
```

```output
from C
```

What is allowed:

| In | Types |
|---|---|
| a parameter of an `extern "c"` function | integers, `f32`, `f64`, `bool`, `str`, and `List[u8]` (also `inout`) |
| the result of an `extern "c"` function | the same without the list, or `()` |
| an `export fn` | integers, `f32`, `f64`, `bool`, `str`, `()` as the result, records made only of these, `String`, `List[u8]`, and `Mutex[T]` of a record or enum `T` without type parameters |

A record with its own `Drop` can't cross, and a [range type](types.md#range-types) can't come in from C. See
[C interop](ffi.md).

## E0804

**The imported module doesn't exist, or its file can't be read.**

**Why:** `import std.nothing` names a file `nothing.ei` in `std`, and there is none.

```eider,compile_fail=E0804
import std.nothing
fn main() {}
```

**Fix:** correct the module path, or create the module.

In a file that belongs to no package, `import util` means the file `util.ei` beside it. To use a library, your program needs
an `eider.toml`: start with `eider init`, then `eider add <name>`.

**Also E0804:** a use of an unknown module through a namespace (`std.nothing.f()`), and in the deprecated quoted form a path
that doesn't exist (`import "util.ei"`) or a path into `deps/` (import the package by name).

## E0805

**This `export fn` can't be exported.** In the example, it is generic.

**Why:** C needs one function with fixed types, and a generic function is many.

```eider,compile_fail=E0805
export fn id[T](x: T) -> T { x }
fn main() {}
```

**Fix:** export a concrete wrapper.

```eider
fn id[T](x: T) -> T { x }
export fn id_i32(x: i32) -> i32 { id(x) }
fn main() uses io { print(id_i32(4)) }
```

```output
4
```

**Also E0805:** a library without any `export fn` (`eider build --lib`, `eider emit-header`, `--wasm`), reported at line 1:
nothing in it could be called. And an export with the name of a function that the compiler adds to the C interface
([text, bytes and state](ffi.md#text-bytes-and-state)), such as `free` in a library that returns a `String`.

## E0806

**The program uses something that WebAssembly doesn't have here.** It is checked only with `--wasm`:

```eider,ignore
export fn greet(name: str) -> i32 { return 1 }
```

```text
$ eider check --wasm greet.ei
error[E0806]: parameter `name` has type str; WebAssembly exports take only integers, f32, f64, bool, String and List[u8]
```

**Why:** an exported function is called from JavaScript, and the generated loader can convert only these types. A
WebAssembly module also has one thread and no operating system.

**Fix:** use a `String` here. In general, pass numbers, `bool`, a `String` or a `List[u8]`; for a record, pass
[JSON text](../guide/json.md).

**Also E0806:**

- a result other than these types or `()`;
- any use of threads (`spawn`, `Task`, `Mutex`, `Chan`), reported at line 1;
- a use of the operating system (files, sockets, processes): the module gets it from the page or the host instead.

See the [WebAssembly guide](../guide/wasm.md).

## E0807

**A `comptime` value could not be computed.** The message says why; here the code divides by zero.

**Why:** the code after `comptime` runs while the program is compiled. When it fails, there is no value to put in the
program.

```eider,compile_fail=E0807
fn ratio(n: i32) -> i32 { 100 / n }
const R: i32 = comptime ratio(0)
fn main() uses io { print(R) }
```

**Fix:** find the cause in the message, as for a failure at run time. Here, don't divide by zero.

```eider
fn ratio(n: i32) -> i32 { 100 / n }
const R: i32 = comptime ratio(4)
fn main() uses io { print(R) }
```

```output
25
```

**Also E0807:**

- the code uses something that doesn't run at compile time: floats, threads, C functions, a `dyn` value
  ([what runs](comptime.md#what-runs));
- the constant's type can't be a constant: a float, a `Map`, a function, a `Ref`, `Mutex` or `Chan`;
- `embed("file")` of a file that is missing, isn't text or lies outside the package
  ([Embedding a file](comptime.md#embedding-a-file));
- a [generated module](comptime.md#generated-modules) whose text isn't valid Eider;
- the code calls itself too deep, or runs too long.

## E0808

**Two files of the program count as the same module.**

```eider,ignore
import lib.geometry as g1
import lib2.geometry as g2

fn main() {}
```

**Why:** a file that belongs to no package is known by its file name alone. `lib/geometry.ei` and `lib2/geometry.ei` are
both `geometry`, so their items would have the same names.

**Fix:** rename one of the files, or put them in packages: two packages may each have a module of one name
([Module identity](modules.md#module-identity)).

**Also E0808:** two copies of one package, loaded from different directories. The error is at the second import.

## E0809

**You import a package that your `eider.toml` doesn't list.**

**Why:** a package can use only its own direct dependencies, so that `eider.toml` shows all of them, with what each may do.
Packages that your dependencies bring along don't count.

```eider,compile_fail=E0809
import "json"
fn main() {}
```

**Fix:** add the package: run `eider add json` in the directory of your `eider.toml`.

Pass `--path <dir>` or `--git <url> --version <v>` to `eider add` for a package that isn't in the registry.

If you meant one of your own files, write your package's name first: `import app.util` for `util.ei` in the package `app`.
If the file is in no package, create one with `eider init`.

**Also E0809,** in the deprecated quoted form: a package import from a file in no package (as above), a malformed import string
(`"Geo"`, `"geo//util"`), and `"std"` or `"core"` alone.

## E0810

**The compiler can't find where a package is stored.** Usually its dependencies haven't been fetched yet:

```text
error[E0810]: can't locate package `json`: there is no eider.lock in <dir>
  --> nolock.ei:2:1
  |
2 | import json
  | ^
  help: run `eider fetch` in <dir>
```

**Why:** building never downloads anything. The file `eider.lock` says which version of each package to use and where it
is, and `eider fetch` writes it.

**Fix:** run `eider fetch` in the directory of your `eider.toml`.
Do this after you clone a project, and after you edit `[deps]` by hand.

**Also E0810:** `eider.lock` has no entry for the package, or names a directory that doesn't exist; or an `eider.toml` or
`eider.lock` can't be read, because it isn't valid.

## E0811

**A package was written for another version of Eider than the one you use.**

```text
error[E0811]: package `newer` needs Eider 9.9 (`eider = "9.9"` in <dir>/newer/eider.toml), but this toolchain is 0.14
  --> main.ei:3:1
  |
3 | import newer
  | ^
  help: build it with an Eider 9.9.x toolchain, or port it to 0.14 and set `eider = "0.14"` in <dir>/newer/eider.toml
```

**Why:** before version 1.0, a minor release (0.13 to 0.14) may change the language. The `eider` line in a package's
`eider.toml` says which versions it works with, and every build checks it. A package without the line is not checked.

**Fix:** one of these:

- For a dependency, take a version made for your Eider: `eider update`, or `eider add` with another version.
- Use an Eider version the package accepts: `eider toolchain install 0.10`, then `eider +0.10 build`. `eider version`
  shows the one you have.
- For your own package, check it on this version and change its `eider` line. The
  [forms it can have](modules.md#the-eider-version-a-package-needs) are one series (`"0.14"`), a lowest version
  (`">=0.10"`, `">=0.10.3"`) and a range (`">=0.10, <0.12"`).

If the help names `EIDER_TOOLCHAIN`, that variable chose the version you have, whatever the project asks for. Unset it, or point it at the
version you need.

The error is at line 1 of your program for your own package, and at the first import for any other.

With a lowest version or a range, the message names it:

```text
error[E0811]: package `floor` needs Eider 9.9 or newer (`eider = ">=9.9"` in <dir>/floor/eider.toml), but this toolchain is 0.14
  help: build it with an Eider 9.9 or newer toolchain
error[E0811]: package `capped` needs Eider from 0.1 up to, not including, 0.2 (`eider = ">=0.1, <0.2"` in <dir>/capped/eider.toml), but this toolchain is 0.14
  help: build it with an Eider toolchain older than 0.2, or check the package on this toolchain and raise the ceiling in <dir>/capped/eider.toml
```

A patch in the lowest version counts in its own series only: `">=0.10.3"` accepts 0.11.0.

**Also E0811:** a value in none of these forms (`"0.1.0"`, `"latest"`, `"^0.9"`, `"<=0.9"`, `">=0.9, <0.12.1"`):

```text
error[E0811]: package `badrange` has `eider = "^0.9"` (<dir>/badrange/eider.toml), which is not a toolchain version or range
  help: write `eider = "0.14"` (that series only), `eider = ">=X.Y"` (X.Y or any later toolchain) or `eider = ">=X.Y, <A.B"` (from X.Y up to, not including, A.B)
```

**A note on other errors.** A package that says `">=0.1"` accepts versions that didn't exist when it was written, so it can
still fail to compile on one. The first error in it then carries a note:

```text
error[E0401]: expected i64, found bool
  --> main.ei:5:18
  |
5 |     let a: i64 = true
  |                  ^
  note: package `floornote` declares `eider = ">=0.1"` and this toolchain is 0.14: a change after 0.1 may be the cause
```

## E0812

**A package depends on a package with its own name.**

```text
error[E0812]: `selfdep` is both this package and one of its dependencies (<dir>/selfdep/eider.toml)
  --> selfdep.ei:2:1
  |
2 | import selfdep.util
  | ^
  help: an import's first segment names one package, and a package can't depend on one with its own name: rename this package (`[package] name`) or drop the dependency
```

**Why:** `import selfdep.util` could mean a file of either package.

**Fix:** rename your package (`name` under `[package]`), or remove the dependency.

## E0813

**Two imports use the same name for different modules.** Both are called `fs` here.

**Why:** `fs.read` could mean either.

```eider,compile_fail=E0813
import std.fs
import std.io as fs
fn main() {}
```

**Fix:** give one of them another name with `as`:

```eider
import std.fs
import std.io as out
fn main() uses io, fs { out.outln(fs.join("a".bytes(), "b".bytes())) }
```

```output
a/b
```

This includes `std` used both as the namespace and as the alias of a module. In the deprecated quoted form this is not an
error: the later import wins.

## E0814

**The package declares a C function that its `eider.toml` doesn't list.**

```toml
[package]
name = "undeclared"
version = "0.1.0"

[ffi]
symbols = ["labs"]
```

```text
error[E0814]: extern function `abs` binds a C symbol that package `undeclared` does not declare in the `[ffi]` table of its eider.toml
  --> undeclared.ei:3:15
  |
3 | extern "c" fn abs(x: i32) -> i32
  |               ^
  help: add it: `symbols = [..., "abs"]` under `[ffi]` in <dir>/undeclared/eider.toml (the table lists every C symbol the package's externs may bind)
```

**Why:** the compiler can't check C code, so the `[ffi]` table shows a reviewer all the C functions a package uses. A new
one can't slip in with a change to the code alone ([the unsafe contract](unsafe-contract.md#the-ffi-table)).

**Fix:** add the function to `symbols`, after checking that the package should call it, or remove the declaration.

A package that declares C functions and has no `[ffi]` table is not an error: `eider lint` suggests adding one
(`undeclared_ffi`).

## E0820

**No attribute has this name.** When a declared one is close, the compiler's fix renames it.

**Why:** an attribute that nothing declares would be ignored without a word, and a typing mistake would go unnoticed.

```eider,compile_fail=E0820
attr json { name: str = "" }

@[jsno(name = "id")]
fn main() {}
```

**Fix:** use a declared attribute (`@[json]`), or import the package that declares it.

The name must be an attribute declared in this file, or the name of an imported package that has an attribute of its own
name, or `alias.name` for an attribute of an imported module. See [Attributes](attributes.md#using-an-attribute).

## E0821

**The attribute has no key of this name.** When one is close, the compiler's fix renames it; otherwise the help lists the
keys.

**Why:** a misspelled key would be ignored, and the attribute would not do what you wrote.

```eider,compile_fail=E0821
attr json { name: str = "" }

@[json(nam = "id")]
fn main() {}
```

**Fix:** use one of the declared keys.

## E0822

**An attribute is given a wrong value, or is declared wrongly.** In the example, the required key `path` is missing.

**Why:** attributes are read while the program is compiled, so every value must be known then and have the declared
type.

```eider,compile_fail=E0822
attr route { path: str }

@[route]
fn main() {}
```

**Fix:** give the key (`@[route(path = "/")]`), or a default in the declaration
(`attr route { path: str = "/" }`).

**Also E0822:**

- a value that isn't a literal or a constant;
- a key given twice, or an attribute given twice on one item;
- a key without a value (`@[json(skip)]`) that isn't a `bool`;
- in a declaration, a key whose type isn't an integer type, `f64`, `bool` or `str`;
- a value outside a key's [`values`, or on the wrong kind of field](attributes.md#a-key-with-a-set-of-values-or-for-one-kind-of-field).

## E0823

**You use something that its author has retired.** The message has the author's advice.

**Why:** a library that changes warns you first (the [lint `deprecated`](../tooling/compiler.md#lints)). In a later version it makes the use
an error, so that you still learn what to use instead. After that the name is gone.

```eider,compile_fail=E0823
@[deprecated("use `sum`", since = "0.12", error = true)]
fn add(a: i32, b: i32) -> i32 { sum(a, b) }

fn sum(a: i32, b: i32) -> i32 { a + b }

fn main() uses io { print(add(1, 2)) }
```

**Fix:** do what the message says. If you can't yet, stay on the version of the library before this one.

## E0830

**`fields`, `variants` or `x.[f]` is used on something that doesn't have them.** In the example, `fields` is asked of an
enum.

**Why:** a record has fields and an enum has variants.

```eider,compile_fail=E0830
type Shape = | Circle(r: i64) | Empty

fn f() {
    comptime for x in fields(Shape) {}
}

fn main() { f() }
```

**Fix:** `variants(Shape)`, then `fields(v)` for a variant's payload.

**Also E0830:**

- `variants(...)` of a type that isn't an enum;
- `x.[f]` where `x` has another type than the one `f` comes from;
- a member of a reflected name other than `name`, `index`, (a variant's) `matches` and (a method's) `params`;
- a `comptime for` as an argument list that doesn't go over the fields of what it builds, or the parameters of the method
  it calls;
- `x.[m]` of a method without a call, and `x.[f](...)` of a field.

See [Comptime reflection](reflection.md).

## E0831

**The variable of a `comptime for` is used like an ordinary value.**

**Why:** `x` stands for a field while the program is compiled. When the program runs it doesn't exist.

```eider,compile_fail=E0831
type P = { a: i64 }

fn f() {
    comptime for x in fields(P) {
        let y = x
    }
}

fn main() { f() }
```

**Fix:** use `x.name`, `x.index`, `p.[x]` or `attr[A](x)`.

**Also E0831:** `p.[e]` where `e` isn't the variable of a `comptime for`.

## E0832

**A `comptime if` depends on something that is known only when the program runs.**

**Why:** `comptime if` decides which code is compiled at all, so its condition may use only literals, constants, reflected
names and indexes, attribute values, and operators on them.

```eider,compile_fail=E0832
fn f(n: i64) {
    comptime if n > 2 {}
}

fn main() { f(1) }
```

**Fix:** an ordinary `if` for a value known only at run time.

**Also E0832:** `break` directly inside a `comptime for`, whose body is not a loop at run time. `continue` works: it goes to
the next field.

## E0833

**A type derives a trait, and one of its fields doesn't have that trait.** The message names the field and its type:
`Checkout.session: type Session is not Describe`.

**Why:** a derived trait works by going through the fields, so every field must have it as well.

```eider,compile_fail=E0833
@[derive]
trait Describe {
    fn describe(self, inout out: String) {
        comptime for f in fields(Self) { self.[f].describe(inout out) }
    }
}

impl Describe for i32 {
    fn describe(self, inout out: String) { out.append(String.from_int(self as i64)) }
}

type Session = { id: i32 }

@[derive(Describe)]
type Checkout = { session: Session }

fn main() {}
```

**Fix:** derive the trait for `Session` too (`@[derive(Describe)]`), or implement it.

Skip a field with an attribute that has a `skip` key, when the library offers one (`@[serialization(skip)]`). For a List, a Map or
an Option, the message names what it holds (`List[Item]` reports `Item`). See [Traits](traits.md#declaring-a-trait).

## E0834

**The body of a `gen fn` does something a generator can't.** In the example, it returns a value.

**Why:** a [generator](generators.md) runs in steps, and between them it is only a value. Its results are the values it
`yield`s, so `return` has nothing to give.

```eider,compile_fail=E0834
gen fn evens(n: i64) -> i64 {
    let mut i: i64 = 0
    while i < n {
        yield i
        i += 2
    }
    return n
}

fn main() {}
```

**Fix:** end the sequence with a plain `return` (or by reaching the end), and `yield` every value.

**Also E0834:**

- `yield` inside a closure: a closure is another function;
- `defer`: the generator may be dropped before it finishes;
- a `yield` in the middle of an expression that already holds a value: bind the earlier parts with `let` first.
