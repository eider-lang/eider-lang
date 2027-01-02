# The eider command

`eider` is the one command you type. It builds, runs, tests and formats your code, manages your packages, and installs versions of Eider.
Each project can say which version it needs, and `eider` uses that one, so an upgrade for one project doesn't break another.

```sh
eider new hello      # a new package in hello/
cd hello
eider run            # build it and run it
eider test           # run its tests
```

## Installing Eider

### With mise

We recommend [mise](https://mise.jdx.dev/getting-started.html). It works on Linux, macOS and Windows, and also keeps Eider up to date:

```sh
mise use -g github:eider-lang/eider-lang
```

- **mise does not install clang and git**, which Eider needs: see [the table below](#what-your-system-needs).
- **For a release that is less than a day old**, add `--minimum-release-age 0s`, because mise waits 24 hours before it offers a new version.
- mise installs Eider 0.11.5 and newer. It compares the download with the checksum that GitHub has for the file, and does not check
  Eider's own signature. The installers below do.

### With Eider's installer

On Linux and macOS:

```sh
curl -fsSLO https://github.com/eider-lang/eider-lang/releases/latest/download/install.sh
sh install.sh --toolchain
export PATH="$HOME/.eider/bin:$PATH"
```

On Windows, in PowerShell:

```powershell
irm https://github.com/eider-lang/eider-lang/releases/latest/download/install.ps1 -OutFile install.ps1
powershell -ExecutionPolicy Bypass -File install.ps1 -Toolchain
$env:Path = "$env:USERPROFILE\.eider\bin;$env:Path"
```

The installer looks for the programs that Eider needs. When one is missing, it shows the command that installs it and asks before running
it. That step can need an administrator; everything else goes into `.eider` in your home directory.

| `install.sh` | `install.ps1` | What it does |
|---|---|---|
| `--toolchain` | `-Toolchain` | also installs the latest version of Eider; without it you get only the `eider` command |
| `--toolchain-version 0.14` | `-ToolchainVersion 0.14` | installs this version instead |
| `--modify-path` | `-ModifyPath` | adds `eider` to your `PATH` for good |
| `--deps` | `-Deps` | installs missing programs without asking, for scripts |

### What your system needs

Eider makes programs with clang: your system's, or on Windows one that it gets for itself.

| System | Needs |
|---|---|
| Linux, x86-64 or arm64 | clang 17 or newer, git, curl and OpenSSL 3 |
| macOS 11 or newer, Apple silicon | Apple's command line tools: `xcode-select --install` |
| macOS, Intel | the same; Eider 0.11.5 is the last release for it |
| Windows 10 or newer, x86-64 | Git: `winget install Git.Git`. Eider gets its own clang; with mise, run `eider toolchain clang` once |

The macOS programs are not notarized: `install.sh` and `eider` check their signature, but macOS stops one that you downloaded with a
browser. The Windows programs are not signed for Windows, so Smart App Control may stop them, and also programs that you build.

**On Windows**, `eider toolchain install` looks for a clang that fits. The one for Visual Studio does not. When there is none, Eider
downloads [LLVM-MinGW](https://github.com/mstorsjo/llvm-mingw) (180 MB, 460 MB on the disk), checks it and puts it into
`.eider\llvm-mingw`. It needs no administrator and changes nothing else. `eider toolchain clang` does only this step, and says which
clang is used.

If clang has another name on your system, such as `clang-19`, put it in `EIDER_LLVM_CC`. For a system without a release,
[build Eider from source](build-from-source.md).

## Update Eider

With mise:

```sh
mise upgrade github:eider-lang/eider-lang
```

With Eider's installer:

```sh
eider upgrade
```

That installs the newest patch of the version you use, such as 0.14.5 when you have 0.14.1, and makes it the default. Patches don't break
your code. It updates the `eider` command as well. `eider upgrade --check` only says what is new.

A new minor version, such as 0.15 after 0.14, can break code, so `eider upgrade` names it and leaves it to you:

```sh
eider toolchain install 0.15     # beside the one you have
eider toolchain use 0.15.0       # make it the default
```

[Upgrading Eider](compatibility.md) says what to do about your code. Older
versions stay installed, and a project that asks for one keeps using it.

## Pin a version for a project

A pin makes everyone who works on the project build it with the same series of Eider. `eider new` writes it into `eider.toml`:

```toml
[package]
name = "warehouse"
version = "0.1.0"
eider = "0.14"
```

Inside this project `eider` uses the newest 0.14 that is installed, and never 0.15. You can't pin one exact patch: patch releases only
fix things. When no version fits, `eider` stops and says what to do:

```text
eider: /home/me/warehouse/eider.toml (eider = "0.14") asks for Eider 0.14, which is not installed. Run `eider toolchain install 0.14` (or set EIDER_AUTO_INSTALL=1, or `auto_install = true` in config.toml, to install it when needed)
```

A library that works with several series can [name a range](compatibility.md#say-which-versions-your-package-works-with) instead.

If the project's team uses mise, run `mise use github:eider-lang/eider-lang@0.14` in it as well. That writes `mise.toml`, and the others
run `mise install`.

### Try another version once

```sh
eider toolchain install 0.10
eider +0.10 test          # one command with the newest installed 0.10
eider +0.10.3 test        # or with exactly this version
```

### See which version is used, and why

```text
$ eider toolchain show
0.14.0 (/home/me/.eider/toolchains/0.14.0)
  chosen by /home/me/warehouse/eider.toml (eider = "0.14")
```

`eider` takes the first of these that applies:

1. `+<version>` on the command line.
2. `EIDER_TOOLCHAIN`, the path of a directory with a version of Eider.
3. `eider = "..."` in the nearest `eider.toml`, in this directory or above it.
4. The version that this `eider` came with, when mise installed it.
5. The default, set by `eider toolchain use`.

## All commands

| Command | What it is for |
|---|---|
| `eider new <name> [--template cli\|lib\|service\|wasm]` | start a package in a new directory ([templates](eider-pkg.md#start-a-package)) |
| `eider run`, `build`, `test`, `check` | run a program, make an optimized one, run tests, see the errors quickly ([Build, run and check](compiler.md)) |
| `eider fmt`, `eider lint` | format code, find code that is probably a mistake |
| `eider doc build`, `eider doc test` | make a documentation site, test its examples ([Document your code](eider-doc.md)) |
| `eider search`, `add`, `remove`, `update`, `fetch`, `tree`, `vendor` | find and manage dependencies ([Packages and dependencies](eider-pkg.md)) |
| `eider grant`, `revoke`, `audit`, `vet` | control what dependencies may do, and check them |
| `eider upgrade [--check]` | move to the newest patch of the version you use (with mise: `mise upgrade`) |
| `eider toolchain install [<version>\|latest] [--force]` | download and install a version of Eider; `0.14` means its newest patch |
| `eider toolchain list` | what is installed, and what there is to install |
| `eider toolchain use <version>` | set the default |
| `eider toolchain remove <version>` | delete an installed version |
| `eider toolchain show` | which version is used here, and why |
| `eider toolchain clang` | which clang builds programs; on Windows it also gets one when none fits |
| `eider self update` | update the `eider` command (with mise: `mise upgrade`) |
| `eider version` | the version of `eider` and of the Eider it uses |
| `eider help` | the list of commands |

The `toolchain install`, `list` and `show` commands, `upgrade`, `self update` and `version` take `--json`, for scripts; a failure is then one line,
`{"error":"..."}`.

`eider` exits with the exit code of the program that it runs. Its own errors are 1, and a wrong use of a command is 2.

Behind `eider` are three programs: the compiler `eiderc`, `eider-pkg` and `eider-doc`. You rarely need their names, but messages can
mention them. `eider eiderc --help` and `eider eider-pkg --help` list every option they have.

## How downloads are checked

`eider toolchain install`, `eider self update` and the installers install nothing before two checks pass:

- **The signature.** The release's list of checksums is signed with Eider's release key, and `eider` has the public half built in. This
  stops a file that someone replaced on the download server. The signature names the version, so an old release can't be passed off as a
  new one.
- **The checksum.** The file you got is the one in that list, so a damaged or altered download is refused:

```text
eider: refusing eider-0.14.0-linux-x86_64.tar.gz: its SHA-256 is 3f1c..., but the signed SHA256SUMS says 9a2e... (a damaged or altered download)
```

To check a release by hand, see [Versions and releases](releases.md#keys-and-verification).

## Settings

| Variable | Meaning |
|---|---|
| `EIDER_HOME` | where versions of Eider and downloaded packages are kept (default `~/.eider`) |
| `EIDER_AUTO_INSTALL` | `1`: install the version that a project asks for when it is missing. Useful in CI |
| `EIDER_TOOLCHAIN` | use the version of Eider in this directory |
| `GH_TOKEN`, `GITHUB_TOKEN` | a GitHub token, optional. GitHub allows 60 requests an hour without one, which a shared CI address can use up. Without these, `eider` takes the token of `gh`, if you are logged in there |
| `EIDER_RELEASES` | another source of releases: `github:<owner>/<repo>`, or `file://<dir>` for a machine that is offline. The directory has one `v<version>/` for each release, with all of its files |

`auto_install = true` in `~/.eider/config.toml` does the same as `EIDER_AUTO_INSTALL=1`.

## Next

- [Getting started](../guide/getting-started.md): a first program.
- [Build, run and check](compiler.md): the options of the commands you use every day.
- [Packages and dependencies](eider-pkg.md): use libraries, and publish yours.
