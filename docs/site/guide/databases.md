# Use a database

Keep your program's data after it stops. Eider has a client for PostgreSQL that gives you rows as your own types, a tool that
finds mistakes in your SQL before the program runs, and a small store that lives inside your program.

| You have | Take |
|---|---|
| a PostgreSQL server, or several programs that share the data | [postgres](https://github.com/eider-lang/eider-postgres) |
| the same, and more than a few queries | postgres with [sql](https://github.com/eider-lang/eider-sql), which checks the queries against your schema |
| one program on one machine, and no wish to run a server | [kv](https://github.com/eider-lang/eider-kv), an embedded key-value store |

> **Note:** All three are alpha. kv has been tested on Linux only, and it detects damaged data but doesn't repair it: keep
> backups.

## Connect to PostgreSQL

```sh
eider add postgres
```

There is no C library to install. A program connects through a pool, a set of open connections that its tasks take turns with. It
opens at most 10 unless you ask for another number, and replaces those that died.

```eider,ignore
import std.time
import postgres
import postgres.client
import postgres.pool
import postgres.typed

@[derive(Serialize, Deserialize)]
type User = { id: i64, email: String, name: Option[String] }

fn find(db: pool.Pool, email: String) -> Result[Option[User], postgres.Error] uses net, io, clock, fs {
    let dl = time.after_ms(2000)
    pool.with(db, dl, |inout c| typed.query_opt[User](inout c, "SELECT id, email, name FROM users WHERE email = $1", List[postgres.Text(email)], dl))
}

fn open() -> Result[pool.Pool, postgres.Error] uses net, io, clock, fs {
    let cfg = postgres.parse_url("postgres://eider:secret@127.0.0.1/eiderdb")?
    pool.new(cfg, pool.pool_config(), time.after_ms(5000))
}

fn main() uses net, io, clock, fs {
    let db = match open() {
        Ok(p) => p
        Err(e) => { print(postgres.error_text(e)); return }
    }
    match find(db, String.from("ada@example.org")) {
        Ok(Some(u)) => print("{u.id} {u.email}")
        Ok(None) => print("no such user")
        Err(e) => print(postgres.error_text(e))
    }
    pool.close(db)
}
```

It needs a table:

```sql
CREATE TABLE users (id bigint PRIMARY KEY, email text NOT NULL, name text);
```

When the server isn't there, you see `postgres: cannot connect to 127.0.0.1:5432: Connection refused`.

> **Warning:** By default the client uses TLS if the server offers it, but doesn't check who the server is, and goes on without
> encryption if it doesn't. That is fine on one machine. Across a network, end the URL with `?sslmode=verify-full`.

Every call takes a deadline, the moment after which it gives up. A slow query is then canceled on the server too, and can't hold
up your program.

## Read rows into your types

| Function | Gives |
|---|---|
| `typed.query[T]` | all rows, as a `List[T]` |
| `typed.query_opt[T]` | one row, or `None` |
| `typed.query_one[T]` | one row; it is an error if there is none |
| `typed.exec_with` | changes data, with a record's fields as `$1`, `$2`, ... |

Columns are matched to fields by name. A column that can be `NULL` needs an `Option` field. A column that doesn't fit is an error,
never a wrong value.

## Keep SQL injection out

Never put a value into the text of a query with `"{...}"`. Write `$1`, `$2` and pass the values next to it, as above. They travel
to the server apart from the SQL, so whatever a user typed stays a value. Eider doesn't stop you from building the text yourself,
so this is a rule to keep.

When the query itself has to vary, such as a search form with a choice of columns, build it with `sql.build` from the sql package.
It passes every value as a parameter, and checks and quotes every name:

```eider,ignore
let columns = build.names(List["id", "email"])
let q = build.select(String.from("users"), columns.copy())
    .where_eq(String.from("name"), postgres.Text(String.from("x' OR '1'='1")))
    .order_by_allowed(String.from("email"), build.Desc, columns)
    .limit(10)
    .build()
```

```text
SELECT "id", "email" FROM "users" WHERE "name" = $1 ORDER BY "email" DESC LIMIT $2
[Text("x' OR '1'='1"), Int(10)]
```

`order_by_allowed` refuses a column that isn't in your list.

## Change several things together

In a transaction either everything happens or nothing does. It is saved when your function returns `Ok`, and undone when it
returns an error or stops with a trap:

```eider,ignore
fn rename(db: pool.Pool, id: i64, name: String) -> Result[u64, postgres.Error] uses net, io, clock, fs {
    let dl = time.after_ms(2000)
    pool.with(db, dl, |inout c| client.transaction(inout c, dl, |inout t| -> Result[u64, postgres.Error] {
        let changed = t.exec("UPDATE users SET name = $2 WHERE id = $1", List[postgres.Int(id), postgres.Text(name)], dl)?
        t.exec("INSERT INTO renames (user_id) VALUES ($1)", List[postgres.Int(id)], dl)?
        Ok(changed)
    }))
}
```

Use `t` for every query in there. To tell a duplicate from other errors, ask `e.is_state("23505")`: errors carry PostgreSQL's own
codes.

## Find mistakes before the program runs

A query is text, so a misspelled column normally shows up when a user hits it. The sql package reads your migrations and checks
each query against them, without a database. Put the schema in `migrations/001_users.sql` and the queries in `queries/users.sql`:

```sql
-- name: GetUser :one
SELECT id, email, name FROM users WHERE id = :id;
```

```sh
eider add sql
```

```eider,ignore
import postgres
import postgres.client
import postgres.typed
import std.serialization
import std.time
import sql.compiletime as sqlc
import users = comptime sqlc.typed_module(
    List[embed("migrations/001_users.sql")],
    List[embed("queries/users.sql")])

fn email_of(inout c: client.Conn, id: i64, dl: time.Deadline) -> Result[String, postgres.Error] uses net, io, clock {
    let u = users.get_user(inout c, id, dl)?      // id: i64, email: String, name: Option[String]
    Ok(u.email)
}
```

Each query is now a function with typed parameters and a typed result, and a mistake fails the build:

```text
column "emial" does not exist; did you mean "email"? (in GetUser)
```

If the build only says that `users.get_user` is unknown, a query is wrong. The `eider-sql` program shows the full message with
`eider-sql check`. It also writes these modules to files and applies your migrations with `eider-sql migrate`; [its
README](https://github.com/eider-lang/eider-sql#get-started) says how to build it.

The checker doesn't know subqueries, `WITH`, `UNION` or window functions. It refuses them, and you write those with
`postgres.typed`.

## Store data without a server

```sh
eider add kv
```

kv keeps keys and values, both bytes, in a directory. Keys are in order, so you can list all that start with `visits/`.

```eider,ignore
import std.bytes
import kv

/// Adds one to the counter `page` and returns the new count.
fn visit(st: kv.Store, page: String) -> Result[u64, kv.Error] uses fs, io, clock {
    while true {
        let mut t = st.begin()?
        let n = match t.get("visits/{page}".bytes())? {
            Some(item) => bytes.parse_u64(item.value).unwrap_or(0) + 1
            None => 1
        }
        t.put("visits/{page}".bytes(), bytes.from_u64(n))?
        match t.commit() {
            Ok(_) => return Ok(n)
            Err(kv.Conflict(_, _)) => {} // somebody else counted meanwhile: once more
            Err(e) => return Err(e)
        }
    }
    Ok(0)
}

fn show(dir: List[u8]) -> Result[(), kv.Error] uses fs, io, clock {
    let st = kv.open(dir, kv.options())?
    print(visit(st, String.from("home"))?)
    print(visit(st, String.from("home"))?)
    for item in st.scan(kv.prefix("visits/".bytes()))? {
        print("{String.from_bytes(item.key).unwrap()} {String.from_bytes(item.value).unwrap()}")
    }
    st.close()?
    Ok(())
}
```

```text
1
2
visits/home 2
```

A transaction doesn't lock anything. If another task changed what you read, `commit` returns `Conflict` and you try again, as
here. By default a write is on the disk before the call returns. Only one process can open the store.

## Test it

- **kv**: open a store in a new directory under `env.temp_dir()`, and remove it afterwards.
- **PostgreSQL**: use a real server with a database for tests. Give its URL in an environment variable and [skip the
  test](testing.md) when it isn't set, so that the other tests run everywhere.
- **sql**: the checks need no database, so they work on every machine and in CI.

## Common errors

| Message | Cause, and what to do |
|---|---|
| `cannot connect to 127.0.0.1:5432: Connection refused` | No server listens there. Is it running, and is the port right? |
| `cannot resolve db.example: Name or service not known` | The host name in the URL is wrong, or can't be looked up from this machine |
| `the URL must start with postgres:// or postgresql://` | It is the URL of something else, or the variable that holds it is empty |
| `sslmode must be disable, prefer, require, verify-ca or verify-full` | A misspelled `sslmode` at the end of the URL |
| `requires capability fs` (E0201) | The pool needs `uses net, io, clock, fs` |
| `expected postgres.Value, found i32` (E0401) | Wrap the parameters: `List[postgres.Int(5), postgres.Text(name)]` |
| ``comptime evaluation of `users` failed`` (E0807) | A query in the `.sql` file has a mistake, which the rest of the message names. `eider-sql check` shows [all of them](#find-mistakes-before-the-program-runs) |
| `kv: the store is open elsewhere` | Another process has the store open, or this one opened it twice. Open it once, and pass the store on |

## Next

- [Build a web service](services.md)
- [The guide to postgres](https://github.com/eider-lang/eider-postgres/blob/main/docs/postgres.md) and [to
  sql](https://github.com/eider-lang/eider-sql/blob/main/docs/sql.md)
- [What kv guarantees, and what not](https://github.com/eider-lang/eider-kv/blob/main/docs/reference.md#what-is-guaranteed)
