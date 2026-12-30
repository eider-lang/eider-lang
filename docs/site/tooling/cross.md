# Static executables

A program that you build on Linux normally needs the C library of a system like yours. Copy it to an older distribution, or into a small
container, and it may not start. A static executable has everything inside: one file that runs on any Linux with the same kind of
processor.

```sh
eider build --target x86_64-linux-musl -o shop
```

Use it for containers, for AWS Lambda, for a tool that others download, or to build for arm64 on an x86-64 machine. For a program that
stays on your own machine you don't need it.

| Target | Runs on |
|---|---|
| `x86_64-linux-musl` | Linux on Intel and AMD processors |
| `aarch64-linux-musl` | Linux on 64-bit ARM processors |

`musl` is the name of the C library that is built in.

## What the build host provides

You need three things beside clang: the linker lld, musl, and clang's runtime library.

| System | Install, to build for its own kind of processor |
|---|---|
| Fedora | `sudo dnf install clang lld musl-devel musl-libc-static compiler-rt` |
| Debian, Ubuntu | `sudo apt-get install clang lld musl-dev` |
| Alpine | `sudo apk add clang lld musl-dev compiler-rt` |

Eider tests this before it compiles, and says which part is missing:

```text
eiderc: this machine can't build a program for x86_64-linux-musl: a C test program does not compile and link for it
    clang: error: invalid linker name in argument '-fuse-ld=lld'
lld was not found: a cross build links with lld
```

### For another kind of processor

Your distribution's packages are for your own machine. A script in Eider's repository builds what is missing from the original sources,
into a directory of yours. It needs clang, llvm, make, cmake, git, curl, tar, xz and perl, about 1 GB of space while it runs, and no
administrator:

```sh
git clone https://github.com/eider-lang/eider-lang.git
sh eider-lang/scripts/release-env/sysroots.sh ~/sysroots aarch64-linux-musl
```

Then name the directory in `EIDER_SYSROOT`:

```sh
EIDER_SYSROOT=~/sysroots/aarch64-linux-musl eider build --target aarch64-linux-musl -o shop
```

Any other directory with musl and a compiler runtime for that processor works too, such as a musl cross toolchain or the unpacked packages
of a distribution. Files that it must hold: `libc.a`, `crt1.o`, `crti.o`, `crtn.o`, the C headers, and `libclang_rt.builtins*.a` or
`libgcc.a`.

> **Note:** a program that uses the `crypto` package, also through a library such as eider-tls, links a crypto library that comes with Eider
> for your own system and processor only. Build such a program on a machine of the kind it is for.

## Put it in a container

A static program needs no base image, so the image holds one file and there is nothing else to update in it. This `Dockerfile` goes beside
the `shop` that you built:

```text
FROM scratch
COPY shop /shop
ENTRYPOINT ["/shop"]
```

```sh
eider build --target x86_64-linux-musl -o shop
docker build -t shop .
docker run --rm shop
```

An empty image has no certificates. If the program makes TLS connections, copy your system's list into it as well, for example
`COPY ca-certificates.crt /etc/ssl/certs/ca-certificates.crt`.

## Always build this way

Name the target in `eider.toml`, and `eider build` needs no option:

```toml
[build]
target = "x86_64-linux-musl"
```

`eider build --target host` still builds for your own machine. `eider run`, `test` and `check` always do.

## What is different in a static program

- **Host names** are looked up in `/etc/hosts` and with the DNS servers of `/etc/resolv.conf`, and nowhere else. Names that your system
  gets another way, such as mDNS (`printer.local`) or LDAP, are not found. Without `/etc/resolv.conf`, a DNS server at 127.0.0.1 is asked.
- **Many threads that allocate memory at the same time** are slower, because musl's allocator has one lock. If your service is busy,
  measure both.
- **Plugins** (`dlopen`) can't be loaded.
- **Threads that a C library starts itself** get a small stack of 128 KiB, unless the library asks for more. Eider's own threads and tasks
  are not affected.

## An object to link on the target

When you can't get the C library of the other system, build only the object file. That needs nothing but clang, and it is also the way to a
program for the usual Linux C library, glibc, on another kind of processor:

```sh
eider build app.ei --object --target aarch64-linux-gnu -o app.o
```

Then make the program on the target machine, with its C compiler and the same version of Eider
(`<eider>` is the directory that `eider toolchain show` prints):

```sh
F="-std=c11 -O2 -pthread -I <eider>/core"
cc $F -c -o rt.o   <eider>/core/eider_rt.c
cc $F -c -o core.o <eider>/core/eider_core.c
cc $F -o app app.o rt.o core.o -lm
```

- Add `-l<name>` for each C library that your packages link.
- For a static program, put `-static` in the last line and `-DEC_STATIC_LIBM` into `F`. Without the second, the functions of `std.math`
  give NaN.
- `--object` takes the two targets above, and also `x86_64-linux-gnu` and `aarch64-linux-gnu`. Without `--target` it is for your machine.

## AArch64

Programs for arm64 were tested less than those for x86-64. The compiler, the runtime and the memory-safety tests ran on an arm64
server with Eider 0.8.1. Later versions are tested for arm64 in an emulator, and there only in part, so run your own tests on the real
machine.

## Common errors

| Message | Cause, and what to do |
|---|---|
| `lld was not found: a cross build links with lld` | Install the linker and the other packages: [What the build host provides](#what-the-build-host-provides) |
| `this machine can't build a program for ...` | The lines below it say what is missing. Without those packages you can still [build an object](#an-object-to-link-on-the-target) and link it on the other machine |

## Next

- [Build, run and check](compiler.md#the-target-sysarch-and-sysos): choose code by system and processor.
- [AWS and Lambda](../guide/aws.md): deploy a static program as a function.
