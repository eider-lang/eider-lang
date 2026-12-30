# Choose a library

Eider's [standard library](api:std) covers files, processes, sockets, time, collections and tests. For what is built on top of
that there are packages: web services, databases, command lines, AWS. This page says which one to take for a task, and when not
to.

```sh
eider search postgres     # find a package
eider add postgres        # add it: the newest version for your Eider
```

Every library in the tables is added this way, by the name in the first column. `eider add` also prints what the package may use,
such as the network or files, and writes that into your `eider.toml` ([Packages and dependencies](../tooling/eider-pkg.md)).

> **Warning:** All of these are alpha, like Eider. A new minor version of Eider can change their API, and none has had an outside
> security audit. Each README lists the library's limits: read them before you build on it.

## Build a web service or an API

Start with [Build a web service](services.md).

| Library | Take it for | Not for |
|---|---|---|
| [http](https://github.com/eider-lang/eider-http) | HTTP servers and clients: routing, WebSockets, HTTP/2, health checks, metrics | HTTP/3, which has no network transport yet, or HTTPS with servers that only speak TLS 1.2 |
| [openapi](https://github.com/eider-lang/eider-openapi) | a REST API whose OpenAPI description always fits the code; types and a client from someone else's description | data with fractional numbers, or types that contain themselves |
| [rpc](https://github.com/eider-lang/eider-rpc) | functions that other programs call, over JSON-RPC, gRPC or Connect | gRPC-Web from a browser |
| [auth](https://github.com/eider-lang/eider-auth) | JSON Web Tokens, password hashes, login with OpenID Connect | sessions, which you keep yourself. It has not been run against a real login provider |
| [template](https://github.com/eider-lang/eider-template) | HTML pages with your data in them, escaped for the place it appears in | templates written by people you don't trust |
| [smithy](https://github.com/eider-lang/eider-smithy) | a client and a server from one Smithy model | an API that has no Smithy model: openapi or rpc is less work |
| [tls](https://github.com/eider-lang/eider-tls) | TLS 1.3 over a connection of your own | HTTPS: `http.secure` in http does that for you |

## Read and write data formats

| Library | Take it for | Not for |
|---|---|---|
| [json](https://github.com/eider-lang/eider-json) | JSON to your types and back ([guide](json.md)) | JSON with comments or trailing commas |
| [toml](https://github.com/eider-lang/eider-toml) | configuration files, with the line of every mistake | changing a file and keeping its layout. For settings from a file, the environment and flags together, [std/config](services.md#read-settings) is enough |
| [proto](https://github.com/eider-lang/eider-proto) | Protocol Buffers, from `.proto` files or from your own types | the text format and editions. Its generator reads proto3 only |
| [markdown](https://github.com/eider-lang/eider-markdown) | Markdown to HTML that can't carry scripts | pages that must look exactly as on GitHub: it reads a subset |
| [compression](https://github.com/eider-lang/eider-compression) | gzip, zlib, deflate and zstd, with limits against tiny files that unpack to huge ones | speed: it is slower than the C libraries. HTTP bodies: http does those |

## Store data

[Use a database](databases.md) compares them and shows how to start.

| Library | Take it for | Not for |
|---|---|---|
| [postgres](https://github.com/eider-lang/eider-postgres) | PostgreSQL: rows as your types, transactions, a connection pool | other databases |
| [sql](https://github.com/eider-lang/eider-sql) | SQL that is checked against your schema before the program runs, and migrations | subqueries, `WITH`, `UNION` and window functions, which its checker doesn't know yet |
| [kv](https://github.com/eider-lang/eider-kv) | a store inside your program, in a directory, with nothing else to run | data that several processes write |

## Run it and find problems

[Logs, metrics and traces](observability.md) puts the first two together with http's metrics.

| Library | Take it for | Not for |
|---|---|---|
| [logging](https://github.com/eider-lang/eider-logging) | log lines as JSON | plain-text logs, or writing to files and syslog |
| [tracing](https://github.com/eider-lang/eider-tracing) | following a request through several services, with OpenTelemetry collectors | a single small program |
| [command](https://github.com/eider-lang/eider-command) | flags, commands, help and completions of a command-line program ([guide](command-line.md)) | a service's settings: std/config |

The [profiler](../tooling/profiler.md) shows where a program spends time and memory. It is a program that you build from its
[repository](https://github.com/eider-lang/eider-profiler), not a package to add.

## Use AWS

| Library | Take it for | Not for |
|---|---|---|
| [aws](https://github.com/eider-lang/eider-aws) | S3, DynamoDB, SQS and the other services, and Lambda functions ([guide](aws.md)) | anything important without a try: most services have not been called against AWS yet |

## Run machine-learning models

| Library | Take it for | Not for |
|---|---|---|
| [onnx](https://github.com/eider-lang/eider-onnx) | running ONNX models on the CPU. It needs ONNX Runtime and a small C library that you build first | GPUs, and static executables |
| [tokenizer](https://github.com/eider-lang/eider-tokenizer) | turning text into the numbers a BERT model reads | other kinds of tokenizers: it refuses them |

## Make desktop apps, or run JavaScript

These are programs that you install, not packages to add. Both are early.

- [eider-alloy](https://github.com/eider-lang/eider-alloy): desktop apps with a web page as the interface and Eider behind it. A
  prototype on Linux; first versions run on macOS and Windows.
- [eider-bao](https://github.com/eider-lang/eider-bao): a JavaScript and TypeScript runtime written in Eider. It runs small
  programs and services on Linux and is not ready for real work.

## Add something that isn't in the registry

Give the address of the Git repository and a version, or a directory on your machine:

```sh
eider add geom --git https://github.com/someone/geom.git --version 1.2.0
eider add geom --path ../geom
```

The name has to be the package's own. A package can [be published](../tooling/eider-pkg.md#publish-a-package) by anyone, and being
in the registry doesn't say that the code is good. Look at the code and at what it asks for.

## Learn from finished programs

| Program | Shows |
|---|---|
| [The Eider Shop](https://github.com/eider-lang/eider-example-shopping-service) | a whole web shop: an OpenAPI service, an admin API, logs, metrics and tracing, and one set of rules that runs in the server and in the page |
| [todo](https://github.com/eider-lang/eider-openapi/tree/main/examples/todo) | a REST service with tokens, CORS, metrics and time limits |
| [kvstore](https://github.com/eider-lang/eider-rpc/tree/main/examples/kvstore) | a JSON-RPC service |
| [table](https://github.com/eider-lang/eider-kv/tree/main/examples/table) | tables with two-part keys and transactions on the embedded store |
| [lambda-s3](https://github.com/eider-lang/eider-aws/tree/main/examples/lambda-s3) | a Lambda function that writes to S3 |
| [notes](https://github.com/eider-lang/eider-alloy/tree/main/examples/notes) | a desktop app |

The shop keeps its data in memory and has no payment or sign-in: it is there to read, not to sell with.
