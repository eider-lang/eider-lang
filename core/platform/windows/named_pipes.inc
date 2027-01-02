/* Named pipes as sockets of a family of their own (std/net's `named_pipe`): part of eider_core.c after win32.inc, which sends the socket calls, reads, writes
   and questions of readiness for a K_NPIPE here. Contract: core/ABI.md "Windows".

   The system can't wait for a pipe together with sockets. So a read of no bytes is left under way, which ends when there is something to
   read, and a write goes out from a copy. When one of them ends, or a client comes, the pollers that watch the pipe are woken. */

enum { NP_NEW, NP_BOUND, NP_LISTENING, NP_CONNECTING, NP_OPEN, NP_FAILED };
#define NP_BUF 65536 /* of the system for each direction, and the most that one write takes */

typedef struct {
  OVERLAPPED o;
  struct w32_np *p;
} np_op;
struct w32_np {
  atomic_int refs; /* the file, and each operation that is under way */
  w32_file *f;     /* only compared with what pollers watch: the file may be gone */
  SRWLOCK mu;      /* all below */
  CONDITION_VARIABLE cv;
  HANDLE h;        /* the connection, or the instance that waits for the next client */
  int state, err;  /* err: why there is no connection, or no next instance */
  int come;        /* listening: a client is there */
  int gone;        /* closed here */
  int quiet;       /* an operation that ends at once does not report it a second time */
  np_op in, out, client;
  int in_on, out_on, out_err;
  char *buf;       /* of the write */
  HANDLE ev;       /* of a read that is waited for */
  w32_np_addr at;
};
static atomic_int np_writing; /* writes under way, for the end of the program */

static void np_unref(struct w32_np *p) {
  if (atomic_fetch_sub(&p->refs, 1) != 1) return;
  if (p->h != INVALID_HANDLE_VALUE) CloseHandle(p->h);
  if (p->ev) CloseHandle(p->ev);
  free(p->buf);
  free(p);
}

/* Something happened: whoever waits for the pipe looks again. Not under p->mu (the pollers' lock comes first). */
static void np_wake(struct w32_np *p) {
  WakeAllConditionVariable(&p->cv);
  pthread_mutex_lock(&w32_pl_mu);
  for (struct w32_poller *q = w32_pollers; q; q = q->link)
    for (size_t i = 0; i < q->n; i++)
      if (q->r[i].f == p->f) {
        w32_poke(q);
        break;
      }
  pthread_mutex_unlock(&w32_pl_mu);
}

/* An operation ended, on a thread of the system. */
static void CALLBACK np_done(DWORD e, DWORD n, OVERLAPPED *o) {
  (void)n;
  np_op *op = (np_op *)o;
  struct w32_np *p = op->p;
  AcquireSRWLockExclusive(&p->mu);
  if (op == &p->in) p->in_on = 0;
  if (op == &p->client) p->come = 1; /* or it came and went: then its connection is at its end */
  if (op == &p->out) {
    p->out_on = 0;
    if (e) p->out_err = EPIPE;
    atomic_fetch_sub(&np_writing, 1);
  }
  int gone = p->gone;
  ReleaseSRWLockExclusive(&p->mu);
  if (!gone) np_wake(p);
  np_unref(p);
}

/* After the system started op: whether it is over already (1), goes on (0), or failed (-1, GetLastError). */
static int np_begun(struct w32_np *p, BOOL ok) {
  if (ok && p->quiet) {
    np_unref(p);
    return 1;
  }
  if (ok || GetLastError() == ERROR_IO_PENDING) return 0;
  DWORD e = GetLastError();
  np_unref(p);
  SetLastError(e);
  return -1;
}
static OVERLAPPED *np_op_new(struct w32_np *p, np_op *op) {
  memset(&op->o, 0, sizeof op->o);
  op->p = p;
  atomic_fetch_add(&p->refs, 1);
  return &op->o;
}

/* p gets the handle h: operations on it report to np_done. */
static int np_take(struct w32_np *p, HANDLE h) {
  if (!BindIoCompletionCallback(h, np_done, 0)) {
    int r = w32_err();
    CloseHandle(h);
    return r;
  }
  p->quiet = SetFileCompletionNotificationModes(h, FILE_SKIP_COMPLETION_PORT_ON_SUCCESS) != 0;
  p->h = h;
  return 0;
}

static int np_wide(const w32_np_addr *a, wchar_t *w, size_t n) {
  return swprintf(w, n, L"\\\\.\\pipe\\") > 0 && MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, a->name, -1, w + 9, (int)n - 9) > 0;
}

/* The pipe's next instance, for one client. Only the current user, the administrators and the system may connect, and only from this
   machine. The first one fails when another program has the name, so nobody else's pipe is taken for ours. */
static int np_instance(struct w32_np *p, int first) {
  wchar_t w[160];
  if (!np_wide(&p->at, w, 160)) { errno = EINVAL; return -1; }
  SECURITY_ATTRIBUTES sa = {sizeof sa, w32_private_sd(0), FALSE};
  if (!sa.lpSecurityDescriptor) { errno = EACCES; return -1; }
  HANDLE h = CreateNamedPipeW(w, PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | (first ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0),
                              PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, PIPE_UNLIMITED_INSTANCES, NP_BUF, NP_BUF, 0, &sa);
  DWORD e = GetLastError();
  LocalFree(sa.lpSecurityDescriptor);
  if (h == INVALID_HANDLE_VALUE) {
    SetLastError(e);
    w32_err();
    if (first && (e == ERROR_ACCESS_DENIED || e == ERROR_PIPE_BUSY)) errno = EADDRINUSE;
    return -1;
  }
  return np_take(p, h);
}

/* Under the lock: waits for a client of the instance. */
static void np_expect(struct w32_np *p) {
  int r = np_begun(p, ConnectNamedPipe(p->h, np_op_new(p, &p->client)));
  if (r) p->come = 1; /* there already, or gone again */
}

static int np_file(int fl, int state, const w32_np_addr *at, w32_file **pf) {
  struct w32_np *p = calloc(1, sizeof *p);
  w32_file *f = p ? w32_new(K_NPIPE, INVALID_HANDLE_VALUE, INVALID_SOCKET, O_RDWR | fl) : NULL;
  if (!f) {
    free(p);
    errno = ENOMEM;
    return -1;
  }
  atomic_init(&p->refs, 1);
  InitializeSRWLock(&p->mu);
  InitializeConditionVariable(&p->cv);
  p->h = INVALID_HANDLE_VALUE;
  p->state = state;
  p->f = f;
  if (at) p->at = *at;
  f->np = p;
  f->stype = SOCK_STREAM;
  *pf = f;
  return 0;
}

static int np_socket(int type) {
  w32_file *f;
  if (type != SOCK_STREAM) { errno = EPROTONOSUPPORT; return -1; }
  return np_file(0, NP_NEW, NULL, &f) == 0 ? w32_put(f, 0) : -1;
}

/* The last descriptor is closed. What was written still goes out, as with a socket: the last operation closes the handle then. */
static void np_free(w32_file *f) {
  struct w32_np *p = f->np;
  AcquireSRWLockExclusive(&p->mu);
  p->gone = 1;
  if (p->in_on) CancelIoEx(p->h, &p->in.o);
  if (p->state == NP_LISTENING) CancelIoEx(p->h, &p->client.o);
  ReleaseSRWLockExclusive(&p->mu);
  np_unref(p);
}

static int np_bind(struct w32_np *p, const w32_np_addr *a) {
  if (p->state != NP_NEW) { errno = EINVAL; return -1; }
  p->at = *a;
  if (np_instance(p, 1) != 0) return -1;
  p->state = NP_BOUND;
  return 0;
}
static int np_listen(struct w32_np *p) {
  if (p->state == NP_LISTENING) return 0;
  if (p->state != NP_BOUND) { errno = EINVAL; return -1; }
  p->state = NP_LISTENING;
  np_expect(p);
  return 0;
}

static int np_accept(w32_file *f) {
  struct w32_np *p = f->np;
  if (p->state != NP_LISTENING) { errno = EINVAL; return -1; }
  if (p->h == INVALID_HANDLE_VALUE) { /* there was no next instance: try again */
    if (np_instance(p, 0) != 0) return -1;
    p->come = 0;
    np_expect(p);
  }
  while (!p->come) {
    if (f->fl & O_NONBLOCK) { errno = EAGAIN; return -1; }
    SleepConditionVariableSRW(&p->cv, &p->mu, INFINITE, 0);
  }
  w32_file *c;
  if (np_file(0, NP_OPEN, NULL, &c) != 0) return -1;
  c->np->h = p->h;
  c->np->quiet = p->quiet;
  p->h = INVALID_HANDLE_VALUE;
  p->come = 0;
  if (np_instance(p, 0) == 0) np_expect(p);
  else p->come = 1; /* the next accept says why */
  return w32_put(c, 0);
}

/* One try to connect: 0, or -1 with errno (EAGAIN: every instance has a client). */
static int np_open(struct w32_np *p, const wchar_t *w) {
  /* the server may learn who we are, and can't act as us */
  HANDLE h = CreateFileW(w, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, NULL);
  if (h == INVALID_HANDLE_VALUE) return w32_err();
  return np_take(p, h);
}
/* Until an instance is free, for a connect that does not wait. */
static DWORD WINAPI np_connector(void *x) {
  struct w32_np *p = x;
  wchar_t w[160];
  int done = 0;
  if (!np_wide(&p->at, w, 160)) w[0] = 0;
  while (!done) {
    WaitNamedPipeW(w, 100);
    AcquireSRWLockExclusive(&p->mu);
    done = p->gone;
    if (!done) {
      int r = np_open(p, w);
      if (r == 0 || errno != EAGAIN) {
        done = 1;
        p->err = r == 0 ? 0 : errno;
        p->state = r == 0 ? NP_OPEN : NP_FAILED;
      }
    }
    ReleaseSRWLockExclusive(&p->mu);
  }
  np_wake(p);
  np_unref(p);
  return 0;
}
static int np_connect(w32_file *f, const w32_np_addr *a) {
  struct w32_np *p = f->np;
  wchar_t w[160];
  if (p->state != NP_NEW) { errno = p->state == NP_CONNECTING ? EALREADY : EISCONN; return -1; }
  if (!np_wide(a, w, 160)) { errno = EINVAL; return -1; }
  int r;
  while ((r = np_open(p, w)) != 0 && errno == EAGAIN && !(f->fl & O_NONBLOCK)) WaitNamedPipeW(w, NMPWAIT_WAIT_FOREVER);
  if (r == 0) {
    p->state = NP_OPEN;
    return 0;
  }
  if (errno != EAGAIN) return -1;
  p->at = *a;
  p->state = NP_CONNECTING;
  atomic_fetch_add(&p->refs, 1);
  if (QueueUserWorkItem(np_connector, p, WT_EXECUTELONGFUNCTION)) {
    errno = EINPROGRESS;
    return -1;
  }
  np_unref(p);
  p->state = NP_NEW;
  return w32_err();
}

/* Under the lock: how many bytes can be read now, or -1 at the end of the stream. */
static int64_t np_avail(struct w32_np *p) {
  DWORD n = 0;
  return PeekNamedPipe(p->h, NULL, 0, NULL, &n, NULL) ? (int64_t)n : -1;
}
/* Under the lock: np_done hears when there is something to read. */
static void np_watch(struct w32_np *p) {
  static char none;
  if (p->in_on) return;
  p->in_on = np_begun(p, ReadFile(p->h, &none, 0, NULL, np_op_new(p, &p->in))) == 0;
}

static ssize_t np_read(w32_file *f, void *b, size_t n, int peek) {
  struct w32_np *p = f->np;
  if (p->state != NP_OPEN) { errno = ENOTCONN; return -1; }
  if (n == 0) return 0;
  for (;;) {
    int64_t k = np_avail(p);
    if (k < 0) return 0;
    if (k > 0) {
      DWORD want = (DWORD)((uint64_t)k < n ? (uint64_t)k : n), got = 0;
      if (peek) return PeekNamedPipe(p->h, b, want, &got, NULL, NULL) ? (ssize_t)got : 0;
      OVERLAPPED o;
      memset(&o, 0, sizeof o);
      if (!p->ev && !(p->ev = CreateEventW(NULL, TRUE, FALSE, NULL))) return w32_err();
      o.hEvent = (HANDLE)((ULONG_PTR)p->ev | 1); /* (the bit: nothing for np_done) */
      int ok = ReadFile(p->h, b, want, NULL, &o) || GetLastError() == ERROR_IO_PENDING;
      ok = ok && GetOverlappedResult(p->h, &o, &got, TRUE); /* (the bytes are there) */
      DWORD e = ok ? 0 : GetLastError();
      if (ok && got == 0) continue; /* a write of nothing */
      return ok || e == ERROR_MORE_DATA ? (ssize_t)got : e == ERROR_BROKEN_PIPE ? 0 : w32_err();
    }
    np_watch(p);
    if (f->fl & O_NONBLOCK) {
      errno = EAGAIN;
      return -1;
    }
    if (p->in_on) SleepConditionVariableSRW(&p->cv, &p->mu, INFINITE, 0);
  }
}

/* The end of the program waits a moment for what was written and is still on its way. */
static void np_finish(void) {
  for (int i = 0; i < 2000 && atomic_load(&np_writing) > 0; i++) Sleep(1);
}
static pthread_once_t np_once = PTHREAD_ONCE_INIT;
static void np_at_exit(void) { atexit(np_finish); }

static ssize_t np_write(w32_file *f, const void *b, size_t n) {
  struct w32_np *p = f->np;
  if (p->state != NP_OPEN) { errno = ENOTCONN; return -1; }
  while (p->out_on) {
    if (f->fl & O_NONBLOCK) { errno = EAGAIN; return -1; }
    SleepConditionVariableSRW(&p->cv, &p->mu, INFINITE, 0);
  }
  if (p->out_err) { errno = p->out_err; return -1; }
  if (n == 0) return 0;
  if (!p->buf && !(p->buf = malloc(NP_BUF))) { errno = ENOMEM; return -1; }
  if (n > NP_BUF) n = NP_BUF;
  memcpy(p->buf, b, n);
  pthread_once(&np_once, np_at_exit);
  atomic_fetch_add(&np_writing, 1);
  int r = np_begun(p, WriteFile(p->h, p->buf, (DWORD)n, NULL, np_op_new(p, &p->out)));
  if (r == 0) p->out_on = 1;
  else atomic_fetch_sub(&np_writing, 1);
  return r < 0 ? w32_err() : (ssize_t)n;
}

/* POLL* flags now. Where nothing is ready, np_done is told to report it. */
static short np_ready(struct w32_np *p, short ev) {
  short r = 0;
  AcquireSRWLockExclusive(&p->mu);
  if (p->state == NP_LISTENING) {
    if (p->come) r = ev & POLLIN;
  } else if (p->state == NP_FAILED) {
    r = (short)(POLLERR | (ev & (POLLIN | POLLOUT)));
  } else if (p->state == NP_OPEN) {
    int64_t k = np_avail(p);
    if (k == 0) {
      np_watch(p);
      if (!p->in_on) k = np_avail(p); /* something came, or the other side went, in between */
    }
    if (k != 0) r |= ev & POLLIN;
    if (k < 0) r |= POLLHUP;
    if (!p->out_on) r |= ev & POLLOUT;
    if (p->out_err) r |= POLLERR;
  }
  ReleaseSRWLockExclusive(&p->mu);
  return r;
}

/* The socket calls for a K_NPIPE. `a`: the address of bind and connect; of name, where it goes. */
static ssize_t np_call(w32_file *f, int op, void *b, size_t n) {
  struct w32_np *p = f->np;
  ssize_t r = 0;
  AcquireSRWLockExclusive(&p->mu);
  switch (op) {
  case NP_BIND: case NP_CONNECT:
    if (((w32_np_addr *)b)->family != AF_W32_NPIPE) { errno = EAFNOSUPPORT; r = -1; }
    else r = op == NP_BIND ? np_bind(p, b) : np_connect(f, b);
    break;
  case NP_LISTEN: r = np_listen(p); break;
  case NP_ACCEPT: r = np_accept(f); break;
  case NP_READ: r = np_read(f, b, n, 0); break;
  case NP_PEEK: r = np_read(f, b, n, 1); break;
  case NP_WRITE: r = np_write(f, b, n); break;
  case NP_NAME: *(w32_np_addr *)b = p->at; ((w32_np_addr *)b)->family = AF_W32_NPIPE; break;
  case NP_ERROR: r = p->err; p->err = 0; break;
  }
  ReleaseSRWLockExclusive(&p->mu);
  if (r < 0 && errno == EAGAIN) w32_rearm(f, op == NP_WRITE ? 2 : 1);
  return r;
}
