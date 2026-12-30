# Logs, metrics and traces

When a service is slow or fails, you want to see why without starting a debugger on it. This page sets up the three things that
tell you, for a service built with [eider-http](services.md):

| | Answers | From |
|---|---|---|
| **Metrics** | Is something wrong, and since when? How many requests, how slow, how many errors | [http](https://github.com/eider-lang/eider-http), at `/metrics` |
| **Traces** | Where did the time of this request go, across all services? | [tracing](https://github.com/eider-lang/eider-tracing) |
| **Logs** | What exactly happened? | [logging](https://github.com/eider-lang/eider-logging) |

You go from one to the next: a metric shows more errors since 14:00, the traces show that the failing requests all wait for one
call, and the log lines of such a trace say why. For that they share an id, the trace id.

Start with metrics and logs: `service.run` gives you both without any code. Add traces when a request goes through more than one
service, or when you can't tell which step is slow.

## Look at the metrics

```text
$ curl localhost:8080/metrics
http_requests_total{method="GET",route="/notes/:id",code="200"} 1
http_requests_total{method="GET",route="/notes/:id",code="404"} 1
http_request_duration_seconds_bucket{route="/notes",le="0.005"} 2
...
```

Prometheus reads this format. Requests are counted by the route's pattern, `/notes/:id`, and not by each address, so the list
stays short.

> **Warning:** `/metrics` is served on the same port as your routes. If the service is open to the internet, let your proxy refuse
> that path.

Add numbers of your own, such as orders taken:

```eider,ignore
import std.atomic
import http.metrics

    let orders = atomic.new(0)          // count with orders.add(1, atomic.Relaxed)
    let opts = service.options()
    opts.metrics.add_source(|| metrics.counter_text("orders_total", "Orders taken.", orders.load(atomic.Relaxed)))
```

## Write logs

```sh
eider add logging
```

```eider,ignore
import logging

fn main() uses io, clock {
    let lg = logging.new(logging.Info).with(logging.fields().text("service", String.from("kv")))
    lg.info("listening", logging.fields().text("addr", String.from(":8080")).int("workers", 4))
    lg.debug("below the minimum level, so not written", logging.fields())
}
```

```json
{"time":"2026-12-28T22:52:53.517Z","level":"info","msg":"listening","service":"kv","addr":":8080","workers":4}
```

Each record is one line of JSON on standard error, so a log collector can search the fields without guessing. Keep the message the
same every time and put what varies into fields: you can then find all records of one kind.

`with` adds fields to every record of a logger. The levels are `Debug`, `Info`, `Warn` and `Error`; `Off` silences a logger. In a
test, `logging.to_memory` keeps the records in a list that you can check.

## Put it all together

This service logs, counts and traces, and sends the traces to an OpenTelemetry collector on the same machine:

```sh
eider add http
eider add logging
eider add tracing
```

```eider,ignore
import std.net
import std.service as signals
import std.task
import std.time
import http
import http.router
import http.server
import http.service
import http.testing
import logging
import tracing
import tracing.httpmw
import tracing.logs
import tracing.otlp

fn show(tr: tracing.Tracer, lg: logging.Logger, q: http.Request) -> http.Response uses io, clock {
    let load = tr.start("load order", httpmw.context(q))
    let log = logs.with_span(lg, load)
    log.info("order loaded", logging.fields().int("items", 3))
    load.end()
    http.text(200, "an order\n")
}

fn app(tr: tracing.Tracer, lg: logging.Logger) -> router.Router uses io, clock {
    let mut r = router.new()
    r.get("/orders/:id", |q| show(tr, lg, q))
    r
}

fn main() uses io, net, clock, threads, fs {
    let lg = logging.new(logging.Info).with(logging.fields().text("service", String.from("orders")))

    // finished spans wait in a buffer; a task sends them to the collector every 5 seconds
    let spans = tracing.buffer(2048)
    let tr = tracing.tracer(spans.exporter()).with_sampler(tracing.parent_based(tracing.ratio(0.1)))
    let collector = otlp.endpoint(net.ipv4(127, 0, 0, 1, 4318)).with_service("orders")
    let stop_sending = task.root()
    let sender = spawn(|| -> i64 { otlp.run(spans, collector, time.seconds(5), stop_sending).sent })

    // what service.run does, with the tracing layer around it
    let opts = service.options().with_logger(lg)
    let srv = server.listen(net.ipv4(127, 0, 0, 1, 8080), opts.server).unwrap()
    let stop = task.root()
    let watcher = signals.cancel_on_term(stop).unwrap()
    let handler = httpmw.wrap(tr, service.handler(app(tr, lg), opts))
    let stats = service.serve(srv, handler, opts, stop).unwrap()

    stop_sending.cancel() // sends what is left in the buffer
    let sent = sender.join()
}
```

A **span** is a named piece of work with a start and an end; a trace is all the spans of one request. `httpmw.wrap` makes a span
for each request, and continues the trace of the caller if the request carries one. Your code starts its own spans under it, and
ends each one with `end()`. A span that is never ended is never sent.

One request writes two log lines and two spans, and all four have the same trace id:

```json
{"time":"2026-12-30T02:34:30.842Z","level":"info","msg":"order loaded","service":"orders","trace_id":"0af7651916cd43dd8448eb211c80319c","span_id":"55232f140f9dcb03","trace_flags":"01","items":3}
{"time":"2026-12-30T02:34:30.842Z","level":"info","msg":"request","service":"orders","id":"2ce84e9f81b31f55-1","peer":"127.0.0.1:34842","trace_id":"0af7651916cd43dd8448eb211c80319c","method":"GET","path":"/orders/7","status":200,"bytes":9,"duration_us":222}
```

Without a collector, use `tracing.tracer(jsonl.stdout())` (`import tracing.jsonl`) while you develop. It prints each finished span
as a line.

### Follow a request into the next service

The next service can only continue the trace if you tell it the id. Send the request through tracing's client, which adds the
header and makes a span for the call: `poolmw.get(span, web, url)` (`import tracing.poolmw`) for http's pooled client. [The
reference](https://github.com/eider-lang/eider-tracing/blob/main/docs/reference.md#http) has the others, also for JSON-RPC and
gRPC.

### Keep the amount of data small

`tracing.ratio(0.1)` keeps one trace in ten. `parent_based` follows the caller's decision, so a trace is kept whole or not at all.
While you develop, use `tracing.always_on()`. Requests to `/healthz` and `/metrics` get spans and log lines too.

If the collector is down, spans wait in the buffer, here up to 2048, and then new ones are dropped. Your service goes on.

## Never log these

Logs are copied, kept for a long time and read by many people.

- **Passwords, tokens, keys, cookies and `Authorization` headers.** [eider-auth](https://github.com/eider-lang/eider-auth) keeps
  them in a type that prints as `<secret>`.
- **Whole requests or answers.** Log the id of the order, not the order.
- **Personal data** such as names, email addresses and card numbers. Log your own id for the person.

> **Warning:** The access log and the spans contain the query string of each request. Don't accept secrets there: `?token=abc`
> ends up in both. Send them in a header or in the body.

What goes into a span's attributes follows the same rules. Client addresses are logged as well, and may count as personal data
where you are.

## Common errors

| What you see | Cause, and what to do |
|---|---|
| `requires capability clock` (E0201) | A log line has the time in it, so logging needs `uses io, clock` |
| No log lines appear | Their level is below the logger's: `logging.new(logging.Info)` leaves out `debug`. Logs are on standard error, so `> file` doesn't catch them; `2> file` does |
| No traces arrive | Check that `end()` is called on each span, and that the collector listens for OTLP over HTTP on port 4318. With `ratio(0.1)`, nine traces in ten are left out on purpose: try `always_on()` |
| The last traces are missing | The program ended before the buffer was sent. Cancel the sender's token and `join` it, as above |
| The trace stops at the next service | The call didn't carry the id: [use tracing's client](#follow-a-request-into-the-next-service) |

## Next

- [Profiler](../tooling/profiler.md): which function takes the time
- [Debugging](debugging.md)
- The references of [logging](https://github.com/eider-lang/eider-logging/blob/main/docs/reference.md) and
  [tracing](https://github.com/eider-lang/eider-tracing/blob/main/docs/reference.md)
