# Build a web service

This page goes from an empty directory to a small HTTP service: it reads and writes JSON, refuses bad input with an answer that
says what is wrong, has tests that need no port, and is ready to run behind a load balancer. You need Eider ([Getting
started](getting-started.md)) and about 80 lines of code.

It uses [eider-http](https://github.com/eider-lang/eider-http). For an API that others will build clients for, look at [OpenAPI or
JSON-RPC instead?](#openapi-or-json-rpc-instead) first.

> **Note:** Eider and its libraries are alpha: the API changes with Eider's minor versions, and nothing has had an outside
> security audit.

## Start the project

```sh
eider new notes
cd notes
eider add http
```

`eider add` finds the newest version that fits your Eider, writes it to `eider.toml`, and says what the library may use:

```text
found http 0.11.1 at https://github.com/eider-lang/eider-http.git
added http 0.11.1 — it uses: clock, fs, io, net, threads (granted)
```

`eider new notes --template service` starts you with a one-route server instead. Run `eider fetch` in it once, to download http.

## Describe the data

The service keeps notes. Replace `main.ei` with the types it works with:

```eider,ignore
import std.net
import std.sync
import http
import http.extract
import http.middleware
import http.problem
import http.router
import http.service
import http.testing

@[derive(Serialize, Deserialize)]
type NewNote = { @[check(min_len = 1, max_len = 200)] text: String }

@[derive(Serialize, Deserialize)]
type Note = { id: i64, text: String }

@[derive(Serialize, Deserialize)]
type NoteId = { id: i64 }

/// The notes, shared by every request.
type Store = { notes: sync.Lock[List[Note]] }
```

`@[derive(Serialize, Deserialize)]` lets a type be written as JSON and read back. `@[check(...)]` is a rule that is enforced while
reading, so your code never sees an empty note. [JSON](json.md) has all the rules.

Requests are handled at the same time, on several threads. What they share goes in a lock, which lets one of them in at a time.

## Write the handlers

A handler takes a request and returns a response, or an error:

```eider,ignore
fn create(store: Store, q: http.Request) -> Result[http.Response, problem.ApiError] uses io, clock {
    match extract.json[NewNote](q) {
        Ok(n) => {
            let made = store.notes.modify(|inout all| -> Note {
                    let note = Note(all.len() as i64 + 1, n.text)
                    all.push(note.copy())
                    note
                })
            Ok(extract.respond_json(201, made))
        }
        Err(e) => Err(e.problem())
    }
}

fn show(store: Store, q: http.Request) -> Result[http.Response, problem.ApiError] {
    match extract.path[NoteId](q) {
        Ok(wanted) => {
            for n in store.notes.get() {
                if n.id == wanted.id { return Ok(extract.respond_json(200, n)) }
            }
            Err(problem.not_found("no such note"))
        }
        Err(e) => Err(e.problem())
    }
}
```

`extract.json` reads the body into your type, and `extract.path` does the same for the parts of the path. `extract.query` and
`extract.form` are there too.

> **Warning:** Keep the code inside `modify` short, and don't do anything there that can fail with a trap, such as an index out of
> range. After a trap in there the value may be half changed, so the lock refuses every later use, and the requests that need it fail.

## Connect the routes and start the server

```eider,ignore
fn app() -> router.Router uses io, clock {
    let store = Store(sync.lock(List.new()))
    let mut r = router.new()
    r.post("/notes", middleware.errors(|q| create(store, q)))
    r.get("/notes/:id", middleware.errors(|q| show(store, q)))
    r
}

fn main() uses io, net, clock, threads, fs {
    let addr = net.ipv4(127, 0, 0, 1, 8080)
    let stats = service.run(addr, app(), service.options()).unwrap()
}
```

`middleware.errors` turns an `Err` into a JSON answer in the standard problem format (RFC 9457). Run it with `eider run main.ei`,
and try it from another terminal:

```text
$ curl localhost:8080/notes -H 'Content-Type: application/json' -d '{"text": "buy tea"}'
{"id":1,"text":"buy tea"}
$ curl localhost:8080/notes/9
{"type":"about:blank","title":"Not Found","status":404,"detail":"no such note"}
$ curl localhost:8080/notes -H 'Content-Type: application/json' -d '{"text": ""}'
{"type":"about:blank","title":"Unprocessable Content","status":422,"detail":"the request is not valid","errors":[{"in":"body","pointer":"#/text","detail":"must not be empty"}]}
```

A body that isn't JSON is a 400, one that is too large a 413, and one with another `Content-Type` a 415.

`eider run main.ei --watch` restarts the server whenever you save a file.

## Test it without a port

`http.testing` calls your routes inside the test, so tests are fast and can't collide over a port. Add to `main.ei`:

```eider,ignore
test "a note can be read back" {
    let c = testing.client(router.handler(app())).with_header("Content-Type", "application/json")
    assert c.send("POST", "/notes", List[], r#"{"text": "buy tea"}"#.bytes()).status == 201
    let r = c.get("/notes/1")
    assert testing.is(r, 200, "application/json")
    assert testing.text(r) == r#"{"id":1,"text":"buy tea"}"#.to_string()
}

test "an empty note is refused" {
    let c = testing.client(router.handler(app())).with_header("Content-Type", "application/json")
    assert c.send("POST", "/notes", List[], r#"{"text": ""}"#.bytes()).status == 422
}
```

```text
$ eider test main.ei
test a note can be read back ... ok
test an empty note is refused ... ok

2 tests, 0 failed
```

## What `service.run` gives you

You get these without asking, because a service in production needs them:

| What | Why |
|---|---|
| `GET /healthz` and `GET /readyz` | a load balancer or Kubernetes asks them whether to send traffic |
| `GET /metrics` | counts and response times for Prometheus ([Logs, metrics and traces](observability.md)) |
| a JSON log line per request, and an `X-Request-Id` | to find what happened to one request |
| a limit of 1000 requests a second for each client address | one client can't use up the server |
| compressed answers | less traffic |
| a clean stop on SIGTERM or Ctrl-C | `/readyz` turns 503, the server goes on for 5 seconds, and running requests finish |
| a 500 when a handler traps | one bad request doesn't end the service |

Change them with the options, for example `service.options().no_rate_limit()` or `.with_drain_delay(time.seconds(1))`.

> **Warning:** Behind a proxy, every request seems to come from the proxy, so all clients share one rate limit. Name the proxies
> you trust: `service.options().with_trust(proxy.trust_none().allow("10.0.0.0/8").unwrap())`, with `import http.proxy`.

> **Warning:** An answer that holds a secret next to text from the request can leak the secret when it is compressed. Send such an
> answer through `compress.never(response)` (`import http.compress`), or turn compression off with `no_compression()`.

## Stop a slow request

The server already limits how long a client may take: 10 seconds to send a request, 10 to take the answer, 5 between two requests.
A slow handler is up to you. Give its route a time limit:

```eider,ignore
import std.task
import std.time

    let slow = task.pool(4, 16)     // 4 threads, and at most 16 requests waiting for one
    r.get("/export", middleware.timeout(time.seconds(2), slow, |q| export_all(store)))
```

```json
{"type":"about:blank","title":"Service Unavailable","status":503,"detail":"the handler did not answer within 2000 ms"}
```

`task.pool` starts threads, so `app` now needs `uses io, clock, threads`. The limit bounds the answer and not the work: a late
handler still runs to its end on its thread. Pass a deadline to whatever it waits for, as the [database calls](databases.md) do.

## Read settings

`std/config` fills a record from defaults, a TOML file, environment variables and flags, each over the one before:

```eider,ignore
import std.config
import std.env
import std.error

type Settings = {
    @[config(default = "127.0.0.1")] host: String,
    @[config(default = "8080", help = "the port to listen on")] port: i32,
}

fn main() -> Result[(), error.Failure] uses io, net, clock, threads, fs {
    let set: Settings = config.load(String.from(""), "NOTES", env.args())?
    let addr = net.parse(set.host.bytes(), set.port)?
    let stats = service.run(addr, app(), service.options())?
    Ok(())
}
```

Now `NOTES_PORT=9000` and `--port=9000` both work. The first argument of `load` is the text of a TOML file, empty here. A mistake
stops the program with a message instead of being ignored:

```text
error: config: unknown flag --prot
```

A field without a default has to be set somewhere, except a `bool` (false) and an `Option` (`None`). `@[config(name =
"http.port")]` gives a field another key: `port` under `[http]` in the file, `NOTES_HTTP_PORT`, `--http.port`. See
[std/config](api:std/config).

## Deploy it

```sh
eider build -o notes                                  # an optimized program for this machine
eider build --target x86_64-linux-musl -o notes       # one that runs on any x86-64 Linux, also in an empty container
```

The second form needs a few packages: [Static executables](../tooling/cross.md). Copy the file to the server and start it. In a
container, listen on every address: `NOTES_HOST=0.0.0.0`. Point the health checks at `/healthz` and `/readyz`, and let the
platform stop it with SIGTERM.

**HTTPS.** The server speaks plain HTTP, so keep it on a private network behind a proxy that handles TLS. It can also serve TLS
1.3 itself:

```eider,ignore
import http.secure

    let tls = secure.server_from_files(String.from("chain.pem"), String.from("key.pem")).unwrap()
    let stats = service.run(addr, app(), service.options().with_tls(tls.acceptor())).unwrap()
```

The TLS library, eider-tls, has had no outside review.

## OpenAPI or JSON-RPC instead?

| You want | Take |
|---|---|
| a few routes, web pages, files, WebSockets, full control | eider-http, as above |
| a REST API with a description that others generate clients from | [eider-openapi](https://github.com/eider-lang/eider-openapi): one value gives the route, the checks and `/openapi.json`, so the description can't drift from the code. It has no schemas for fractional numbers or recursive types |
| functions that other programs call, with typed parameters | [eider-rpc](https://github.com/eider-lang/eider-rpc): you write a trait, and it is served over JSON-RPC, gRPC or Connect |

Both run on eider-http, so tests, middleware and deployment stay the same. Each has a step-by-step guide:
[OpenAPI](https://github.com/eider-lang/eider-openapi/blob/main/docs/guide.md),
[JSON-RPC](https://github.com/eider-lang/eider-rpc/blob/main/docs/guide.md).

## Common errors

| Message | Cause, and what to do |
|---|---|
| `cannot bind 127.0.0.1:8080: Address already in use` | Another program has the port, often an earlier start of your own. Stop it, or choose another port |
| `a Ref can't be sent to another thread`, at the start | A handler uses a `Ref`, but requests run on several threads. Use a `sync.Lock`, as [above](#describe-the-data) |
| `expected http.Response, found Result[...]` (E0401) | The route needs a handler that can't fail. Wrap yours: `middleware.errors(\|q\| create(store, q))` |
| `doesn't implement trait serialization.Deserialize` (E0601) | Put `@[derive(Serialize, Deserialize)]` before the type |
| `requires capability net` (E0201) | A server needs `uses io, net, clock, threads, fs` on `main` |

And the answers that a client may get:

| Answer | Cause, and what to do |
|---|---|
| 400 `the body is not valid JSON` | A mistake in the JSON; `detail` has the line and column |
| 415 `the Content-Type is not supported` | The request needs the header `Content-Type: application/json`. `curl -d` sends another one unless you say so |
| 422 `the request is not valid` | The JSON is fine, but not what your type asks for. `errors` lists each field |
| 404 or 405 | No route has this path, or it has the path but not the method |
| 429 | The client sent more than the [rate limit](#what-servicerun-gives-you) allows |
| 500 | The handler stopped with a runtime error. The message is in the service's output |

## Next

- [Use a database](databases.md): the notes above are gone when the program stops.
- [Logs, metrics and traces](observability.md)
- [The Eider Shop](https://github.com/eider-lang/eider-example-shopping-service), a complete service to read
- [Choose a library](libraries.md)
