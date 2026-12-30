# Attributes

Use an attribute to attach extra facts to a type, field or function that some other code will read: the name
a field has in JSON, the route a method serves, a limit a value must respect. The compiler checks every
attribute, so a misspelled one is an error instead of being ignored.

```eider
attr show { name: str = "", skip: bool = false }

type User = {
    @[show(name = "user_id")] id: u64,
    name: String,
}

fn labels[T](x: T) uses io {
    comptime for f in fields(T) {
        comptime if attr[show](f).name == "" { print(f.name) } else { print(attr[show](f).name) }
    }
}

fn main() uses io { labels(User(7, String.from("ada"))) }
```

```output
user_id
name
```

An attribute does nothing by itself. It is typed data; code that reads it with
[comptime reflection](reflection.md), as `labels` does here, gives it a meaning. Most programs only use the
attributes a library declares: [Read and write JSON](../guide/json.md) is the guide to start with. Declare your own when you
write such a library. Four attributes are [built in](#the-built-in-attributes).

## Declaring an attribute

The package that gives an attribute its meaning declares it, with `attr`:

```eider
pub attr json { name: str = "", skip: bool = false, depth: i32 = 0 }

fn main() {}
```

The declaration is a record type named like the attribute (here `json`, with the fields
`name`, `skip` and `depth`), whose fields are the attribute's keys. A key's type is an integer
type, `f64`, `bool` or `str`; anything else is E0822. A key with a default (`= literal`) may be left
out where the attribute is used; one without must be given.
 `attr` is a word with this
meaning only at the start of an item followed by a name and `{`, so it stays usable as a name
everywhere else.

## A key that names a module

A `str` key marked `@[names_module]` takes the name of an imported module as its value
(`std/serialization`'s `with`: `@[serialization(with = unix_millis)]`). Use it when a field needs its own functions,
for example a date stored in a different format. The name is checked where it is written
(E0822 if it is no imported module). The code that reads the attribute calls the module's functions with
`attr[A](f).with.serialize(...)`; read as data, the value is the module's name as a `str`.

```eider,ignore
pub attr serialization { name: str = "", @[names_module] with: str = "" }
```

## A key with a set of values, or for one kind of field

`@[key(...)]` on a key says what a use may give it. `values` lists the values of a `str` key;
`on` says the kind of field a use that gives the key goes on, `number` (the integer and float
types) or `text` (`String`, `str`). Both are checked where the attribute is used:

```eider,ignore
pub attr check {
    @[key(on = "number")] min: i64 = 0,
    @[key(values = "email, uuid, uri", on = "text")] format: str = "",
}
```

`@[check(format = "emial")]` is then E0822 with the fix `email`, and `@[check(min = 1)]` on a
`String` field is E0822. An `Option`, `Box` or `List` field is the kind of what it holds, a `Map`
field the kind of its values. A field whose type is an alias or a type parameter is not judged.

## Using an attribute

`@[` opens a group, a comma-separated list of attributes that ends at `]`; it is the only
way to write an attribute. A group goes inline before the thing it applies to, or alone on
the line above it (the list may span lines, and groups may follow one another). It applies to
an item (`type`, `fn`, `const`, `trait`, `impl`, `attr`), a record field, a variant (after
its `|`) or a function parameter (before `inout`):

```eider
attr json { name: str = "", skip: bool = false }
attr doc { text: str }

@[doc(text = "A registered user.")]
type User = {
    @[json(name = "user_id")] id: u64,
    name: String,
    @[json(skip), doc(text = "computed, never sent")]
    score: i64,
}

type Event =
    | @[json(name = "joined")] Joined(id: u64)
    | Left

fn main() uses io {
    let u = User(7, String.from("ada"), 0)
    print(u.id)
}
```

```output
7
```

The arguments are `key = value`, or a bare `key` for `key = true` (bool keys only). Each
value is a literal or a constant of the key's type, checked like a constant (E0401 for a
value of the wrong type, E0822 for anything that isn't a constant); a [`comptime`](comptime.md) constant
counts. Leaving out the parentheses (`@[json]`) gives every key its default.

`@` not followed by `[` is a syntax error. If you have old code with bare `@name(...)` attributes,
`eider migrate-attrs <file>` prints it rewritten.

An attribute can go on an item, a method of a trait or an impl, a record field, a variant, or one field of a
variant's payload (the values a variant carries): `| Circle(@[check(above = 0.0)] r: f64)`.

Which attribute `name` in a group means:

- an attribute `name` declared in the same module;
- else, when `name` is an import alias, the attribute `name` of the module it names: after
  `import json` (a package whose entry module declares `attr json`), `json(...)` is that
  attribute, which is how a package names its attribute after itself;
- `alias.name(...)` is the attribute `name` of the module `alias` names (it must be `pub`,
  else E0801).

### Syntax

```text
attr_decl       = ["pub"] "attr" name "{" { key ":" type ["=" literal] "," } "}"
attribute_group = "@" "[" attribute { "," attribute } [","] "]"
attribute       = name ["." name] ["(" { ( key ["=" expr] | string ) "," } ")"]
```

## Errors

| Code | When |
|---|---|
| E0820 | no attribute of that name (the fix renames a close one) |
| E0821 | the attribute has no such key (the fix renames a close one) |
| E0822 | a key type that isn't an integer, f64, bool or str; a value that isn't a constant; a key or an attribute given twice; a bare non-bool key; a required key left out; `deprecated` without a text |
| E0823 | a use of an item marked `@[deprecated("...", error = true)]` |
| E0401 | a value of the wrong type |
| E0801 | an attribute that is private to its module |

```eider,compile_fail=E0821
attr json { name: str = "", skip: bool = false }

type User = {
    @[json(nmae = "user_id")] id: u64,
}

fn main() {}
```

The fix here renames `nmae` to `name`.

## The built-in attributes

Four attributes need no declaration.

**`@[deprecated("...")]`** tells the people who use an item what to use instead. Put it before a function, method, type, trait,
constant, field or variant. Every use of it is a warning when a program is compiled, and with `error = true` it is an error (E0823):

```eider
@[deprecated("use `sum`", since = "0.12")]
pub fn add(a: i32, b: i32) -> i32 { sum(a, b) }

pub fn sum(a: i32, b: i32) -> i32 { a + b }

fn main() uses io { print(sum(1, 2)) }
```

| Key | Meaning |
|---|---|
| the text | what to do instead; it is required |
| `since` | the version in which you marked it, shown in the message |
| `error` | `true` makes a use an error; the default is a warning |

[Retire a part of your library](../tooling/eider-pkg.md#retire-a-part-of-your-library) shows how to use it over several versions.

**`@[track_caller]`** on a function makes its `panic` and `assert` report the line of the call, not their own
line, so an assertion helper points at the test that used it:

```eider
@[track_caller]
fn must_be_positive(n: i32) { assert n > 0, "not positive" }

fn main() { must_be_positive(1) }
```

A tracked function that calls another passes the location on. It goes on functions only (E0822) and takes
no keys (E0821). `testing.assert_eq`, `assert_ne` and `assert_ok` are declared with it.

**`@[derive(Trait, ...)]`** on a record or enum writes the implementation of those traits for you. **`@[derive]`** on
a trait is what allows that: the trait's default methods then work from the type's fields
(see [Traits](traits.md)).

**`@[allow(lint, ...)]`** silences warnings of `eider lint` ([the lints](../tooling/compiler.md#lints)) in the function,
`impl` or `trait` it precedes. It takes lint names, groups or `all` and nothing else (E0821
for an unknown name, E0822 for `key = value`).

```eider
@[allow(unused_uses)]
fn reserved() uses io {
    // the capability is declared for the callers that will need it
}

fn main() uses io { reserved() }
```

## Reading attributes

`attr[A](x)` gives the values of attribute `A` on a reflected field (a record's, or a
variant's payload field from `fields(v)`) or variant, or on a type,
and `has_attr[A](x)` whether it is there; see [Comptime reflection](reflection.md).
[Read and write JSON](../guide/json.md) shows a package built on them.
