# Document your code

`eider doc` makes a website from the comments in your code: a page for each module, with search. You can add pages of your own. It
also runs the examples in the documentation as tests, so an example that no longer works fails your build and not your reader.

```sh
eider doc build          # in a package's directory: writes target/site/
eider doc test           # runs the examples
```

Open `target/site/index.html` in a browser. The site is plain files: you can read it from disk, or put it on any web server.

## Write doc comments

Put `///` above a function, type, trait, constant, method, field or variant. The text is Markdown, and its first sentence is
the summary in lists and search results.

```eider
//! Points and the distances between them.

/// A place on the grid.
type Point = {
    /// Horizontal, growing to the right.
    x: i64,
    y: i64,
}

/// The point that is `by` further to the right.
fn shifted(p: Point, by: i64) -> Point {
    Point(p.x + by, p.y)
}

fn main() uses io {
    print(shifted(Point(1, 2), 10))
}
```

```output
Point { x: 11, y: 2 }
```

`//!` at the top of the file describes the module. Items, fields and methods marked `private` or `internal` are left out.

To read the documentation of a package in the terminal, without a site:

```text
$ eider eiderc doc .
module mylib/mylib (mylib.ei)
    A library: what is not `private` or `internal` is what importers see (`import NAME`).

fn add(a: i32, b: i32) -> i32
    The sum of two numbers.
```

`private` and `internal` items are left out, and so is a program's main file, which nothing can import. `--private` shows
them too.

### Link to other items

Write `api:` and the name: `[BufReader](api:std/stream#BufReader)` becomes [BufReader](api:std/stream#BufReader). `api:std/stream` is a
module and `api:std` a package. A field or method is `api:std/stream#BufReader.name`. If the item doesn't exist, the build fails, so
you find a broken link before your readers do.

## Examples that are tests

Every code block that is marked `eider` is a test. This one is a whole program, and the `output` block after it is what it must print:

````text
```eider
fn main() uses io {
    print("hello")
}
```

```output
hello
```
````

What you write after the three backticks says what is tested:

| Mark | Test |
|---|---|
| `eider` | the program builds and runs, and prints what the next `output` block says. Without one, it must exit with 0 |
| `eider,fragment` | the same for a few lines, which are put into a `main` that has `uses io`. Imports are allowed |
| `eider,compile_fail` | it doesn't compile. `eider,compile_fail=E0401` also checks the first error's code |
| `eider,trap` | it builds, and stops with a runtime error |
| `eider,ignore` | shown, not tested. Use it when an example needs the network or a package |
| `sh`, `toml`, `json`, `c`, `text` | shown, not tested |

A fragment:

```eider,fragment
let greeting = "hello"
print(greeting)
```

```output
hello
```

A program that must be rejected, to show a mistake and its error:

```eider,compile_fail=E0401
fn main() {
    let n: i32 = true
}
```

And one that must stop at run time:

```eider,trap
fn main() {
    assert 1 + 1 == 3
}
```

Each test runs in an empty directory and is stopped after 30 seconds. The run ends with a summary, such as
`doc tests: 41 passed, 0 failed, 3 ignored`. A failure names the file and the line of the example, and makes the exit code 1.
To run the examples of one page only, name it: `eider doc test docs/site/guide/start.md`.

## Add your own pages

Put Markdown files in `docs/site/`, with a `SUMMARY.md` that lists them. The list is the navigation:

```text
# Summary

## Getting started

- [Installing](guide/install.md)
- [Hello, world](guide/hello.md)
  - [Explained](guide/hello-explained.md)

## API

- [mylib](api:mylib)
```

Then run `eider doc build` again. `eider doc test` tests the examples of these pages too.

- A page that isn't in the list isn't built.
- Link to another page by its file: `[the tour](../guide/tour.md#modules)`.
- A link to a page or heading that doesn't exist fails the build. So does an image from another website: keep images with your pages.
- You can use headings, lists, tables, links, images, quotes and code. HTML is shown as text.
- A quote that begins with `**Note:**`, `**Tip:**` or `**Warning:**` becomes a box, like this one:

> **Tip:** a page's title is its `#` heading.

You can list a page from outside `docs/site/`, for example `- [Design](../design/registry.md)`. Its examples are shown and not tested.

## Options

```sh
eider doc build --title "My library" --out public
```

| Option | Meaning |
|---|---|
| `--out <dir>` | where to write the site (default `target/site`) |
| `--site <dir>` | the directory with `SUMMARY.md` (default `docs/site`, if there is one); `--site ''` for a site with only the API |
| `--title <name>` | the name of the site (default: the name of the package) |
| `--repo-url <url>` | where links to other files of your repository go, such as `https://github.com/you/lib/blob/main` |

To document several packages on one site, put their directories at the end. On the site, press `/` to search.

## The API as data

For your own tools, `eider eiderc doc --json .` prints the API as JSON:

```json
{"format":1,"toolchain":"0.14.1",
"packages":[{"name":"std","dir":"/path/to/std","version":"0.14.0","description":"..."}],
"modules":[
{"package":"std","path":"stream","file":"stream.ei","doc":"...","doc_line":1,"items":[
{"kind":"fn","name":"read_all","anchor":"read_all","sig":"fn read_all[R: Reader](inout r: R) -> Result[List[u8], Error] uses io","line":160,"public":true,"doc":"Everything up to end of stream.","generics":[{"name":"R","bounds":["Reader"]}],"uses":["io"],"links":[{"start":18,"end":24,"to":"std/stream#Reader"}]}
]}]}
```

| Part | Fields |
|---|---|
| a module | `package`, `path`, `file`, `doc` (the `//!` text), `doc_line` (its first line, or 0) and `items` |
| an item | `kind` (`fn`, `record`, `enum`, `alias`, `trait`, `impl` or `const`), `name`, `anchor`, `sig` (the signature), `line`, `public`, `doc` |
| an item, where it applies | `generics`, `uses`, `links`, `members` (of kind `field`, `variant` or `method`), `flags` (`unsafe`, `extern` or exported) |
| an `impl` | also `trait` (empty when there is none), `for` and `for_link` |
| a `const` | also `type` |
| a link | `start` and `end`, byte positions in `sig`, and `to`, the item there |

It doesn't check the types, so it also works on code that doesn't compile yet. Problems are warnings on standard error.

## Next

- [Testing](../guide/testing.md): tests beside the code.
- [Publish a package](eider-pkg.md#publish-a-package): make your library available to others.
