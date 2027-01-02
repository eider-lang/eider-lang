# Steps before the build

Most projects need nothing but `eider build`. Some have to make files first: a web page that npm puts together, code that another program
writes, or a table that is computed from data. Write such steps in Eider, in a file named `build.ei` beside `eider.toml`.
`eider build`, `eider run` and `eider test` then run it for you, and skip every step whose files are the same as last time.

Two needs have a simpler answer in `eider.toml`, without a `build.ei`: [C and C++ code](ffi.md#build-c-and-c-code-with-your-package) and
[files from the internet](ffi.md#use-c-code-from-the-internet).

## A first step

This project shows a web page that npm builds:

```eider,ignore
import std.build

fn main() uses io, fs, net {
    build.step("page", List["web/src/**", "web/package-lock.json"], List["web/dist/index.html"], || {
        build.run(List["npm", "--prefix", "web", "run", "build"])
    })
}
```

A step has a name, the files that it reads, the files that it writes, and what to do. The program can then put the page into itself:

```eider,ignore
const PAGE: str = comptime embed("web/dist/index.html")
```

The first `eider build` prints `build: page` and runs npm. The next one doesn't, until you change something in `web/src`.

**Name everything that the step reads.** Eider looks only at the files you name, so it can't notice a change in another one. In a path,
`*` stands for any part of a name and `**` for any folders: `web/src/**` is all that is in `web/src`.

## Write code with a program

Here, `tools/units.ei` prints an Eider module, and the step keeps what it prints:

```eider,ignore
import std.build

fn main() uses io, fs, net {
    let tool = build.program("tools/units.ei")
    build.step("units", List["tools/units.ei", "data/units.csv"], List["gen/units.ei"], || {
        build.write("gen/units.ei", build.output(List[tool]))
    })
}
```

`build.program` builds a program of your project and gives its path. Use the result like any module: in a package named `shop`, write `import shop.gen.units`. If your
program can compute the values while it is compiled, you don't need a step at all: see
[code that runs while compiling](../reference/comptime.md).

## What a step can do

| Function | What it does |
|---|---|
| `build.step(name, reads, writes, \|\| { ... })` | Runs the block when one of the files, or `build.ei` itself, changed |
| `build.run(argv)` | Runs a program and shows what it prints |
| `build.output(argv)` | Runs a program and gives what it prints |
| `build.write(path, data)` | Writes text or bytes to a file, and makes its folder |
| `build.program(file)` | Builds a program of your project and gives its path |
| `build.download(name)` | Gives the folder of a [`[download.<name>]`](../reference/ffi.md#downloads) in `eider.toml` |

When something fails, the build ends and says why. `build.ei` is a normal program, so you can use the rest of the standard library as well.
Steps run in the order in which you write them.

## Good to know

- All paths start at the folder of `eider.toml`, wherever you run the command.
- Only the project that you build runs its `build.ei`. That of a dependency is never run. If others use your package, publish the files
  that your steps make with it.
- A step can also write C code that `sources` in `eider.toml` names. `build.ei` itself can't call C functions of your project, because it
  runs before they are compiled.
- `eider check` and your editor don't run it. They use the files of the last build.
- To run all steps again, delete `target/build-steps`.
- A file named `build.ei` that doesn't import `std.build` is a module like any other.

## Common errors

| Message | Cause, and what to do |
|---|---|
| ``no file matches `...`, which it reads`` | The path is misspelled, or an earlier step doesn't write the file yet |
| ``it did not write `...` `` | The step ran, but the file isn't there. Check the path in `writes` |
| ``` `npm run build`: ended with code 1``` | The program failed. Its own message is above |
| A step doesn't run though something changed | The step reads a file that it doesn't name. Add it to the files that it reads |

## Next

- [C and C++](ffi.md): code that your package brings along
- [Testing](testing.md): tests are skipped in the same way when nothing changed
