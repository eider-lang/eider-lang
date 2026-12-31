# Write a command-line program

Make a small tool that reads files or a pipe, explains itself with `--help`, completes its flags in your shell, and is one file
that you can copy to another machine. The example is `topwords`, which shows the most frequent words of a text:

```text
$ topwords notes.txt -n 2
2 the
1 and
```

It uses [eider-command](https://github.com/eider-lang/eider-command). You describe the flags and arguments as a type, and the
parsing, the error messages, the help and the completions come from that. For a program that takes one argument and no flags,
`env.args()` from [std/env](api:std/env) is enough.

## Start the project

```sh
eider new topwords
cd topwords
eider add command
```

## Describe the command line

Replace `main.ei` with this:

```eider,ignore
import std.fs
import std.io
import std.iter
import std.sort
import std.strings
import std.utf8
import command

@[command(help = "show the most frequent words of text files", version = "0.1.0")]
type Options = {
    @[command(positional, hint = "file", help = "the files to read (none: standard input)")] files: List[String],
    @[command(short = "n", default = "10", help = "how many words to show"), check(min = 1, max = 1000)] top: usize,
    @[command(short = "m", default = "1", help = "leave out words shorter than this")] min_length: usize,
    @[command(help = "print the completion script for a shell")] completions: Option[command.Shell],
}
```

Each field is a flag, except `files`, which takes the words without a flag. The type of a field decides what is accepted:

| Field | On the command line |
|---|---|
| `usize`, `i64`, `String`, ... with a `default` | `--top 3`, `--top=3`, `-n 3` or `-n3` |
| `bool` | `--verbose`, `--no-verbose` |
| `Option[T]` | may be left out |
| `List[T]` | given several times |
| anything else without a `default` | must be given |

Add `env = "TOPWORDS_TOP"` to a field to also read it from an environment variable.

## Do the work

Keep the work in a function that knows nothing about files or the terminal. You can then test it directly:

```eider,ignore
type Count = { word: String, times: i64 }

/// How often each word of `text` occurs, the most frequent first.
fn count(text: String, min_length: usize) -> List[Count] {
    let mut seen: Map[String, i64] = Map.new()
    for word in strings.fields(strings.to_lower(text)) {
        if strings.char_count(word) < min_length { continue }
        seen.insert(word, seen.get(word).unwrap_or(0) + 1)
    }
    let mut all: List[Count] = List.new()
    for (word, times) in seen { all.push(Count(word, times)) }
    sort.sort_by(all, |a, b| if a.times == b.times { a.word.compare(b.word) } else { b.times.compare(a.times) })
}
```

## Read the input and set the exit code

```eider,ignore
fn main() -> i32 uses io, fs {
    let o: Options = command.read()
    match o.completions {
        Some(shell) => {
            io.out(command.completion_script("topwords", shell).bytes())
            return 0
        }
        None => {}
    }

    let mut text = String.from("")
    let mut status = 0
    if o.files.len() == 0 { text.append(utf8.lossy(io.read_all().unwrap_or(List.new()))) }
    for name in o.files {
        match fs.read_text(name.bytes()) {
            Ok(t) => text.append(t)
            Err(e) => {
                io.errln("topwords: {e}".bytes())
                status = 1
            }
        }
    }

    for c in iter.list(count(text, o.min_length)).take(o.top) { print("{c.times} {c.word}") }
    status
}
```

`command.read()` gives you the filled record. If the command line is wrong, it prints what is wrong and ends the program, so the
code after it only sees good values.

`main` returns the exit code, which is how scripts notice a problem:

| Code | Meaning here |
|---|---|
| 0 | everything worked, also for `--help` and `--version` |
| 1 | a file couldn't be read. The program goes on with the others, as `cat` does |
| 2 | the command line was wrong. `command.read` sets this one |

Results go to standard output with `print`, and messages to standard error with `io.errln`. A pipe then gets only results.

## Try it

Build it, and ask it for help:

```text
$ eider build -o topwords
$ ./topwords --help
Usage: topwords [flags] [files]...
show the most frequent words of text files

Arguments:
  [files]...   the files to read (none: standard input)

Flags:
  -n, --top <integer>          how many words to show (default 10)
  -m, --min-length <integer>   leave out words shorter than this (default 1)
      --completions <value>    print the completion script for a shell (one of bash, zsh, fish,
                               powershell)
  -V, --version                print the version
  -h, --help                   print this help
```

Now use it, and make some mistakes:

```text
$ printf 'one two one' | ./topwords
2 one
1 two
$ ./topwords --tpo 3 notes.txt
topwords: unknown flag --tpo; did you mean --top?
try `topwords --help`
$ ./topwords -n 0 notes.txt
topwords: --top: must be at least 1
try `topwords --help`
$ ./topwords notes.txt missing.txt -n 1
topwords: cannot read missing.txt: No such file or directory
2 the
```

While you work on it, `eider run main.ei -- notes.txt -n 2` builds and runs it in one step. Everything after `--` goes to your program.

A small program can also be a script. Make this its first line:

```text
#!/usr/bin/env -S eider run
```

After `chmod +x topwords.ei`, start it as `./topwords.ei notes.txt -n 2`. All options go to the script, without `--`. It is built the
first time you run it, and after that only when it changes. (Windows ignores the line: use `eider run` there.)

## Test it

```eider,ignore
test "the most frequent word comes first" {
    let c = count(String.from("The cat and the hat"), 1)
    assert c.len() == 4
    assert c[0].word == String.from("the")
    assert c[0].times == 2
}

test "the command line is described without mistakes" {
    assert command.mistakes[Options]().len() == 0
}
```

The second test finds mistakes in the description itself, such as two flags with the same letter. `eider test main.ei` runs both:

```text
test the most frequent word comes first ... ok
test the command line is described without mistakes ... ok

2 tests, 0 failed
```

To test how a command line is read, `command.parse_args` takes the words from your test instead of from the system.

## Add completions

The `--completions` flag prints a script for the user's shell. For Bash, with `topwords` on the `PATH`:

```sh
source <(topwords --completions bash)
```

Pressing Tab now offers flags, their values and file names. The first line of each script says where that shell looks for it. The
script asks the program, so it is never out of date. For the same reason, print nothing before `command.read()`.

## Have several commands

For a tool like `git`, with `tool add` and `tool list`, make the commands an enum and handle them with a `match`. The compiler
then tells you when you forget one:

```eider,ignore
import command

type Add = { @[command(positional, help = "what to do")] text: String }

type Cmd =
    | @[command(help = "add a task")] Add(o: Add)
    | @[command(help = "show the tasks", alias = "ls")] List

@[command(help = "a list of tasks")]
type Tasks = { @[command(subcommand)] cmd: Cmd }

fn main() uses io {
    let t: Tasks = command.read()
    match t.cmd {
        Add(o) => print("added {o.text}")
        List => print("nothing to do")
    }
}
```

## Give it to others

`eider build -o topwords` makes a program for machines like yours. For one that runs on every Linux machine with the same
processor type, and needs nothing installed there, build a static executable:

```sh
eider build --target x86_64-linux-musl -o topwords
```

That needs a linker and a C library on your machine; [Static executables](../tooling/cross.md) says which packages, and how to
build for ARM.

## Common errors

| Message | Cause, and what to do |
|---|---|
| `requires capability fs` (E0201) | Reading files needs `uses fs` on `main` |
| ``cannot infer type parameter `T` of `command.read` `` (E0409) | Say which record to fill: `let o: Options = command.read()` |
| `doesn't implement trait command.Value` (E0601) | A field has a type that can't be read from one word, such as a `Map`. The help line names the field |
| `missing the required flag --name` | The field has no default. Add `default = "..."`, or make it an `Option` |
| `unknown flag`, for a flag that exists | `eider run` took it for itself. Put `--` before your program's flags: `eider run main.ei -- --top 3` |
| `two flags are -v`, from `command.mistakes` | Two fields have the same `short` letter |

## Next

- [Everything `@[command(...)]` can say](https://github.com/eider-lang/eider-command/blob/main/docs/reference.md): groups of
  flags, flags that exclude each other, man pages
- [Errors](errors.md) and [Testing](testing.md)
- [std/fs](api:std/fs) and [std/proc](api:std/proc): files, and running other programs
