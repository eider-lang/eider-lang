# Read and write JSON

Turn your own types into JSON and back without writing the conversion, and refuse input that doesn't fit with a message that says
where the mistake is. You describe the data once, as a type; the field names, the types and the rules are then checked every time
something is read.

```sh
eider add json
```

```eider,ignore
import std.serialization
import std.utf8
import json

@[derive(Serialize, Deserialize), serialization(rename_all = "camelCase")]
type User = {
    @[serialization(name = "id")] user_id: u64,
    display_name: String,
    email: Option[String],
    @[serialization(default)] score: i32,
}

fn main() uses io {
    let ada = User(7, String.from("Ada"), None, 3)
    print(json.to_string(ada).unwrap())

    let read: Result[User, serialization.Error] = json.from_string(r#"{"id": 9, "displayName": "Bob"}"#.to_string())
    match read {
        Ok(bob) => print("{bob.display_name} has {bob.score} points")
        Err(e) => print(utf8.lossy(serialization.error_text(e)))
    }
}
```

```text
{"id":7,"displayName":"Ada","email":null,"score":3}
Bob has 0 points
```

`@[derive(Serialize, Deserialize)]` is what makes a type writable and readable; use only one of the two if that is all you need.
The type you read is the one you write down, as in `let read: Result[User, ...]`. `json.from_bytes` and `json.to_bytes` do the
same with bytes.

The examples on this page need the [eider-json](https://github.com/eider-lang/eider-json) package. The same types also work with
TOML, through [eider-toml](https://github.com/eider-lang/eider-toml).

## Choose the names and what may be missing

A field is required unless you say otherwise. An `Option` field may be missing or `null`, and reads as `None`.

| Write this | On | To |
|---|---|---|
| `rename_all = "camelCase"` | a type | change the case of every key (`snake_case`, `kebab-case` and `SCREAMING_SNAKE_CASE` too) |
| `name = "id"` | a field, an enum's variant | give it another name in the document |
| `default` | a field | accept a missing member, and use the type's default value |
| `skip` | a field | never write it; when read, it gets its default value |
| `unknown = "ignore"` | a type, an enum's variant | accept members that you have no field for |
| `flatten` | a field that is a record | put its members in the outer object |
| `tag = "kind"` | an enum | name the member that says which variant it is |
| `with = module` | a field | convert it with your own functions ([below](#convert-one-field-yourself)) |

They go in `@[serialization(...)]`, which holds for every format. `@[json(...)]` takes the same keys and wins for JSON;
`@[toml(...)]` does the same for TOML. `flatten` is for JSON only. A misspelled key doesn't compile:

```text
error[E0821]: attribute `serialization` has no key `nmae`
  help: did you mean `name`?
```

## Check the values

A value can have the right type and still make no sense: an empty name, a negative price. State the rule on the field, and reading
enforces it:

```eider,ignore
@[derive(Serialize, Deserialize)]
type Product = {
    @[check(min_len = 3, max_len = 12)] sku: String,
    @[check(min = 0, max = 1_000_000)] price_cents: i64,
    @[check(format = "email")] contact: Option[String],
    @[check(one_of = "new,used")] condition: String,
}
```

```text
sku: must have at least 3 characters
price_cents: must be at least 0
contact: must be an email address
```

All broken rules of a record are reported together. `serialization.error_text(e)` gives them as one text, and
`serialization.messages(e)` as a list.

| Rule | Holds for |
|---|---|
| `min`, `max` | a whole number, both ends included; also each number in a `List` or `Map` |
| `fmin`, `fmax`, `above`, `below` | a fractional number: `fmin` and `fmax` include the bound, `above` and `below` don't |
| `min_len`, `max_len` | the characters of a `String`, the items of a `List`, the entries of a `Map` |
| `format` | `email`, `uuid`, `uri`, `date`, `date-time`, `ipv4` or `hostname` |
| `one_of` | the texts that are allowed, separated by commas |
| `by = module` | your own rule: `pub fn validate(v: T) -> Result[(), String]` in that module |

A rule that compares two fields is code: write it after reading.

## Read input you don't trust

`json.from_string` and `json.from_bytes` are made for input from outside. They are strict, and every error names the place:

```text
unknown field `admin`
missing field `displayName`
id: the number is out of range
id: expected an integer, found a string
tags[1]: expected a string, found an integer
trailing comma in an object at line 1, column 10 (byte 9)
a key repeated in an object at line 1, column 15 (byte 14)
```

They also stop at 8 MiB, 64 levels of nesting, strings of 1 MiB and 100,000 items per list or object, so a hostile document can't
use up your memory. `json.from_bytes_with` takes other limits.

> **Warning:** Plain `json.parse` has no size limit and allows repeated keys. For untrusted input use the functions above, or
> `json.parse_with(bytes, json.limits())`.

### Report everything that is wrong at once

By default, reading stops at the first field it can't read, such as a missing one or one inside a nested record. A person who
fills in a form wants the whole list. Read through `all_errors` for that:

```eider,ignore
let doc = json.parse_with(body, json.limits())?
let read: Result[Customer, serialization.Error] = Customer.deserialize(serialization.all_errors(json.deserializer(doc, doc.root)))
```

```text
name: must have at least 2 characters
address.city: must have at least 2 characters
address.zip: must be at least 1000
age: must be at least 18
missing field `email`
```

`json.from_string` gives only the two `address` lines for the same document.

## Enums

```eider,ignore
@[derive(Serialize, Deserialize), serialization(tag = "kind", rename_all = "snake_case")]
type Shape =
    | Circle(radius: i64)
    | @[serialization(name = "box")] Rect(w: i64, h: i64)
    | Empty
```

A list of the three variants is written as:

```json
[{"kind":"circle","radius":2},{"kind":"box","w":3,"h":4},"empty"]
```

Without `tag`, a variant with fields goes under its own name: `{"Circle":{"radius":2}}`.

## Keep a secret out of the JSON

Every type inside a type you write has to be writable too, or the program doesn't compile. So a password or a session never ends
up in an answer by accident:

```text
error[E0833]: Checkout.session: type Session is not Serialize
  help: mark Session with `@[derive(Serialize)]`, implement Serialize for it, or leave the field out (`@[serialization(skip)]` for Serialize and Deserialize)
```

Leave the type without `Serialize`, and mark the field with `skip`.

## Lists and trees that contain themselves

A record can't hold itself directly, so put it in a `Box`. The `Box` doesn't show in the JSON:

```eider,ignore
@[derive(Serialize, Deserialize)]
type Node = { value: i64, next: Option[Box[Node]] }
```

```json
{"value":1,"next":{"value":2,"next":null}}
```

Reading stops at the nesting limit (64 for `from_string`). Values from other sources, read with `serialization.from_value`, may be
512 levels deep; `serialization.from_value_with(v, max_depth)` changes that. Memory grows with the square of the depth, so raise
it with care.

## Convert a type yourself

When the JSON should look different from the type, write the two functions. Here an amount is a plain number:

```eider,ignore
type Money = { cents: i64 }

impl serialization.Serialize for Money {
    fn serialize[S: serialization.Serializer](self, inout s: S) -> Result[(), serialization.Error] { s.int(self.cents) }
}

impl serialization.Deserialize for Money {
    fn deserialize[D: serialization.Deserializer](d: D) -> Result[Money, serialization.Error] {
        let c = d.read_i64()?
        if c < 0 { return Err(serialization.fail(d, "an amount can't be negative")) }
        Ok(Money(c))
    }
}
```

Every type that contains a `Money` now uses them: `{"product":"tea","price":250}`. The error gets its place too: `price: an amount
can't be negative`.

### Convert one field yourself

To change a single field, for example a time that one API sends as milliseconds, put the same two functions in a module and name
it on the field. The field's type needs no `Serialize` or `Deserialize` then:

```eider,ignore
import app.unix_millis

@[derive(Serialize, Deserialize)]
type Event = { name: String, @[serialization(with = unix_millis)] at: time.DateTime }
```

```eider,ignore
// unix_millis.ei, in the package `app`
pub fn serialize[S: serialization.Serializer](v: time.DateTime, inout s: S) -> Result[(), serialization.Error] { ... }
pub fn deserialize[D: serialization.Deserializer](d: D) -> Result[time.DateTime, serialization.Error] { ... }
```

## Work with any document

When you don't know the shape, or need one value from a large document, read it as a tree:

```eider,ignore
match json.parse_with(r#"{"user": {"name": "Ada", "langs": ["en", "fr"]}}"#.bytes(), json.limits()) {
    Ok(doc) => {
        let langs = json.path(doc, doc.root, List["user".bytes(), "langs".bytes()]).unwrap()
        print("{json.len(doc, langs)} languages")          // 2 languages
    }
    Err(e) => print(utf8.lossy(json.error_text(e)))
}
```

## Common errors

| Message | Cause, and what to do |
|---|---|
| ``missing field `name` `` | The JSON lacks it. Make the field an `Option`, or give it a [default](#choose-the-names-and-what-may-be-missing) |
| ``unknown field `x` `` | The JSON has more than your type. That is an error unless the type says `serialization(unknown = "ignore")` |
| `age: expected an integer, found a string` | The JSON has `"1"` where your type wants `1`. The message starts with the field |
| `name: expected a string, found null` | Only an `Option` can be `null` |
| `age: expected a u8, the number is out of range` | Choose a larger type, such as `i64` |
| `trailing comma in an object at line 1, column 24` | JSON doesn't allow it. Comments aren't allowed either |
| `doesn't implement trait serialization.Serialize` (E0601) | Put `@[derive(Serialize, Deserialize)]` before the type |
| ``cannot infer type parameter `T` of `json.from_bytes` `` (E0409) | Say what you want to read: `let r: Result[Person, serialization.Error] = json.from_bytes(data)` |
| ``a string literal's `{...}` can't contain ...`` (E0001) | `{` in a string inserts a value. Write JSON in a raw string: `r#"{"name": "ada"}"#` |

## Next

- [Build a web service](services.md): JSON bodies, and these errors as HTTP answers
- [eider-json's reference](https://github.com/eider-lang/eider-json/blob/main/docs/reference.md)
- [std/serialization](api:std/serialization): the traits, for a format of your own
