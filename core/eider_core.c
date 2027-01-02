// eider_core: the only hand-written C under Eider. Contract: core/ABI.md.
//
// Rules: no logic lives here. Each function is one OS operation with errors returned as
// -errno. Pointers never cross into Eider: data moves through two byte buffers. Eider fills
// `in` a byte at a time (arguments NUL-separated), calls an op, then reads `out` a byte at a
// time. Parsing, paths, recursion and formatting are Eider (std/).
//
// Portability: C11 + POSIX.1-2008, no compiler extensions except where marked. Exercised on
// Linux (glibc, x86-64); written for macOS and the BSDs (argument access differs per OS, see
// ec_args). What only one system has is in platform/ (platform/README.md).
// On Windows platform/windows/win32.inc gives this file the POSIX calls it makes (ABI.md "Windows");
// what has no counterpart there (fork, signal masks) has a branch of its own here.

/* Feature macros: each system's own "everything" switch. On the BSDs the default environment
   already exposes POSIX plus the BSD calls the core needs (flock, kqueue, accept4,
   arc4random_buf); defining _POSIX_C_SOURCE there would hide them. */
#if defined(__linux__)
#define _GNU_SOURCE 1 /* pipe2, accept4, epoll, eventfd, getrandom, MSG_NOSIGNAL */
#define _FILE_OFFSET_BITS 64 /* 64-bit off_t on 32-bit Linux too */
#elif defined(__APPLE__)
#define _DARWIN_C_SOURCE 1
#elif defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__) || defined(__DragonFly__)
#define EC_BSD 1
#if defined(__NetBSD__)
#define _NETBSD_SOURCE 1
#endif
#else
#define _POSIX_C_SOURCE 200809L
#define _XOPEN_SOURCE 700 /* realpath (XSI) */
#endif

#if defined(_WIN32)
#include "platform/windows/win32.inc"
#include "platform/windows/named_pipes.inc"
#else
#include "platform/posix/headers.inc"
#endif
#if defined(__APPLE__)
#include <crt_externs.h>
#include <spawn.h> /* (posix_spawn) */
#include <mach-o/dyld.h>
#include <sys/clonefile.h>
#endif
#include "eider_core_ext.h"
#if defined(_WIN32)
#define EC_HAVE_FLOCK 1
#elif defined(__linux__) || defined(__APPLE__) || defined(EC_BSD)
#include <sys/file.h> /* flock: not POSIX, but on every system with a backend here */
#define EC_HAVE_FLOCK 1
#endif
#if defined(__linux__)
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <sys/ioctl.h>
#include <sys/random.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#define EC_EPOLL 1
#elif defined(__APPLE__) || defined(EC_BSD)
#include <sys/event.h>
#include <sys/ioctl.h>
#define EC_KQUEUE 1
#endif

/* LLVM IR and the C bootstrap both use the platform C symbol convention.
   Let Mach-O apply its underscore prefix to match their ec_* references. */
#define EC_SYM(n)
#define EC_FN(ret, name, params) ret name params EC_SYM(name); ret name params

/* Per-thread, so Eider threads (spawn) can do I/O independently. */
static _Thread_local unsigned char *in_p, *out_p;
static _Thread_local size_t in_len, in_cap, out_len, out_cap;

/* A thread's buffers are freed when it exits: the first allocation registers the thread with
   a pthread key whose destructor runs at thread exit (thread-local storage is still valid
   then). The main thread's buffers live until the process ends. */
static pthread_key_t buf_key;
static pthread_once_t buf_once = PTHREAD_ONCE_INIT;
static _Thread_local int buf_registered;

/* How far each buffer has been written since it was last wiped: the buffers can hold keys
   and plaintext (core/crypto), and wiping only the written part keeps that cheap. */
static _Thread_local size_t in_hw, out_hw;

/* Zero n bytes. memset through a volatile pointer, so the compiler can't drop it as a dead
   store before free (C11 has no memset_s everywhere). */
static void *(*const volatile memset_v)(void *, int, size_t) = memset;
static void wipe(unsigned char *p, size_t n) {
  if (p && n) memset_v(p, 0, n);
}

static size_t written(size_t len, size_t hw, size_t cap) {
  size_t n = (len > hw ? len : hw) + 1;
  return n < cap ? n : cap;
}

static void free_bufs(void *unused) {
  (void)unused;
  wipe(in_p, in_cap);
  wipe(out_p, out_cap);
  free(in_p);
  free(out_p);
  in_p = out_p = NULL;
  in_len = in_cap = out_len = out_cap = 0;
}

static void make_buf_key(void) {
  if (pthread_key_create(&buf_key, free_bufs) != 0) { fputs("eider_core: cannot create a thread key\n", stderr); exit(101); }
}

static void register_bufs(void) {
  if (buf_registered) return;
  pthread_once(&buf_once, make_buf_key);
  /* any non-NULL value makes the destructor run */
  if (pthread_setspecific(buf_key, &buf_registered) != 0) { fputs("eider_core: cannot register thread buffers\n", stderr); exit(101); }
  buf_registered = 1;
}

static void reserve(unsigned char **p, size_t *cap, size_t need) {
  if (need <= *cap) return;
  register_bufs();
  size_t n = *cap ? *cap : 256;
  while (n < need) {
    if (n > SIZE_MAX / 2) { fputs("eider_core: buffer too large\n", stderr); exit(101); }
    n *= 2;
  }
  /* not realloc: the old block is wiped before it is freed, so growing a buffer never
     leaves a copy of its contents in freed memory */
  unsigned char *q = malloc(n);
  if (!q) { fputs("eider_core: out of memory\n", stderr); exit(101); }
  if (*p) {
    memcpy(q, *p, *cap);
    wipe(*p, *cap);
    free(*p);
  }
  *p = q;
  *cap = n;
}

/* Internal invariants (docs/design/c-core-audit.md "Invariants"): checked in builds with -DEI_RT_CHECK_INVARIANTS. */
#ifdef EI_RT_CHECK_INVARIANTS
#define EI_INV(c) \
  do { \
    if (!(c)) { \
      fflush(stdout); \
      fprintf(stderr, "eider: internal invariant violated: %s (%s:%d)\n", #c, __FILE__, __LINE__); \
      abort(); \
    } \
  } while (0)
#else
#define EI_INV(c) ((void)0)
#endif

static void out_put(const void *d, size_t n) {
  reserve(&out_p, &out_cap, out_len + n + 1);
  if (n) memcpy(out_p + out_len, d, n);
  out_len += n;
  out_p[out_len] = 0;
  EI_INV(out_len <= out_cap); /* I4 */
  if (out_len > out_hw) out_hw = out_len;
}

/* in[k]: the k-th NUL-separated argument, or NULL past the last one. */
static const char *arg(int k) {
  reserve(&in_p, &in_cap, 1);
  in_p[in_len] = 0;
  size_t i = 0;
  for (; k > 0; k--) {
    while (i < in_len && in_p[i]) i++;
    if (i >= in_len) return NULL;
    i++;
  }
  EI_INV(i <= in_len); /* I4: the pointer is inside the input buffer, or on its terminator */
  return (const char *)in_p + i;
}

static int64_t fail(void) { return errno ? -(int64_t)errno : -EIO; }

/* Little-endian fields into out (the layouts in ABI.md). */
static void out_u32(uint32_t v) {
  unsigned char b[4];
  for (int i = 0; i < 4; i++) b[i] = (unsigned char)(v >> (8 * i));
  out_put(b, 4);
}

static void out_u64(uint64_t v) {
  unsigned char b[8];
  for (int i = 0; i < 8; i++) b[i] = (unsigned char)(v >> (8 * i));
  out_put(b, 8);
}

/* The whole of `in` as bytes (never NULL). */
static const unsigned char *in_bytes(void) {
  reserve(&in_p, &in_cap, 1);
  return in_p;
}

/* ---- signal numbers

   Eider uses one numbering on every system: the traditional numbers, which are also
   Linux's (HUP 1, INT 2, QUIT 3, ABRT 6, KILL 9, USR1 10, USR2 12, PIPE 13, ALRM 14, TERM 15,
   CHLD 17, CONT 18, STOP 19, TSTP 20, WINCH 28). Other systems translate here. */
static const int sig_map[][2] = {
  {1, SIGHUP}, {2, SIGINT}, {3, SIGQUIT}, {6, SIGABRT}, {9, SIGKILL}, {10, SIGUSR1},
  {12, SIGUSR2}, {13, SIGPIPE}, {14, SIGALRM}, {15, SIGTERM}, {17, SIGCHLD}, {18, SIGCONT},
  {19, SIGSTOP}, {20, SIGTSTP},
#if defined(SIGWINCH)
  {28, SIGWINCH},
#endif
};
#define SIG_COUNT (sizeof sig_map / sizeof sig_map[0])

/* Native number for Eider number `s` (0 stays 0, for kill's existence check); -1 if unknown. */
static int sig_native(int32_t s) {
  if (s == 0) return 0;
  for (size_t i = 0; i < SIG_COUNT; i++)
    if (sig_map[i][0] == s) return sig_map[i][1];
  return -1;
}

/* Eider number for native signal `n`; 0 if it has none. Async-signal-safe. */
static int sig_portable(int n) {
  for (size_t i = 0; i < SIG_COUNT; i++)
    if (sig_map[i][1] == n) return sig_map[i][0];
  return 0;
}

/* The signal pipe (ec_signal_fd): created once, never closed. The handler writes one byte,
   the signal's Eider number, per delivery. */
static int sig_pipe[2] = {-1, -1};
static pthread_mutex_t sig_pipe_mu = PTHREAD_MUTEX_INITIALIZER;

#if !defined(_WIN32)
/* Darwin keeps a signal for the process, blocked by all threads, pending on one of them, mostly the
   first. Eider's main runs on another (ei_main), where unblocking it then does nothing. So blocking a
   signal that is watched is done here: the handler notes it, and unblocking puts it into the pipe. */
#if defined(__APPLE__) || defined(EC_HOLD_SIGNALS)
#define EC_HOLDS 1
static atomic_int sig_watched[64], sig_held[64], sig_came[64];
#endif

#endif

static void put_signal(int n) {
  int e = errno;
  unsigned char b = (unsigned char)sig_portable(n);
  (void)!write(sig_pipe[1], &b, 1); /* full pipe: the delivery is dropped, never blocks */
  errno = e;
}

#if defined(_WIN32)
static void ignore_sigpipe_once(void) {} /* there is no SIGPIPE: a write answers EPIPE */
#else
/* platform/posix/terminal.inc */
static void size_changed(void);
static void term_again(void);
static void term_on_signal(int n);
#include "platform/posix/signal_handling.inc"
#endif

// ---- buffers

EC_FN(void, ec_in_clear, (void)) {
  in_len = 0;
  reserve(&in_p, &in_cap, 1);
  in_p[0] = 0;
}

EC_FN(void, ec_in_push, (int32_t b)) {
  reserve(&in_p, &in_cap, in_len + 2);
  in_p[in_len++] = (unsigned char)b;
  if (in_len > in_hw) in_hw = in_len;
  in_p[in_len] = 0;
}

/* The input buffer as a C string (always NUL-terminated). */
EC_FN(const char *, ec_in_cstr, (void)) {
  reserve(&in_p, &in_cap, 1);
  in_p[in_len] = 0;
  return (const char *)in_p;
}

EC_FN(int64_t, ec_out_len, (void)) { return (int64_t)out_len; }

EC_FN(int32_t, ec_out_byte, (int64_t i)) {
  return i >= 0 && (uint64_t)i < out_len ? out_p[i] : -1;
}

/* Bulk transfer (ABI.md "Buffers"): a List[u8] crosses in one call. The compiler passes an
   `extern "c"` parameter of type List[u8] as a pointer to its bytes and its length; Eider
   never sees the pointer. */
EC_FN(void, ec_in_append, (const uint8_t *p, uint64_t n)) {
  if (n > (uint64_t)SIZE_MAX - in_len - 2) { fputs("eider_core: buffer too large\n", stderr); exit(101); }
  reserve(&in_p, &in_cap, in_len + (size_t)n + 2);
  if (n) memcpy(in_p + in_len, p, (size_t)n);
  in_len += (size_t)n;
  if (in_len > in_hw) in_hw = in_len;
  in_p[in_len] = 0;
}

EC_FN(void, ec_in_set, (const uint8_t *p, uint64_t n)) {
  in_len = 0;
  ec_in_append(p, n);
}

/* Copies out[from, from + n) (clipped to out) to dst; returns the number of bytes copied. */
EC_FN(int64_t, ec_out_copy, (uint8_t *dst, uint64_t n, int64_t from)) {
  if (from < 0 || (uint64_t)from >= out_len) return 0;
  uint64_t avail = out_len - (uint64_t)from;
  if (n > avail) n = avail;
  if (n) memcpy(dst, out_p + from, (size_t)n);
  return (int64_t)n;
}

// ---- core extensions (core/eider_core_ext.h): for C linked into the same program that
// implements more of the ABI over these buffers (core/crypto). Never bound by Eider.

const unsigned char *ec_ext_in(size_t *len) {
  reserve(&in_p, &in_cap, 1);
  in_p[in_len] = 0;
  *len = in_len;
  return in_p;
}

unsigned char *ec_ext_out(size_t n) {
  wipe(out_p, written(out_len, out_hw, out_cap));
  out_len = out_hw = 0;
  if (n > SIZE_MAX - 1) { fputs("eider_core: buffer too large\n", stderr); exit(101); }
  reserve(&out_p, &out_cap, n + 1);
  out_len = out_hw = n;
  out_p[n] = 0;
  return out_p;
}

void ec_ext_out_truncate(size_t n) {
  if (n >= out_len) return;
  wipe(out_p + n, out_len - n);
  out_len = n;
}

void ec_ext_in_wipe(void) {
  wipe(in_p, written(in_len, in_hw, in_cap));
  in_len = in_hw = 0;
}

void ec_ext_wipe(void) {
  wipe(in_p, written(in_len, in_hw, in_cap));
  wipe(out_p, written(out_len, out_hw, out_cap));
  in_len = in_hw = out_len = out_hw = 0;
}

/* Length and bytes of a string literal (Eider bounds-checks i against ec_str_len). */
EC_FN(int64_t, ec_str_len, (const char *s)) { return (int64_t)strlen(s); }
EC_FN(int32_t, ec_str_byte, (const char *s, int64_t i)) { return (unsigned char)s[i]; }

static const char *resolver_text(int64_t e);

/* The text for status -errno `e`, or a resolver status (ec_dns_lookup), into out. */
EC_FN(void, ec_errstr, (int64_t e)) {
  out_len = 0;
  const char *m = e < 0 && e > -100000 ? strerror((int)-e) : resolver_text(e);
  out_put(m, strlen(m));
}

/* A portable kind for status e (errno values differ between systems; ABI.md "Error kinds"). */
EC_FN(int32_t, ec_err_kind, (int64_t e)) {
  if (e >= 0) return 0;
  if (e <= -1000001) return e == -1000001 ? 4 : e == -1000002 ? 17 : 18; /* resolver */
  if (e < -100000) return 0;
  int n = (int)-e;
  if (n == EAGAIN || n == EWOULDBLOCK) return 1;
  if (n == EINPROGRESS || n == EALREADY) return 2;
  if (n == EINTR) return 3;
  if (n == ENOENT) return 4;
  if (n == EEXIST) return 5;
  if (n == EPIPE) return 6;
  if (n == ECONNRESET || n == ECONNABORTED) return 7;
  if (n == ECONNREFUSED) return 8;
  if (n == ETIMEDOUT) return 9;
  if (n == EACCES || n == EPERM) return 10;
  if (n == EADDRINUSE) return 11;
  if (n == EADDRNOTAVAIL) return 12;
  if (n == ENOTCONN) return 13;
  if (n == EINVAL) return 14;
  if (n == ECHILD) return 15;
  if (n == ENOSYS || n == EAFNOSUPPORT || n == EPROTONOSUPPORT || n == ENOPROTOOPT || n == EOPNOTSUPP) return 16;
  if (n == ENOTDIR) return 19;
  if (n == EISDIR) return 20;
  if (n == ENOTEMPTY) return 21;
  if (n == EXDEV) return 22;
  if (n == EMFILE || n == ENFILE) return 23;
  if (n == ENOSPC) return 24;
#ifdef EDQUOT
  if (n == EDQUOT) return 24;
#endif
  return 0;
}

EC_FN(void, ec_exit, (int32_t code)) {
  fflush(stdout);
  exit(code);
}

// ---- process: arguments and environment

/* ec_args: argv into out, each argument followed by NUL.
   ec_self_path: a path to open this program's own file by, into out: of the file, not of what was typed. */
#if defined(__linux__)
#include "platform/linux/args.inc"
#elif defined(__APPLE__)
#include "platform/macos/args.inc"
#elif defined(_WIN32)
#include "platform/windows/args.inc"
#else
#include "platform/bsd/args.inc"
#endif

/* getenv(in[0]) into out; 1 if set, 0 if not. */
EC_FN(int32_t, ec_getenv, (void)) {
  out_len = 0;
  const char *v = getenv(arg(0));
  if (!v) return 0;
  out_put(v, strlen(v));
  return 1;
}

/* The current directory into out. */
EC_FN(int64_t, ec_cwd, (void)) {
  size_t cap = 256;
  for (;;) {
    char *buf = malloc(cap);
    if (!buf) return -ENOMEM;
    if (getcwd(buf, cap)) {
      out_len = 0;
      out_put(buf, strlen(buf));
      free(buf);
      return 0;
    }
    int e = errno;
    free(buf);
    if (e != ERANGE) return -(int64_t)e;
    cap *= 2;
  }
}

/* The canonical absolute path of in[0] (every symlink, `.` and `..` resolved) into out. */
EC_FN(int64_t, ec_realpath, (void)) {
  char *r = realpath(arg(0), NULL);
  if (!r) return fail();
  out_len = 0;
  out_put(r, strlen(r));
  free(r);
  return 0;
}

/* Write in[] to fd 1 or 2, after flushing Eider's buffered `print` output. */
EC_FN(int64_t, ec_write_fd, (int32_t fd)) {
  fflush(stdout);
  size_t i = 0;
  while (i < in_len) {
    ssize_t w = write(fd, in_p + i, in_len - i);
    if (w < 0) {
      if (errno == EINTR) continue;
      return fail();
    }
    i += (size_t)w;
  }
  return 0;
}

// ---- file operations of a task (ABI.md "Async file I/O"; the ring itself is further down)

/* A task's file operations go through io_uring where the system has it: the task parks until
   the kernel has finished, and its worker runs other tasks meanwhile. ur_on says whether the
   caller is such a task; ur_run is one operation: the system call's result (>= 0, or -errno),
   or UR_NONE when the ring did not take it (it is full, or the kernel sent the operation
   back), and the caller then makes the system call itself.

   A function that calls ur_run can come back on another thread (the task parked and another
   worker resumed it), and while it was parked the thread it left ran other tasks, which used
   that thread's `in` and `out`. So such a function
   - copies what it needs of `in` to the heap before the first ur_run (in_dup),
   - gives the kernel heap memory only, which is freed after the operation's completion has
     been read and never before, and
   - afterwards touches thread-local state (`in`, `out`, errno) only through EC_NOINLINE
     functions: the address of a thread-local that was computed before the park is the old
     thread's (#204). */
#define EC_NOINLINE __attribute__((noinline))
EC_NOINLINE static void out_reset(void);
#define UR_NONE INT64_MIN
enum { UR_FSYNC = 3, UR_READ = 22, UR_WRITE = 23 };
#if defined(__linux__)
static int ur_on(void);
static int64_t ur_run(int opcode, int fd, uint64_t off, const void *addr, uint32_t len, uint32_t op_flags);
#else
static int ur_on(void) { return 0; }
static int64_t ur_run(int opcode, int fd, uint64_t off, const void *addr, uint32_t len, uint32_t op_flags) {
  (void)opcode; (void)fd; (void)off; (void)addr; (void)len; (void)op_flags;
  return UR_NONE;
}
#endif

/* The whole of `in` as a heap copy with a NUL after it (NULL: no memory). */
EC_NOINLINE static unsigned char *in_dup(size_t *n) {
  unsigned char *b = malloc(in_len + 1);
  if (!b) return NULL;
  if (in_len) memcpy(b, in_p, in_len);
  b[in_len] = 0;
  *n = in_len;
  return b;
}

/* A heap copy of what `in` or `out` holds is wiped before it is freed, as the buffers are. */
static void heap_done(unsigned char *b, size_t n) {
  wipe(b, n);
  free(b);
}

/* The result of a read into this thread's out: the r bytes at b (r < 0: an error, out is
   empty). b is wiped and freed. */
EC_NOINLINE static int64_t out_take(unsigned char *b, int64_t r) {
  out_len = 0;
  reserve(&out_p, &out_cap, 1);
  out_p[0] = 0;
  if (r > 0) out_put(b, (size_t)r);
  heap_done(b, r > 0 ? (size_t)r : 0);
  return r;
}

/* The system calls behind the operations, for after a ur_run: -errno on failure, EINTR retried.
   off < 0 reads or writes at the descriptor's position. */
EC_NOINLINE static int64_t sys_read(int fd, void *b, size_t n, int64_t off) {
  ssize_t r;
  do r = off < 0 ? read(fd, b, n) : pread(fd, b, n, (off_t)off); while (r < 0 && errno == EINTR);
  return r < 0 ? fail() : (int64_t)r;
}

EC_NOINLINE static int64_t sys_write(int fd, const void *b, size_t n, int64_t off) {
  ssize_t w;
  do w = off < 0 ? write(fd, b, n) : pwrite(fd, b, n, (off_t)off); while (w < 0 && errno == EINTR);
  return w < 0 ? fail() : (int64_t)w;
}

/* Who wants to know which files this process is about to open: eider_rt.c while a test runs (EIDER_TEST_LOG). `wrote`: to
   write, make or replace it. Called before the system is asked, so a path may be one that is not there. */
typedef void (*ec_opens_fn)(const char *path, int wrote);
_Atomic(ec_opens_fn) ec_opens_hook;
static void opens(const char *path, int wrote) {
  ec_opens_fn f = atomic_load_explicit(&ec_opens_hook, memory_order_relaxed);
  if (f && path) f(path, wrote);
}

/* open(2) of in[0] (before any ur_run: the path is still this thread's). Opening and stat
   stay system calls in a task: the kernel tries an open that comes through the ring with
   O_NONBLOCK first, which changes what opening a FIFO or a terminal does, and has no way to try
   a stat without waiting, so each would cost a hand-off to a kernel worker to save a call that
   takes a microsecond on any local file system. */
EC_NOINLINE static int64_t open_in_path(int flags, int mode) {
  int fd;
  do fd = open(arg(0), flags, (mode_t)mode); while (fd < 0 && errno == EINTR);
  return fd < 0 ? fail() : fd;
}

EC_NOINLINE static int64_t sys_close(int fd) { return close(fd) == 0 ? 0 : fail(); }

/* The operations of a task: through the ring, else the system call. Positional only: the
   kernel serializes read(2) and write(2) on a descriptor's position and io_uring does not, so
   the calls that use the position (ec_read_fd, ec_fd_write) stay system calls. */
#define UR_RW_MAX ((size_t)1 << 30)
static int64_t f_read(int fd, void *b, size_t n, int64_t off) {
  if (n > UR_RW_MAX) n = UR_RW_MAX;
  int64_t r = ur_run(UR_READ, fd, (uint64_t)off, b, (uint32_t)n, 0);
  return r != UR_NONE ? r : sys_read(fd, b, n, off);
}

/* A write of a task. Most writes only copy into the page cache and never wait, and a request
   through the ring for one costs several times the system call where the file system cannot
   do a buffered write without waiting (ext4: the kernel hands the request to one of its
   worker threads). So:
   - first the write that does not wait (pwritev2 with RWF_NOWAIT): done in one system call
     where the file system has it (XFS, btrfs; ext4 for O_DIRECT) and nothing is in the way;
   - it would wait (EAGAIN: the page is not in memory, writeback is throttled, O_DIRECT or
     O_SYNC has to reach the disk): through the ring, the task parks;
   - the file system cannot say (EOPNOTSUPP and the rest): through the ring if the descriptor
     writes through to the disk (O_DIRECT, O_SYNC, O_DSYNC), which is the write that is slow;
     else the system call, as a thread makes it. */
#ifdef EC_TEST_HOOKS
/* Test hook: non-zero sends every write of a task through the ring. */
atomic_int ec_test_ring_writes;
#endif
#if defined(__linux__) && defined(SYS_pwritev2)
static atomic_int no_nowait_write; /* the kernel has no pwritev2 (before 4.6) */
#endif

EC_NOINLINE static int write_nowait(int fd, const void *b, size_t n, int64_t off, int64_t *res) {
#if defined(__linux__) && defined(SYS_pwritev2)
  if (!atomic_load_explicit(&no_nowait_write, memory_order_relaxed)) {
    struct iovec v = {(void *)(uintptr_t)b, n};
    unsigned long lo = (unsigned long)(uint64_t)off, hi = sizeof(long) > 4 ? 0UL : (unsigned long)((uint64_t)off >> 32);
    long r = syscall(SYS_pwritev2, fd, &v, 1, lo, hi, 8 /* RWF_NOWAIT */);
    if (r >= 0) {
      *res = r;
      return 1;
    }
    if (errno == EAGAIN) return 2; /* it would wait: the ring */
    if (errno == ENOSYS) atomic_store_explicit(&no_nowait_write, 1, memory_order_relaxed);
  }
  int fl = fcntl(fd, F_GETFL);
  int through = O_SYNC | O_DSYNC;
#ifdef O_DIRECT
  through |= O_DIRECT;
#endif
  return fl >= 0 && (fl & through) ? 2 : 0;
#else
  (void)fd; (void)b; (void)n; (void)off; (void)res;
  return 2;
#endif
}

static int64_t f_write(int fd, const void *b, size_t n, int64_t off) {
  if (n > UR_RW_MAX) n = UR_RW_MAX;
  int64_t r = 0;
  int how = 2;
#ifdef EC_TEST_HOOKS
  if (!atomic_load(&ec_test_ring_writes))
#endif
    how = write_nowait(fd, b, n, off, &r);
  if (how == 1) return r;
  if (how == 2) {
    r = ur_run(UR_WRITE, fd, (uint64_t)off, b, (uint32_t)n, 0);
    if (r != UR_NONE) return r;
  }
  return sys_write(fd, b, n, off);
}

#define EC_READ_MAX ((int64_t)1 << 20)

/* One read of up to n bytes from fd into out: read(2), or pread(2) at off when off >= 0. */
EC_NOINLINE static int64_t read_out(int32_t fd, size_t n, int64_t off) {
  out_len = 0;
  reserve(&out_p, &out_cap, n + 1);
  ssize_t r;
  do r = off < 0 ? read(fd, out_p, n) : pread(fd, out_p, n, (off_t)off); while (r < 0 && errno == EINTR);
  if (r < 0) {
    out_p[0] = 0;
    return fail();
  }
  out_len = (size_t)r;
  out_p[out_len] = 0;
  return (int64_t)r;
}

/* What the page cache has of [off, off + n) of fd, into out, without waiting for the disk
   (preadv2 with RWF_NOWAIT): the count (it can be short), 0 at the end of the file, or UR_NONE
   when the kernel would have to wait or cannot say. Nothing parks here, so a task whose data is
   in memory reads it with one system call, as a thread does. */
#ifdef EC_TEST_HOOKS
/* Test hook (tests/core/uring_test.c; built only with -DEC_TEST_HOOKS): non-zero makes every read
   of a task take the ring, as if nothing were in the page cache. */
atomic_int ec_test_cold_reads;
#endif

EC_NOINLINE static int64_t read_cached(int32_t fd, size_t n, int64_t off) {
#ifdef EC_TEST_HOOKS
  if (atomic_load(&ec_test_cold_reads)) return UR_NONE;
#endif
#if defined(__linux__) && defined(SYS_preadv2)
  out_len = 0;
  reserve(&out_p, &out_cap, n + 1);
  struct iovec v = {out_p, n};
  unsigned long lo = (unsigned long)(uint64_t)off, hi = sizeof(long) > 4 ? 0UL : (unsigned long)((uint64_t)off >> 32);
  long r = syscall(SYS_preadv2, fd, &v, 1, lo, hi, 8 /* RWF_NOWAIT */);
  if (r >= 0) {
    out_len = (size_t)r;
    out_p[out_len] = 0;
    if (out_len > out_hw) out_hw = out_len;
    return r;
  }
  out_p[0] = 0;
#else
  (void)fd; (void)n; (void)off;
#endif
  return UR_NONE;
}

/* ec_fd_pread in a task: from the page cache if it is there, else through the ring into a heap
   buffer that is copied to the out of the thread the task is on by then. */
EC_NOINLINE static int64_t pread_task(int32_t fd, size_t n, int64_t off) {
  int64_t r = read_cached(fd, n, off);
  if (r != UR_NONE) return r;
  unsigned char *b = malloc(n);
  if (!b) return read_out(fd, n, off);
  return out_take(b, f_read(fd, b, n, off));
}

/* Read up to max bytes (at most EC_READ_MAX per call) from fd into out, replacing it.
   Returns the count, 0 at end of file, -errno on error; EINTR is retried. */
EC_FN(int64_t, ec_read_fd, (int32_t fd, int64_t max)) {
  if (fd < 0 || max <= 0) {
    out_reset();
    return -EINVAL;
  }
  return read_out(fd, (size_t)(max < EC_READ_MAX ? max : EC_READ_MAX), -1);
}

/* A pipe with both ends close-on-exec (atomically where the OS has pipe2). */
static int cloexec_pipe(int p[2]) {
#if defined(_WIN32)
  return w32_pipe(p);
#elif defined(__linux__)
  return pipe2(p, O_CLOEXEC);
#else
  if (pipe(p) != 0) return -1;
  if (fcntl(p[0], F_SETFD, FD_CLOEXEC) == 0 && fcntl(p[1], F_SETFD, FD_CLOEXEC) == 0) return 0;
  int e = errno;
  close(p[0]);
  close(p[1]);
  errno = e;
  return -1;
#endif
}

static void close_fd(int *fd) {
  if (*fd >= 0) close(*fd);
  *fd = -1;
}

static int64_t now_ms(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (int64_t)t.tv_sec * 1000 + (int64_t)t.tv_nsec / 1000000;
}

#if !defined(_WIN32)
/* In the child: a close-on-exec copy of `fd` at `low` or above, so the dup2s onto the numbers
   below can't overwrite it (3 for the streams 0..2, more when the child gets further descriptors). */
static int lifted(int fd, int low) {
  return fd >= 0 && fd < low ? fcntl(fd, F_DUPFD_CLOEXEC, low) : fd;
}
#endif

#define EC_RUN_TIMEOUT 256
#define EC_RUN_TOO_MUCH 257
#define EC_RUN_GRACE_MS 200

// ---- files: the path is in[0]

/* ec_read_file in a task: open, read to the end through the ring, close. The same results as
   below. */
EC_NOINLINE static int64_t read_file_task(void) {
  int64_t fd = open_in_path(O_RDONLY | O_CLOEXEC, 0);
  if (fd < 0) return fd;
  struct stat st;
  size_t cap = 65536, len = 0;
  if (fstat((int)fd, &st) == 0 && st.st_size > 0 && (uint64_t)st.st_size < SIZE_MAX / 2) cap = (size_t)st.st_size + 1;
  unsigned char *b = malloc(cap);
  int64_t r = 0;
  while (b) {
    if (len == cap) { /* the file is longer than it said: twice the room */
      unsigned char *nb = cap > SIZE_MAX / 2 ? NULL : malloc(cap * 2);
      if (!nb) {
        r = -ENOMEM;
        break;
      }
      memcpy(nb, b, len);
      heap_done(b, len);
      b = nb;
      cap *= 2;
    }
    r = f_read((int)fd, b + len, cap - len, (int64_t)len);
    if (r <= 0) break;
    len += (size_t)r;
  }
  sys_close((int)fd);
  if (!b) {
    out_reset(); /* this thread's: the task may have moved */
    return -ENOMEM;
  }
  return out_take(b, r < 0 ? r : (int64_t)len);
}

EC_FN(int64_t, ec_read_file, (void)) {
  out_reset();
  opens(arg(0), 0);
#if defined(_WIN32)
  return read_file_task(); /* (the C library opens no UTF-8 path) */
#else
  if (ur_on()) return read_file_task();
  FILE *f = fopen(arg(0), "rb");
  if (!f) return fail();
  char buf[65536];
  size_t n;
  while ((n = fread(buf, 1, sizeof buf, f)) > 0) out_put(buf, n);
  int64_t bad = ferror(f) ? fail() : 0;
  fclose(f);
  return bad ? bad : (int64_t)out_len;
#endif
}

/* write_file in a task: open, write everything through the ring, close. b is the heap copy of in
   (path NUL data, n bytes). */
EC_NOINLINE static int64_t write_file_task(unsigned char *b, size_t n, int32_t append, int mode) {
  size_t at = strlen((const char *)b) + 1;
  if (at > n) at = n; /* no data: only the path */
  int64_t fd = open_in_path(O_WRONLY | O_CREAT | O_CLOEXEC | (append ? O_APPEND : O_TRUNC), mode);
  if (fd < 0) {
    heap_done(b, n);
    return fd;
  }
  /* an append has no offset: what pwrite does with one on such a descriptor depends on the C library (#376) */
  int64_t r = 0, off = append ? -1 : 0;
  while (at < n) {
    r = f_write((int)fd, b + at, n - at, off);
    if (r == -ESPIPE && off >= 0) {
      off = -1; /* a pipe or a terminal: it has no positions, so write as a thread does */
      continue;
    }
    if (r < 0) break;
    if (r == 0) {
      r = -EIO;
      break;
    }
    at += (size_t)r;
    if (off >= 0) off += r;
  }
  heap_done(b, n);
  int64_t c = sys_close((int)fd);
  if (r < 0) return r;
  return c < 0 ? c : 0;
}

static int64_t write_file(int32_t append, int32_t mode) {
  opens(arg(0), 1);
#if !defined(_WIN32)
  if (ur_on())
#endif
  {
    size_t tn;
    unsigned char *tb = in_dup(&tn);
    return tb ? write_file_task(tb, tn, append, mode) : -ENOMEM;
  }
#if !defined(_WIN32)
  const char *path = arg(0);
  size_t off = strlen(path) + 1, n = in_len > off ? in_len - off : 0;
  int fd;
  do fd = open(path, O_WRONLY | O_CREAT | O_CLOEXEC | (append ? O_APPEND : O_TRUNC), (mode_t)mode);
  while (fd < 0 && errno == EINTR);
  if (fd < 0) return fail();
  const unsigned char *p = in_p + off;
  while (n > 0) {
    ssize_t w = write(fd, p, n);
    if (w < 0) {
      if (errno == EINTR) continue;
      int64_t e = fail();
      close(fd);
      return e;
    }
    p += w;
    n -= (size_t)w;
  }
  return close(fd) == 0 ? 0 : fail();
#endif
}

/* in = path NUL data... ; append != 0 appends instead of replacing. */
EC_FN(int64_t, ec_write_file, (int32_t append)) { return write_file(append, 0666); }

/* ec_write_file, but a file that is created gets `mode & 07777` (before the umask) in the same
   open(2), so it is never more permissive than asked; an existing file keeps its mode. */
EC_FN(int64_t, ec_write_file_mode, (int32_t append, int32_t mode)) {
  if (mode < 0 || mode > 07777) return -EINVAL;
  return write_file(append, mode);
}

/* in[0] path: its permission bits set to `mode` (0 to 07777; chmod(2), follows symlinks). */
EC_FN(int64_t, ec_chmod, (int32_t mode)) {
  if (mode < 0 || mode > 07777) return -EINVAL;
  return chmod(arg(0), (mode_t)mode) == 0 ? 0 : fail();
}

/* Entry names into out, each followed by NUL ("." and ".." skipped; order unspecified). */
EC_FN(int64_t, ec_list_dir, (void)) {
  out_len = 0;
  opens(arg(0), 0);
  DIR *d = opendir(arg(0));
  if (!d) return fail();
  struct dirent *e;
  while ((e = readdir(d))) {
    if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
    out_put(e->d_name, strlen(e->d_name) + 1);
  }
  closedir(d);
  return 0;
}

/* A file's kind, as the stat record has it: 1 file, 2 directory, 4 symlink, 5 FIFO, 6 socket, 7 character device,
   8 block device, 3 anything else. */
static int kind_of_mode(uint32_t m) {
  return S_ISREG(m) ? 1 : S_ISDIR(m) ? 2 : S_ISLNK(m) ? 4 : S_ISFIFO(m) ? 5 : S_ISSOCK(m) ? 6 : S_ISCHR(m) ? 7 : S_ISBLK(m) ? 8 : 3;
}

static int kind_at(const char *path, int follow) {
  struct stat st;
  return (follow ? stat(path, &st) : lstat(path, &st)) != 0 ? 0 : kind_of_mode((uint32_t)st.st_mode);
}

/* 0 missing, else kind_of_mode's (a symlink only when follow == 0). */
EC_FN(int32_t, ec_kind, (int32_t follow)) { return kind_at(arg(0), follow); }

/* As ec_list_dir, with what each entry is before its name: one digit, ec_kind's for follow == 0. The system says it
   with the name; where it doesn't, it is asked, and an entry that is gone by then is left out. */
EC_FN(int64_t, ec_list_kinds, (void)) {
  out_len = 0;
  const char *dir = arg(0);
  size_t dn = strlen(dir), cap = 0;
  char *path = NULL;
  int64_t r = 0;
  opens(dir, 0);
  DIR *d = opendir(dir);
  if (!d) return fail();
  struct dirent *e;
  while ((e = readdir(d))) {
    if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
    size_t n = strlen(e->d_name) + 1;
    int k = 0;
#if defined(DT_UNKNOWN)
    // one that isn't of these is asked below
    k = e->d_type == DT_REG ? 1 : e->d_type == DT_DIR ? 2 : e->d_type == DT_LNK ? 4 : e->d_type == DT_CHR ? 7 : e->d_type == DT_BLK ? 8 : 0;
#if defined(DT_FIFO) && defined(DT_SOCK)
    if (!k) k = e->d_type == DT_FIFO ? 5 : e->d_type == DT_SOCK ? 6 : 0;
#endif
#endif
    if (!k) {
      if (dn + 1 + n > cap) {
        char *p = realloc(path, cap = dn + 1 + n + 256);
        if (!p) {
          r = -ENOMEM;
          break;
        }
        path = p;
      }
      memcpy(path, dir, dn);
      path[dn] = '/';
      memcpy(path + dn + 1, e->d_name, n);
      if (!(k = kind_at(path, 0))) continue;
    }
    char c = (char)('0' + k);
    out_put(&c, 1);
    out_put(e->d_name, n);
  }
  free(path);
  closedir(d);
  return r;
}

static int64_t make_dir(int mode) {
  if (mkdir(arg(0), (mode_t)mode) != 0) return fail();
  opens(arg(0), 1); /* (only one that was not there: what is in it is this process's) */
  return 0;
}
EC_FN(int64_t, ec_mkdir, (void)) { return make_dir(0777); }
/* Removes a file, a symlink (never its target) or an empty directory. */
EC_FN(int64_t, ec_remove, (void)) { return remove(arg(0)) == 0 ? 0 : fail(); }
/* in = from NUL to */
EC_FN(int64_t, ec_rename, (void)) {
  opens(arg(1), 1);
  return rename(arg(0), arg(1)) == 0 ? 0 : fail();
}
/* in = target NUL linkpath */
EC_FN(int64_t, ec_symlink, (void)) {
  opens(arg(1), 1);
  return symlink(arg(0), arg(1)) == 0 ? 0 : fail();
}

/* in[0] a symlink: what it says into out, as it is. */
EC_FN(int64_t, ec_readlink, (void)) {
  out_len = 0;
  for (size_t cap = 256;; cap *= 2) {
    char *b = malloc(cap);
    if (!b) return -ENOMEM;
    ssize_t n = readlink(arg(0), b, cap);
    if (n < 0 || (size_t)n < cap) { /* a full buffer may have cut it */
      int64_t r = n < 0 ? fail() : 0;
      if (n > 0) out_put(b, (size_t)n);
      free(b);
      return r;
    }
    free(b);
  }
}

/* in[0] path: a new directory with the permission bits `mode` (before the umask). */
EC_FN(int64_t, ec_mkdir_mode, (int32_t mode)) {
  if (mode < 0 || mode > 07777) return -EINVAL;
  return make_dir(mode);
}

/* The system's own ways to copy what is left of a file: with the blocks shared where the file system can (btrfs, XFS and
   others: no data is read, and none takes space twice until one of the two is changed), else inside the kernel. Whatever
   they did not do, for any reason, copy_bytes does after them, from where the two descriptors are. */
static void copy_quick(int from, int to) {
#if defined(__linux__)
  if (ioctl(to, _IOW(0x94, 9, int) /* FICLONE */, from) == 0) {
    lseek(from, 0, SEEK_END);
    lseek(to, 0, SEEK_END);
    return;
  }
  ssize_t n;
  do n = copy_file_range(from, NULL, to, NULL, (size_t)1 << 30, 0); while (n > 0 || (n < 0 && errno == EINTR));
#else
  (void)from;
  (void)to;
#endif
}

static int64_t copy_bytes(int from, int to) {
  enum { SIZE = 1 << 17 };
  char *b = malloc(SIZE);
  if (!b) return -ENOMEM;
  int64_t r = 0;
  for (;;) {
    ssize_t n;
    do n = read(from, b, SIZE); while (n < 0 && errno == EINTR);
    if (n < 0) r = fail();
    if (n <= 0) break;
    for (ssize_t at = 0; at < n;) {
      ssize_t w;
      do w = write(to, b + at, (size_t)(n - at)); while (w < 0 && errno == EINTR);
      if (w <= 0) {
        r = w < 0 ? fail() : -EIO;
        break;
      }
      at += w;
    }
    if (r < 0) break;
  }
  free(b);
  return r;
}

static int64_t copy_file(int fresh) {
  const char *from = arg(0), *to = arg(1);
  struct stat a, b;
  int in, out;
  opens(from, 0);
  opens(to, 1);
  /* O_NONBLOCK: a FIFO is refused below, and not waited for */
  do in = open(from, O_RDONLY | O_CLOEXEC | O_NONBLOCK); while (in < 0 && errno == EINTR);
  if (in < 0) return fail();
  int64_t r = fstat(in, &a) != 0 ? fail() : S_ISDIR(a.st_mode) ? -EISDIR : S_ISREG(a.st_mode) ? 0 : -EINVAL;
  int there = r == 0 && lstat(to, &b) == 0;
  if (there && fresh) r = -EEXIST;
  else if (there && (S_ISREG(b.st_mode) || S_ISLNK(b.st_mode))) {
    struct stat c;
    if (stat(to, &c) == 0 && c.st_dev == a.st_dev && c.st_ino == a.st_ino) { /* the file itself */
      close(in);
      return 0;
    }
    if (remove(to) != 0) r = fail();
    there = 0;
  }
#if defined(__APPLE__)
  /* APFS shares the blocks too, but only into a file that it makes itself. That one is like the original in everything, so
     not where that would matter: special mode bits, and flags such as "cannot be changed". */
  if (r == 0 && !there && !(a.st_mode & 07000) && a.st_flags == 0 && fclonefileat(in, AT_FDCWD, to, CLONE_NOFOLLOW | CLONE_NOOWNERCOPY) == 0) {
    struct timespec now[2] = {{0, UTIME_NOW}, {0, UTIME_NOW}}; /* a copy is a new file */
    if (fchmodat(AT_FDCWD, to, a.st_mode & 0777, AT_SYMLINK_NOFOLLOW) != 0 || utimensat(AT_FDCWD, to, now, AT_SYMLINK_NOFOLLOW) != 0) r = fail();
    close(in);
    return r;
  }
#endif
  if (r == 0) {
    do out = open(to, O_WRONLY | O_CLOEXEC | (there ? 0 : O_CREAT | O_EXCL), 0600); while (out < 0 && errno == EINTR);
    if (out < 0) {
      r = fail();
    } else {
      if (!there && fchmod(out, a.st_mode & 0777) != 0) r = fail();
      if (r == 0) {
        copy_quick(in, out);
        r = copy_bytes(in, out);
      }
      if (close(out) != 0 && errno != EINTR && r == 0) r = fail();
    }
  }
  close(in);
  return r;
}

/* in[0] a file (a symlink is followed), in[1] where its copy goes: the same bytes and rwx bits. A file or symlink there is
   replaced, and the new one is only its owner's until it has its bits, which it gets before any data. */
EC_FN(int64_t, ec_copy_file, (void)) { return copy_file(0); }
/* As ec_copy_file, but -EEXIST when anything is at in[1]. */
EC_FN(int64_t, ec_copy_new, (void)) { return copy_file(1); }

// ---- file descriptors (ABI.md "File descriptors")

/* Eider open flags (the same on every system) -> O_* flags. Always close-on-exec. */
#define EC_O_ACCESS 3
#define EC_O_CREATE 4
#define EC_O_EXCL 8
#define EC_O_TRUNC 16
#define EC_O_APPEND 32
#define EC_O_NONBLOCK 64
#define EC_O_DIRECTORY 128
#define EC_O_NOFOLLOW 256
#define EC_O_ALL 511

/* in[0] path. Returns the new descriptor. */
EC_FN(int64_t, ec_fd_open, (int32_t flags, int32_t mode)) {
  if (flags < 0 || (flags & ~EC_O_ALL) || (flags & EC_O_ACCESS) == 3) return -EINVAL;
  int acc = flags & EC_O_ACCESS;
  int f = (acc == 0 ? O_RDONLY : acc == 1 ? O_WRONLY : O_RDWR) | O_CLOEXEC;
  if (flags & EC_O_CREATE) f |= O_CREAT;
  if (flags & EC_O_EXCL) f |= O_EXCL;
  if (flags & EC_O_TRUNC) f |= O_TRUNC;
  if (flags & EC_O_APPEND) f |= O_APPEND;
  if (flags & EC_O_NONBLOCK) f |= O_NONBLOCK;
  if (flags & EC_O_DIRECTORY) f |= O_DIRECTORY;
  if (flags & EC_O_NOFOLLOW) f |= O_NOFOLLOW;
  opens(arg(0), acc != 0);
  int fd;
  do fd = open(arg(0), f, (mode_t)(mode & 07777)); while (fd < 0 && errno == EINTR);
  return fd < 0 ? fail() : fd;
}

/* close(2). EINTR counts as closed (on Linux and the BSDs the descriptor is gone). */
EC_FN(int64_t, ec_fd_close, (int32_t fd)) {
  if (close(fd) == 0 || errno == EINTR) return 0;
  return fail();
}

/* One write(2) of in: the count written (may be short). EINTR is retried. */
EC_FN(int64_t, ec_fd_write, (int32_t fd)) {
  const unsigned char *b = in_bytes();
  ssize_t w;
  do w = write(fd, b, in_len); while (w < 0 && errno == EINTR);
  return w < 0 ? fail() : (int64_t)w;
}

/* One pread(2) of up to max bytes (at most EC_READ_MAX) at offset off into out. */
EC_FN(int64_t, ec_fd_pread, (int32_t fd, int64_t max, int64_t off)) {
  if (fd < 0 || max <= 0 || off < 0) {
    out_reset();
    return -EINVAL;
  }
  size_t n = (size_t)(max < EC_READ_MAX ? max : EC_READ_MAX);
  if (ur_on()) return pread_task(fd, n, off);
  return read_out(fd, n, off);
}

/* One pwrite(2) of in at offset off: the count written. */
EC_NOINLINE static int64_t pwrite_task(int32_t fd, unsigned char *b, size_t n, int64_t off) {
  int64_t r = f_write(fd, b, n, off);
  heap_done(b, n);
  return r;
}

EC_FN(int64_t, ec_fd_pwrite, (int32_t fd, int64_t off)) {
  if (off < 0) return -EINVAL;
  if (ur_on()) {
    size_t tn;
    unsigned char *tb = in_dup(&tn);
    if (tb) return pwrite_task(fd, tb, tn, off);
  }
  const unsigned char *b = in_bytes();
  ssize_t w;
  do w = pwrite(fd, b, in_len, (off_t)off); while (w < 0 && errno == EINTR);
  return w < 0 ? fail() : (int64_t)w;
}

/* lseek(2); whence 0 start, 1 current, 2 end. The new offset. */
EC_FN(int64_t, ec_fd_seek, (int32_t fd, int64_t off, int32_t whence)) {
  int w = whence == 0 ? SEEK_SET : whence == 1 ? SEEK_CUR : whence == 2 ? SEEK_END : -1;
  if (w < 0) return -EINVAL;
  off_t r = lseek(fd, (off_t)off, w);
  return r < 0 ? fail() : (int64_t)r;
}

/* Flush to stable storage: data_only != 0 is fdatasync (metadata only as needed to read the
   data back). On macOS both are fcntl(F_FULLFSYNC): its fsync does not reach the disk. */
EC_NOINLINE static int64_t sync_here(int32_t fd, int32_t data_only);

EC_FN(int64_t, ec_fd_sync, (int32_t fd, int32_t data_only)) {
  if (ur_on()) { /* the slowest of them: the task parks until the disk has the data */
    int64_t r = ur_run(UR_FSYNC, fd, 0, NULL, 0, data_only ? 1 : 0 /* IORING_FSYNC_DATASYNC */);
    if (r != UR_NONE) return r < 0 ? r : 0;
  }
  return sync_here(fd, data_only);
}

EC_NOINLINE static int64_t sync_here(int32_t fd, int32_t data_only) {
  int r;
#if defined(__APPLE__)
  (void)data_only;
  do r = fcntl(fd, F_FULLFSYNC); while (r < 0 && errno == EINTR);
#else
  do r = data_only ? fdatasync(fd) : fsync(fd); while (r < 0 && errno == EINTR);
#endif
  return r < 0 ? fail() : 0;
}

EC_FN(int64_t, ec_fd_truncate, (int32_t fd, int64_t len)) {
  if (len < 0) return -EINVAL;
  int r;
  do r = ftruncate(fd, (off_t)len); while (r < 0 && errno == EINTR);
  return r < 0 ? fail() : 0;
}

/* stat layout into out: size, kind, mode, mtime (ns since the epoch), 8 bytes LE each. */
static void stat_put(const struct stat *st) {
  int64_t kind = kind_of_mode((uint32_t)st->st_mode);
#if defined(__APPLE__)
  const struct timespec *m = &st->st_mtimespec;
#else
  const struct timespec *m = &st->st_mtim;
#endif
  out_len = 0;
  out_u64((uint64_t)(int64_t)st->st_size);
  out_u64((uint64_t)kind);
  out_u64((uint64_t)(st->st_mode & 07777));
  out_u64((uint64_t)((int64_t)m->tv_sec * 1000000000 + (int64_t)m->tv_nsec));
  out_u64((uint64_t)((int64_t)st->st_blocks * 512)); /* allocated on disk: less than the size for a sparse file */
}

EC_FN(int64_t, ec_fd_stat, (int32_t fd)) {
  struct stat st;
  out_len = 0;
  if (fstat(fd, &st) != 0) return fail();
  stat_put(&st);
  return 0;
}

/* in[0] path; follow == 0 describes a final symlink itself (kind 4). */
EC_FN(int64_t, ec_stat, (int32_t follow)) {
  struct stat st;
  out_len = 0;
  if ((follow ? stat(arg(0), &st) : lstat(arg(0), &st)) != 0) return fail();
  stat_put(&st);
  return 0;
}

/* in[0] path: statvfs(3) into out, seven u64: fragment size, blocks, free blocks, blocks available to
   a process without privilege, inodes, free inodes, inodes available (blocks count fragment-size units). */
EC_FN(int64_t, ec_statvfs, (void)) {
  struct statvfs v;
  out_len = 0;
  if (statvfs(arg(0), &v) != 0) return fail();
  out_u64((uint64_t)v.f_frsize);
  out_u64((uint64_t)v.f_blocks);
  out_u64((uint64_t)v.f_bfree);
  out_u64((uint64_t)v.f_bavail);
  out_u64((uint64_t)v.f_files);
  out_u64((uint64_t)v.f_ffree);
  out_u64((uint64_t)v.f_favail);
  return 0;
}

/* in[0] path: its access and modification times set to now (utimensat; follows symlinks). */
#if defined(_WIN32)
EC_FN(int64_t, ec_touch, (void)) { return w32_touch(arg(0)) == 0 ? 0 : fail(); }
#else
EC_FN(int64_t, ec_touch, (void)) { return utimensat(AT_FDCWD, arg(0), NULL, 0) == 0 ? 0 : fail(); }
#endif

int64_t ec_random_fill(void *dst, uint64_t n);

/* What is at a path (fd < 0: in[0], follow == 0 describes a final symlink itself) or behind a descriptor, in full:
   the stat record, then owner, group, inode, device, number of names, and the times of the last access, of the last
   change to the entry itself and of its creation (ns since the epoch), then 1 when that last one is known. */
EC_FN(int64_t, ec_info, (int32_t fd, int32_t follow)) {
  struct stat st;
  out_len = 0;
  if ((fd >= 0 ? fstat(fd, &st) : follow ? stat(arg(0), &st) : lstat(arg(0), &st)) != 0) return fail();
  int64_t born = 0, known = 0;
#if defined(__APPLE__)
  const struct timespec *a = &st.st_atimespec, *c = &st.st_ctimespec;
  born = (int64_t)st.st_birthtimespec.tv_sec * 1000000000 + (int64_t)st.st_birthtimespec.tv_nsec;
  known = 1;
#else
  const struct timespec *a = &st.st_atim, *c = &st.st_ctim;
#endif
#if defined(_WIN32)
  born = (int64_t)st.st_btim.tv_sec * 1000000000 + (int64_t)st.st_btim.tv_nsec;
  known = st.st_btim.tv_sec != 0;
#elif defined(__linux__) && defined(STATX_BTIME)
  /* only statx says it, and not on every file system; without it the rest is still right */
  struct statx x;
  if (statx(fd >= 0 ? fd : AT_FDCWD, fd >= 0 ? "" : arg(0), fd >= 0 ? AT_EMPTY_PATH : follow ? 0 : AT_SYMLINK_NOFOLLOW, STATX_INO | STATX_BTIME, &x) == 0 &&
      (x.stx_mask & STATX_BTIME) && x.stx_ino == (uint64_t)st.st_ino) {
    born = (int64_t)x.stx_btime.tv_sec * 1000000000 + (int64_t)x.stx_btime.tv_nsec;
    known = 1;
  }
#endif
  stat_put(&st);
  out_u64((uint64_t)st.st_uid);
  out_u64((uint64_t)st.st_gid);
  out_u64((uint64_t)st.st_ino);
  out_u64((uint64_t)st.st_dev);
  out_u64((uint64_t)st.st_nlink);
  out_u64((uint64_t)((int64_t)a->tv_sec * 1000000000 + (int64_t)a->tv_nsec));
  out_u64((uint64_t)((int64_t)c->tv_sec * 1000000000 + (int64_t)c->tv_nsec));
  out_u64((uint64_t)born);
  out_u64((uint64_t)known);
  return 0;
}

/* The access and modification times (ns since the epoch) of what ec_info names the same way. */
EC_FN(int64_t, ec_set_times, (int32_t fd, int32_t follow, int64_t accessed, int64_t modified)) {
  struct timespec ts[2];
  int64_t ns[2] = {accessed, modified};
  for (int k = 0; k < 2; k++) {
    int64_t s = ns[k] / 1000000000, r = ns[k] % 1000000000;
    if (r < 0) {
      r += 1000000000;
      s--;
    }
    ts[k].tv_sec = (time_t)s;
    ts[k].tv_nsec = (long)r;
  }
#if defined(_WIN32)
  return (fd >= 0 ? w32_futimens(fd, ts) : w32_utimens(arg(0), ts, follow)) == 0 ? 0 : fail();
#else
  return (fd >= 0 ? futimens(fd, ts) : utimensat(AT_FDCWD, arg(0), ts, follow ? 0 : AT_SYMLINK_NOFOLLOW)) == 0 ? 0 : fail();
#endif
}

/* The owner and group (-1: as it is) of what ec_info names the same way. */
EC_FN(int64_t, ec_chown, (int32_t fd, int32_t follow, int64_t uid, int64_t gid)) {
  if (uid < -1 || uid >= UINT32_MAX || gid < -1 || gid >= UINT32_MAX) return -EINVAL;
#if defined(_WIN32)
  (void)fd;
  (void)follow;
  return -ENOSYS;
#else
  return (fd >= 0 ? fchown(fd, (uid_t)uid, (gid_t)gid) : fchownat(AT_FDCWD, arg(0), (uid_t)uid, (gid_t)gid, follow ? 0 : AT_SYMLINK_NOFOLLOW)) == 0 ? 0 : fail();
#endif
}

/* in = a file NUL another name for it, on the same file system. A symlink gets the other name itself. */
EC_FN(int64_t, ec_link, (void)) {
  opens(arg(1), 1);
#if defined(_WIN32)
  return w32_link(arg(0), arg(1)) == 0 ? 0 : fail();
#else
  return linkat(AT_FDCWD, arg(0), AT_FDCWD, arg(1), 0) == 0 ? 0 : fail();
#endif
}

/* in[0] how the path starts: 16 random characters go behind it, and a directory (dir != 0: 0; mode 0700) or a file
   (its descriptor, open for reading and writing; mode 0600) is made there, which was not there before. out = the path. */
EC_FN(int64_t, ec_temp, (int32_t dir)) {
  static const char set[] = "abcdefghijklmnopqrstuvwxyz234567"; /* 32, and the same on a disk that ignores case */
  size_t n = strlen(arg(0));
  char *p = malloc(n + 17);
  out_len = 0;
  if (!p) return -ENOMEM;
  memcpy(p, arg(0), n);
  p[n + 16] = 0;
  int64_t r;
  int tries = 0;
  do {
    unsigned char b[16];
    r = ec_random_fill(b, sizeof b);
    if (r < 0) break;
    for (int k = 0; k < 16; k++) p[n + (size_t)k] = set[b[k] & 31];
    if (dir) {
      r = mkdir(p, 0700) == 0 ? 0 : fail();
    } else {
      int fd = open(p, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
      r = fd < 0 ? fail() : fd;
    }
  } while (r == -EEXIST && ++tries < 100);
  if (r >= 0) {
    opens(p, 1);
    out_put(p, n + 16);
  }
  free(p);
  return r;
}

EC_FN(int64_t, ec_fd_chmod, (int32_t fd, int32_t mode)) {
  return fchmod(fd, (mode_t)(mode & 07777)) == 0 ? 0 : fail();
}

/* flock(2): op 0 unlock, 1 shared, 2 exclusive; +4 don't wait (-EWOULDBLOCK if held). */
EC_FN(int64_t, ec_fd_lock, (int32_t fd, int32_t op)) {
#if defined(EC_HAVE_FLOCK)
  int kind = op & 3, o = kind == 0 ? LOCK_UN : kind == 1 ? LOCK_SH : kind == 2 ? LOCK_EX : -1;
  if (o < 0 || op < 0 || op > 7) return -EINVAL;
  if (op & 4) o |= LOCK_NB;
  int r;
  do r = flock(fd, o); while (r < 0 && errno == EINTR);
  return r < 0 ? fail() : 0;
#else
  (void)fd;
  (void)op;
  return -ENOSYS;
#endif
}

/* O_NONBLOCK on (on != 0) or off. */
EC_FN(int64_t, ec_fd_nonblock, (int32_t fd, int32_t on)) {
  int fl = fcntl(fd, F_GETFL);
  if (fl < 0) return fail();
  fl = on ? fl | O_NONBLOCK : fl & ~O_NONBLOCK;
  return fcntl(fd, F_SETFL, fl) == 0 ? 0 : fail();
}

/* A close-on-exec duplicate (the lowest free descriptor). */
EC_FN(int64_t, ec_fd_dup, (int32_t fd)) {
  int r = fcntl(fd, F_DUPFD_CLOEXEC, 0);
  return r < 0 ? fail() : r;
}

/* Two descriptors into out (4 bytes LE each). */
static void two_fds(int a, int b) {
  out_len = 0;
  out_u32((uint32_t)a);
  out_u32((uint32_t)b);
}

/* A close-on-exec pipe: out = read end, write end. */
EC_FN(int64_t, ec_pipe, (void)) {
  int p[2];
  out_len = 0;
  ignore_sigpipe_once();
  if (cloexec_pipe(p) != 0) return fail();
  two_fds(p[0], p[1]);
  return 0;
}

// ---- sockets (ABI.md "Sockets" and "Addresses")

#if defined(__APPLE__) || defined(EC_BSD)
#define EC_SA_LEN 1 /* sockaddrs carry their length */
#endif

/* AF_VSOCK (Linux): sockets between a virtual machine and its host, addressed by a context id
   and a port. The structure is the kernel's (linux/vm_sockets.h), spelled out here so that the
   core builds against a libc whose headers lack it. */
#if defined(__linux__)
#if !defined(AF_VSOCK)
#define AF_VSOCK 40
#endif
struct ec_sockaddr_vm {
  sa_family_t svm_family;
  unsigned short svm_reserved1;
  unsigned int svm_port;
  unsigned int svm_cid;
  unsigned char svm_zero[sizeof(struct sockaddr) - sizeof(sa_family_t) - sizeof(unsigned short) - 2 * sizeof(unsigned int)];
};
#define EC_VSOCK 1
#endif

/* An Eider address (bytes [0, n) of `a`) as a sockaddr; its length, or 0 if malformed. */
static socklen_t addr_get(const unsigned char *a, size_t n, struct sockaddr_storage *ss) {
  memset(ss, 0, sizeof *ss);
  if (n < 3) return 0;
  uint16_t port = (uint16_t)((a[1] << 8) | a[2]);
  if (a[0] == 4 && n == 7) {
    struct sockaddr_in *s = (struct sockaddr_in *)ss;
    s->sin_family = AF_INET;
    s->sin_port = htons(port);
    memcpy(&s->sin_addr, a + 3, 4);
#if defined(EC_SA_LEN)
    s->sin_len = sizeof *s;
#endif
    return sizeof *s;
  }
  if (a[0] == 6 && n == 23) {
    struct sockaddr_in6 *s = (struct sockaddr_in6 *)ss;
    s->sin6_family = AF_INET6;
    s->sin6_port = htons(port);
    memcpy(&s->sin6_addr, a + 3, 16);
    s->sin6_scope_id = (uint32_t)a[19] | (uint32_t)a[20] << 8 | (uint32_t)a[21] << 16 | (uint32_t)a[22] << 24;
#if defined(EC_SA_LEN)
    s->sin6_len = sizeof *s;
#endif
    return sizeof *s;
  }
  if (a[0] == 1) {
    struct sockaddr_un *s = (struct sockaddr_un *)ss;
    size_t plen = n - 3;
    if (plen >= sizeof s->sun_path) return 0;
    s->sun_family = AF_UNIX;
    memcpy(s->sun_path, a + 3, plen);
    /* a pathname gets its NUL; an abstract name (Linux, leading NUL) is exactly its bytes;
       an empty path is the unnamed address */
    size_t len = offsetof(struct sockaddr_un, sun_path) + plen + (plen > 0 && a[3] != 0 ? 1 : 0);
#if defined(EC_SA_LEN)
    s->sun_len = (unsigned char)len;
#endif
    return (socklen_t)len;
  }
#if defined(_WIN32)
  if (a[0] == 3) { /* a named pipe: its name, with or without \\.\pipe\ */
    w32_np_addr *s = (w32_np_addr *)ss;
    size_t at = 3;
    if (n >= 12 && (memcmp(a + 3, "\\\\.\\pipe\\", 9) == 0 || memcmp(a + 3, "//./pipe/", 9) == 0)) at = 12;
    if (n == at || n - at >= sizeof s->name || memchr(a + at, 0, n - at)) return 0;
    s->family = AF_W32_NPIPE;
    memcpy(s->name, a + at, n - at);
    return sizeof *s;
  }
#endif
#if defined(EC_VSOCK)
  if (a[0] == 40 && n == 11) {
    struct ec_sockaddr_vm *s = (struct ec_sockaddr_vm *)ss;
    s->svm_family = AF_VSOCK;
    s->svm_cid = (uint32_t)a[3] | (uint32_t)a[4] << 8 | (uint32_t)a[5] << 16 | (uint32_t)a[6] << 24;
    s->svm_port = (uint32_t)a[7] | (uint32_t)a[8] << 8 | (uint32_t)a[9] << 16 | (uint32_t)a[10] << 24;
    return sizeof *s;
  }
#endif
  return 0;
}

/* A sockaddr as an Eider address, appended to out. */
static void addr_put(const struct sockaddr_storage *ss, socklen_t len) {
  unsigned char h[3] = {0, 0, 0};
  if (ss->ss_family == AF_INET && len >= (socklen_t)sizeof(struct sockaddr_in)) {
    const struct sockaddr_in *s = (const struct sockaddr_in *)ss;
    uint16_t port = ntohs(s->sin_port);
    h[0] = 4; h[1] = (unsigned char)(port >> 8); h[2] = (unsigned char)port;
    out_put(h, 3);
    out_put(&s->sin_addr, 4);
  } else if (ss->ss_family == AF_INET6 && len >= (socklen_t)sizeof(struct sockaddr_in6)) {
    const struct sockaddr_in6 *s = (const struct sockaddr_in6 *)ss;
    uint16_t port = ntohs(s->sin6_port);
    h[0] = 6; h[1] = (unsigned char)(port >> 8); h[2] = (unsigned char)port;
    out_put(h, 3);
    out_put(&s->sin6_addr, 16);
    out_u32(s->sin6_scope_id);
  } else if (ss->ss_family == AF_UNIX) {
    const struct sockaddr_un *s = (const struct sockaddr_un *)ss;
    size_t off = offsetof(struct sockaddr_un, sun_path), plen = 0;
    if ((size_t)len > off) plen = (size_t)len - off;
    if (plen > sizeof s->sun_path) plen = sizeof s->sun_path;
    if (plen > 0 && s->sun_path[0] != 0) plen = strnlen(s->sun_path, plen); /* pathname */
#if !defined(__linux__)
    else plen = 0; /* no abstract names: an unnamed socket may come back as a path of zeros */
#endif
    h[0] = 1;
    out_put(h, 3);
    out_put(s->sun_path, plen);
#if defined(EC_VSOCK)
  } else if (ss->ss_family == AF_VSOCK && len >= (socklen_t)sizeof(struct ec_sockaddr_vm)) {
    const struct ec_sockaddr_vm *s = (const struct ec_sockaddr_vm *)ss;
    h[0] = 40;
    out_put(h, 3);
    out_u32(s->svm_cid);
    out_u32(s->svm_port);
#endif
#if defined(_WIN32)
  } else if (ss->ss_family == AF_W32_NPIPE) {
    const w32_np_addr *s = (const w32_np_addr *)ss;
    h[0] = 3;
    out_put(h, 3);
    out_put(s->name, strlen(s->name));
#endif
  } else {
    out_put(h, 3); /* unknown family */
  }
}

static int set_cloexec_nonblock(int fd, int nonblock) {
  if (fcntl(fd, F_SETFD, FD_CLOEXEC) != 0) return -1;
  if (nonblock) {
    int fl = fcntl(fd, F_GETFL);
    if (fl < 0 || fcntl(fd, F_SETFL, fl | O_NONBLOCK) != 0) return -1;
  }
  return 0;
}

static void no_sigpipe(int fd) {
#if defined(SO_NOSIGPIPE)
  int one = 1;
  setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#else
  (void)fd;
#endif
}

#if defined(MSG_NOSIGNAL)
#define EC_MSG_NOSIGNAL MSG_NOSIGNAL
#else
#define EC_MSG_NOSIGNAL 0
#endif

static int sock_type(int32_t type) { return type == 1 ? SOCK_STREAM : type == 2 ? SOCK_DGRAM : -1; }

/* family 4 IPv4, 6 IPv6, 1 Unix, 40 vsock (Linux), 3 a named pipe (Windows); type 1 stream, 2 datagram. Close-on-exec, and
   non-blocking when nonblock != 0. */
EC_FN(int64_t, ec_sock_open, (int32_t family, int32_t type, int32_t nonblock)) {
  int dom = family == 4 ? AF_INET : family == 6 ? AF_INET6 : family == 1 ? AF_UNIX : -1;
#if defined(EC_VSOCK)
  if (family == 40) dom = AF_VSOCK;
#elif defined(_WIN32)
  if (family == 3) dom = AF_W32_NPIPE;
#endif
  int ty = sock_type(type);
  if (dom < 0) return -EAFNOSUPPORT;
  if (ty < 0) return -EINVAL;
  ignore_sigpipe_once();
#if defined(SOCK_CLOEXEC) && defined(SOCK_NONBLOCK)
  int fd = socket(dom, ty | SOCK_CLOEXEC | (nonblock ? SOCK_NONBLOCK : 0), 0);
  if (fd < 0) return fail();
#else
  int fd = socket(dom, ty, 0);
  if (fd < 0) return fail();
  if (set_cloexec_nonblock(fd, nonblock) != 0) {
    int64_t r = fail();
    close(fd);
    return r;
  }
#endif
  no_sigpipe(fd);
  return fd;
}

/* A connected pair of Unix-domain sockets: out = two descriptors. */
EC_FN(int64_t, ec_sock_pair, (int32_t type)) {
  int ty = sock_type(type), p[2];
  out_len = 0;
  if (ty < 0) return -EINVAL;
  ignore_sigpipe_once();
#if defined(_WIN32)
  if (w32_pair(ty, p, 0) != 0) return fail();
#elif defined(SOCK_CLOEXEC)
  if (socketpair(AF_UNIX, ty | SOCK_CLOEXEC, 0, p) != 0) return fail();
#else
  if (socketpair(AF_UNIX, ty, 0, p) != 0) return fail();
  if (set_cloexec_nonblock(p[0], 0) != 0 || set_cloexec_nonblock(p[1], 0) != 0) {
    int64_t r = fail();
    close(p[0]);
    close(p[1]);
    return r;
  }
#endif
  no_sigpipe(p[0]);
  no_sigpipe(p[1]);
  two_fds(p[0], p[1]);
  return 0;
}

/* in = address */
EC_FN(int64_t, ec_sock_bind, (int32_t fd)) {
  struct sockaddr_storage ss;
  socklen_t len = addr_get(in_bytes(), in_len, &ss);
  if (!len) return -EINVAL;
  return bind(fd, (struct sockaddr *)&ss, len) == 0 ? 0 : fail();
}

EC_FN(int64_t, ec_sock_listen, (int32_t fd, int32_t backlog)) {
  return listen(fd, backlog) == 0 ? 0 : fail();
}

/* The new connection's descriptor (close-on-exec, non-blocking if nonblock != 0); its peer
   address in out. EINTR is retried. */
EC_FN(int64_t, ec_sock_accept, (int32_t fd, int32_t nonblock)) {
  struct sockaddr_storage ss;
  socklen_t len;
  int c;
  out_len = 0;
  do {
    len = sizeof ss;
    memset(&ss, 0, sizeof ss);
#if defined(__linux__) || defined(EC_BSD)
    c = accept4(fd, (struct sockaddr *)&ss, &len, SOCK_CLOEXEC | (nonblock ? SOCK_NONBLOCK : 0));
#else
    c = accept(fd, (struct sockaddr *)&ss, &len);
#endif
  } while (c < 0 && errno == EINTR);
  if (c < 0) return fail();
#if !defined(__linux__) && !defined(EC_BSD)
  if (set_cloexec_nonblock(c, nonblock) != 0) {
    int64_t r = fail();
    close(c);
    return r;
  }
#endif
  no_sigpipe(c);
  addr_put(&ss, len);
  return c;
}

/* in = address. 0 when connected; -EINPROGRESS on a non-blocking socket (wait for
   writability, then ec_sock_error). A blocking connect interrupted by a signal is waited
   for here (it cannot be restarted). */
EC_FN(int64_t, ec_sock_connect, (int32_t fd)) {
  struct sockaddr_storage ss;
  socklen_t len = addr_get(in_bytes(), in_len, &ss);
  if (!len) return -EINVAL;
  if (connect(fd, (struct sockaddr *)&ss, len) == 0) return 0;
  if (errno != EINTR) return fail();
  struct pollfd pf = {fd, POLLOUT, 0};
  while (poll(&pf, 1, -1) < 0)
    if (errno != EINTR) return fail();
  int e = 0;
  socklen_t el = sizeof e;
  if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &e, &el) != 0) return fail();
  return e ? -(int64_t)e : 0;
}

/* The socket's pending error (SO_ERROR, which clears it): 0 or -errno. How a non-blocking
   connect reports its outcome. */
EC_FN(int64_t, ec_sock_error, (int32_t fd)) {
  int e = 0;
  socklen_t el = sizeof e;
  if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &e, &el) != 0) return fail();
  return e ? -(int64_t)e : 0;
}

/* how: 0 reading, 1 writing, 2 both */
EC_FN(int64_t, ec_sock_shutdown, (int32_t fd, int32_t how)) {
  int h = how == 0 ? SHUT_RD : how == 1 ? SHUT_WR : how == 2 ? SHUT_RDWR : -1;
  if (h < 0) return -EINVAL;
  return shutdown(fd, h) == 0 ? 0 : fail();
}

/* One send(2) of in (never raises SIGPIPE): the count sent. */
EC_FN(int64_t, ec_sock_send, (int32_t fd)) {
  const unsigned char *b = in_bytes();
  ssize_t w;
  do w = send(fd, b, in_len, EC_MSG_NOSIGNAL); while (w < 0 && errno == EINTR);
  return w < 0 ? fail() : (int64_t)w;
}

/* One recv(2) of up to max bytes (at most EC_READ_MAX) into out; peek != 0 leaves them
   queued. 0 at end of stream. */
EC_FN(int64_t, ec_sock_recv, (int32_t fd, int64_t max, int32_t peek)) {
  out_len = 0;
  if (fd < 0 || max <= 0) return -EINVAL;
  size_t n = (size_t)(max < EC_READ_MAX ? max : EC_READ_MAX);
  reserve(&out_p, &out_cap, n + 1);
  ssize_t r;
  do r = recv(fd, out_p, n, peek ? MSG_PEEK : 0); while (r < 0 && errno == EINTR);
  if (r < 0) {
    out_p[0] = 0;
    return fail();
  }
  out_len = (size_t)r;
  out_p[out_len] = 0;
  return (int64_t)r;
}

static uint32_t le32_at(const unsigned char *b) {
  return (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
}

/* Descriptors along with data over a Unix socket (SCM_RIGHTS). */
#define EC_SEND_FDS_MAX 64
#define EC_RECV_FDS_MAX 253 /* what Linux lets another program send at once */

/* in = nfds descriptors of ours (u32 each), then at least one byte. The count of bytes sent; the descriptors
   go with the first of them, and stay ours too. */
EC_FN(int64_t, ec_sock_send_fds, (int32_t fd, int32_t nfds)) {
  if (nfds < 1 || nfds > EC_SEND_FDS_MAX || in_len <= (size_t)nfds * 4) return -EINVAL;
#if defined(_WIN32)
  const unsigned char *b = in_bytes();
  ssize_t w = w32_send_fds(fd, b, nfds, b + (size_t)nfds * 4, in_len - (size_t)nfds * 4);
  return w < 0 ? fail() : (int64_t)w;
#else
  union {
    struct cmsghdr align;
    unsigned char b[CMSG_SPACE(EC_SEND_FDS_MAX * sizeof(int))];
  } ctl;
  memset(&ctl, 0, sizeof ctl);
  unsigned char *b = in_p;
  struct iovec v = {b + (size_t)nfds * 4, in_len - (size_t)nfds * 4};
  struct msghdr m;
  memset(&m, 0, sizeof m);
  m.msg_iov = &v;
  m.msg_iovlen = 1;
  m.msg_control = ctl.b;
  m.msg_controllen = (socklen_t)CMSG_SPACE((size_t)nfds * sizeof(int)); /* (a socklen_t in musl and on macOS, a size_t in glibc) */
  struct cmsghdr *c = CMSG_FIRSTHDR(&m);
  c->cmsg_level = SOL_SOCKET;
  c->cmsg_type = SCM_RIGHTS;
  c->cmsg_len = (socklen_t)CMSG_LEN((size_t)nfds * sizeof(int));
  for (int k = 0; k < nfds; k++) {
    int one = (int)le32_at(b + 4 * k);
    memcpy(CMSG_DATA(c) + (size_t)k * sizeof one, &one, sizeof one);
  }
  ssize_t w;
  do w = sendmsg(fd, &m, EC_MSG_NOSIGNAL); while (w < 0 && errno == EINTR);
  return w < 0 ? fail() : (int64_t)w;
#endif
}

/* One receive of up to max bytes with the descriptors that came along: the count of bytes, 0 at end of stream;
   out = u32 how many descriptors, each (u32, close-on-exec, now ours), the bytes. -EMFILE when not all of the
   descriptors could be taken: those that were are closed again, and the bytes are gone. */
EC_FN(int64_t, ec_sock_recv_fds, (int32_t fd, int64_t max)) {
  out_len = 0;
  if (fd < 0 || max <= 0) return -EINVAL;
  size_t n = (size_t)(max < EC_READ_MAX ? max : EC_READ_MAX);
  unsigned char *buf = malloc(n);
  if (!buf) return -ENOMEM;
#if defined(_WIN32)
  int got[W32_LIST_MAX], count;
  ssize_t r = w32_recv_fds(fd, buf, n, got, &count);
  int64_t e = r < 0 ? fail() : 0;
  if (r >= 0) {
    out_u32((uint32_t)count);
    for (int k = 0; k < count; k++) out_u32((uint32_t)got[k]);
    out_put(buf, (size_t)r);
  }
  free(buf);
  return r < 0 ? e : (int64_t)r;
#else
  union {
    struct cmsghdr align;
    unsigned char b[CMSG_SPACE(EC_RECV_FDS_MAX * sizeof(int))];
  } ctl;
  struct iovec v = {buf, n};
  struct msghdr m;
  int flags = 0;
#if defined(MSG_CMSG_CLOEXEC)
  flags = MSG_CMSG_CLOEXEC;
#endif
  ssize_t r;
  do {
    memset(&m, 0, sizeof m);
    m.msg_iov = &v;
    m.msg_iovlen = 1;
    m.msg_control = ctl.b;
    m.msg_controllen = sizeof ctl.b;
    r = recvmsg(fd, &m, flags);
  } while (r < 0 && errno == EINTR);
  if (r < 0) {
    int64_t e = fail();
    free(buf);
    return e;
  }
  int got[EC_RECV_FDS_MAX], count = 0;
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wsign-compare" /* inside musl's CMSG_NXTHDR */
#endif
  for (struct cmsghdr *c = CMSG_FIRSTHDR(&m); c; c = CMSG_NXTHDR(&m, c)) {
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
    if (c->cmsg_level != SOL_SOCKET || c->cmsg_type != SCM_RIGHTS) continue;
    size_t k = ((size_t)c->cmsg_len - CMSG_LEN(0)) / sizeof(int);
    for (size_t i = 0; i < k && count < EC_RECV_FDS_MAX; i++) memcpy(&got[count++], CMSG_DATA(c) + i * sizeof(int), sizeof(int));
  }
  if (m.msg_flags & MSG_CTRUNC) {
    for (int k = 0; k < count; k++) close(got[k]);
    free(buf);
    return -EMFILE;
  }
  out_u32((uint32_t)count);
  for (int k = 0; k < count; k++) {
#if !defined(MSG_CMSG_CLOEXEC)
    fcntl(got[k], F_SETFD, FD_CLOEXEC);
#endif
    out_u32((uint32_t)got[k]);
  }
  out_put(buf, (size_t)r);
  free(buf);
  return (int64_t)r;
#endif
}

/* in = address (addr_len bytes) then the datagram. The count sent. */
EC_FN(int64_t, ec_sock_sendto, (int32_t fd, int32_t addr_len)) {
  if (addr_len < 0 || (size_t)addr_len > in_len) return -EINVAL;
  const unsigned char *b = in_bytes();
  struct sockaddr_storage ss;
  socklen_t len = addr_get(b, (size_t)addr_len, &ss);
  if (!len) return -EINVAL;
  ssize_t w;
  do w = sendto(fd, b + addr_len, in_len - (size_t)addr_len, EC_MSG_NOSIGNAL, (struct sockaddr *)&ss, len);
  while (w < 0 && errno == EINTR);
  return w < 0 ? fail() : (int64_t)w;
}

/* One recvfrom(2) of up to max bytes: the count; out = 1 byte A, the sender's address (A
   bytes), the data. A datagram longer than max is truncated (the rest is dropped). */
EC_FN(int64_t, ec_sock_recvfrom, (int32_t fd, int64_t max)) {
  out_len = 0;
  if (fd < 0 || max <= 0) return -EINVAL;
  size_t n = (size_t)(max < EC_READ_MAX ? max : EC_READ_MAX);
  unsigned char *buf = malloc(n);
  if (!buf) return -ENOMEM;
  struct sockaddr_storage ss;
  socklen_t len;
  ssize_t r;
  do {
    len = sizeof ss;
    memset(&ss, 0, sizeof ss);
    r = recvfrom(fd, buf, n, 0, (struct sockaddr *)&ss, &len);
  } while (r < 0 && errno == EINTR);
  if (r < 0) {
    int64_t e = fail();
    free(buf);
    return e;
  }
  out_put("", 1);
  addr_put(&ss, len);
  out_p[0] = (unsigned char)(out_len - 1);
  out_put(buf, (size_t)r);
  free(buf);
  return (int64_t)r;
}

/* getsockname (peer == 0) or getpeername: the address into out. */
EC_FN(int64_t, ec_sock_name, (int32_t fd, int32_t peer)) {
  struct sockaddr_storage ss;
  socklen_t len = sizeof ss;
  memset(&ss, 0, sizeof ss);
  out_len = 0;
  if ((peer ? getpeername(fd, (struct sockaddr *)&ss, &len) : getsockname(fd, (struct sockaddr *)&ss, &len)) != 0)
    return fail();
  addr_put(&ss, len);
  return 0;
}

/* One interface for the list: what it is, and how many addresses follow (if_put_addr). */
static void if_put(uint32_t index, int up, int loopback, const char *name, const unsigned char *mac, size_t maclen, uint32_t addrs) {
  size_t n = strlen(name);
  if (n > 255) n = 255;
  size_t k = 0;
  while (k < maclen && !mac[k]) k++;
  if (k == maclen) maclen = 0; /* (Linux gives the loopback one of zeros) */
  unsigned char b[3] = {(unsigned char)((up ? 1 : 0) | (loopback ? 2 : 0)), (unsigned char)n, (unsigned char)maclen};
  out_u32(index);
  out_u32(addrs);
  out_put(b, 3);
  out_put(name, n);
  out_put(mac, maclen);
}
static void if_put_addr(const struct sockaddr_storage *ss, socklen_t len, int prefix) {
  unsigned char b[2] = {(unsigned char)prefix, 0};
  out_put(b, 2);
  size_t at = out_len;
  addr_put(ss, len);
  out_p[at - 1] = (unsigned char)(out_len - at);
}
#if defined(_WIN32)
#include "platform/windows/interfaces.inc"
#else
#include "platform/posix/interfaces.inc"
#endif

/* The network interfaces: their number; out = for each u32 index, u32 number of addresses, u8 flags (1 up, 2 loopback),
   u8 length of the name, u8 length of the hardware address, the name, the hardware address, and for each address u8
   prefix length, u8 A, the address (A bytes). */
EC_FN(int64_t, ec_net_interfaces, (void)) {
  out_len = 0;
  return net_interfaces();
}

static int sock_is(int fd, int name, int *v) {
  socklen_t n = sizeof *v;
  *v = 0;
  return getsockopt(fd, SOL_SOCKET, name, v, &n) == 0;
}
/* The address family of a socket, which not every system tells by an option. */
static int sock_family(int fd) {
  struct sockaddr_storage ss;
  socklen_t n = sizeof ss;
  memset(&ss, 0, sizeof ss);
#if defined(SO_DOMAIN)
  int v;
  if (sock_is(fd, SO_DOMAIN, &v)) return v;
#endif
  return getsockname(fd, (struct sockaddr *)&ss, &n) == 0 ? ss.ss_family : -1;
}

/* Joins (op 0) or leaves (op 1) the multicast group in, on interface index (0: the system's choice). in = the group's
   address (group_len bytes), then the only sender to hear, or nothing for all. */
EC_FN(int64_t, ec_sock_group, (int32_t fd, int32_t op, uint32_t index, int32_t group_len)) {
#if defined(MCAST_JOIN_GROUP) && defined(MCAST_JOIN_SOURCE_GROUP)
  if (op < 0 || op > 1 || group_len < 0 || (size_t)group_len > in_len) return -EINVAL;
  const unsigned char *b = in_bytes();
  struct group_source_req s;
  struct group_req g;
  memset(&s, 0, sizeof s);
  memset(&g, 0, sizeof g);
  if (!addr_get(b, (size_t)group_len, &g.gr_group)) return -EINVAL;
  int family = g.gr_group.ss_family, level = family == AF_INET6 ? IPPROTO_IPV6 : IPPROTO_IP;
  if (family != AF_INET && family != AF_INET6) return -EINVAL;
  g.gr_interface = s.gsr_interface = index;
  if ((size_t)group_len == in_len) return setsockopt(fd, level, op ? MCAST_LEAVE_GROUP : MCAST_JOIN_GROUP, (const void *)&g, sizeof g) == 0 ? 0 : fail();
  s.gsr_group = g.gr_group;
  if (!addr_get(b + group_len, in_len - (size_t)group_len, &s.gsr_source) || s.gsr_source.ss_family != family) return -EINVAL;
  return setsockopt(fd, level, op ? MCAST_LEAVE_SOURCE_GROUP : MCAST_JOIN_SOURCE_GROUP, (const void *)&s, sizeof s) == 0 ? 0 : fail();
#else
  (void)fd, (void)op, (void)index, (void)group_len;
  return -ENOSYS;
#endif
}

/* A datagram socket that was connected sends to and receives from anyone again. */
EC_FN(int64_t, ec_sock_disconnect, (int32_t fd)) {
  int type;
  if (!sock_is(fd, SO_TYPE, &type)) return fail();
  if (type != SOCK_DGRAM) return -EINVAL;
  struct sockaddr_storage none;
  memset(&none, 0, sizeof none);
  none.ss_family = AF_UNSPEC;
#if !defined(__linux__) && !defined(_WIN32)
  none.ss_len = sizeof(struct sockaddr_in);
#endif
  if (connect(fd, (struct sockaddr *)&none, sizeof(struct sockaddr_in)) == 0) return 0;
#if !defined(__linux__) && !defined(_WIN32)
  if (errno == EAFNOSUPPORT || errno == EINVAL) return 0; /* macOS and the BSDs say this, and have done it */
#endif
  return fail();
}

/* Eider option numbers -> (level, name). 0 if the system lacks the option. */
static int sockopt(int32_t fd, int32_t opt, int *level, int *name) {
  if (opt >= 11 && opt <= 14) { /* these have a name for each family */
    int six = sock_family(fd) == AF_INET6;
    *level = six ? IPPROTO_IPV6 : IPPROTO_IP;
    *name = opt == 11 ? (six ? IPV6_UNICAST_HOPS : IP_TTL) : opt == 12 ? (six ? IPV6_MULTICAST_HOPS : IP_MULTICAST_TTL)
          : opt == 13 ? (six ? IPV6_MULTICAST_LOOP : IP_MULTICAST_LOOP) : (six ? IPV6_MULTICAST_IF : IP_MULTICAST_IF);
    return 1;
  }
  *level = SOL_SOCKET;
  switch (opt) {
  case 1: *name = SO_REUSEADDR; return 1;
#if defined(SO_REUSEPORT)
  case 2: *name = SO_REUSEPORT; return 1;
#endif
  case 3: *level = IPPROTO_TCP; *name = TCP_NODELAY; return 1;
  case 4: *name = SO_KEEPALIVE; return 1;
  case 5: *name = SO_RCVBUF; return 1;
  case 6: *name = SO_SNDBUF; return 1;
  case 7: *level = IPPROTO_IPV6; *name = IPV6_V6ONLY; return 1;
  case 8: *name = SO_BROADCAST; return 1;
  case 9: *name = SO_RCVTIMEO; return 1;
  case 10: *name = SO_SNDTIMEO; return 1;
  case 15: *name = SO_LINGER; return 1;
  default: return 0;
  }
}

/* Set option opt (ABI.md table) to value; 9/10 (timeouts) take milliseconds, 0 = none. */
EC_FN(int64_t, ec_sock_setopt, (int32_t fd, int32_t opt, int64_t value)) {
  int level, name;
  if (!sockopt(fd, opt, &level, &name)) return opt == 2 ? -ENOPROTOOPT : -EINVAL;
  if (opt == 9 || opt == 10) {
    if (value < 0) return -EINVAL;
    struct timeval tv;
    tv.tv_sec = (long)(value / 1000);
    tv.tv_usec = (suseconds_t)((value % 1000) * 1000);
    return setsockopt(fd, level, name, &tv, sizeof tv) == 0 ? 0 : fail();
  }
  if (value < INT_MIN || value > INT_MAX) return -EINVAL;
  int v = (int)value;
  if (opt == 15) {
    struct linger l;
    memset(&l, 0, sizeof l);
    l.l_onoff = v != 0; /* ... for 0 seconds: the close is a reset */
    return setsockopt(fd, level, name, (const void *)&l, sizeof l) == 0 ? 0 : fail();
  }
  if (opt == 14 && level == IPPROTO_IP) {
#if defined(_WIN32)
    if (v < 0 || v > 0xffffff) return -EADDRNOTAVAIL;
    v = (int)htonl((uint32_t)v); /* (an address 0.x.x.x is an index here, and another one an address) */
#elif defined(__OpenBSD__)
    return -ENOSYS;
#else
    struct ip_mreqn m;
    memset(&m, 0, sizeof m);
    /* (macOS takes the system's choice only as an address) */
    if (v == 0) return setsockopt(fd, level, name, &m.imr_address, sizeof m.imr_address) == 0 ? 0 : fail();
    m.imr_ifindex = v;
    return setsockopt(fd, level, name, &m, sizeof m) == 0 ? 0 : fail();
#endif
  }
  return setsockopt(fd, level, name, &v, sizeof v) == 0 ? 0 : fail();
}

/* The option's value (booleans 0/1 as the system reports them, sizes in bytes, timeouts in
   ms). */
EC_FN(int64_t, ec_sock_getopt, (int32_t fd, int32_t opt)) {
  if (opt >= 14) return -EINVAL; /* (to be set only) */
  int level, name;
  if (!sockopt(fd, opt, &level, &name)) return opt == 2 ? -ENOPROTOOPT : -EINVAL;
  if (opt == 9 || opt == 10) {
    struct timeval tv;
    socklen_t l = sizeof tv;
    if (getsockopt(fd, level, name, &tv, &l) != 0) return fail();
    return (int64_t)tv.tv_sec * 1000 + (int64_t)tv.tv_usec / 1000;
  }
  int v = 0;
  socklen_t l = sizeof v;
  if (getsockopt(fd, level, name, &v, &l) != 0) return fail();
  return v;
}

// ---- DNS (ABI.md "Name resolution")

/* Resolver failures are -(EC_EAI_BASE + k), k indexing this table (0 unused). */
#define EC_EAI_BASE 1000000
static const int eai_codes[] = {0, EAI_NONAME, EAI_AGAIN, EAI_FAIL, EAI_FAMILY, EAI_SOCKTYPE,
                                EAI_SERVICE, EAI_MEMORY, EAI_BADFLAGS, EAI_OVERFLOW};
#define EAI_COUNT (sizeof eai_codes / sizeof eai_codes[0])

static const char *resolver_text(int64_t e) {
  int64_t k = -e - EC_EAI_BASE;
  return k >= 1 && k < (int64_t)EAI_COUNT ? gai_strerror(eai_codes[k]) : "unknown error";
}

static int64_t eai_status(int e) {
  if (e == EAI_SYSTEM) return fail();
#if defined(EAI_NODATA) && EAI_NODATA != EAI_NONAME
  if (e == EAI_NODATA) e = EAI_NONAME;
#endif
#if defined(EAI_ADDRFAMILY) && EAI_ADDRFAMILY != EAI_NONAME
  if (e == EAI_ADDRFAMILY) e = EAI_NONAME;
#endif
  for (size_t k = 1; k < EAI_COUNT; k++)
    if (eai_codes[k] == e) return -(int64_t)(EC_EAI_BASE + k);
  return -(int64_t)(EC_EAI_BASE + 3); /* EAI_FAIL */
}

/* in = host NUL service (either may be empty). family 0 any, 4, 6; socktype 0 any, 1 stream,
   2 datagram; flags 1 passive, 2 numeric host only, 4 address-config. The number of results;
   out = per result: 1 byte socktype (1/2/0 other), 1 byte A, the address (A bytes). */
/* The getaddrinfo hints for (family, socktype, flags) of ec_dns_lookup; 0, or -EINVAL. */
static int dns_hints(struct addrinfo *hints, int32_t family, int32_t socktype, int32_t flags) {
  memset(hints, 0, sizeof *hints);
  hints->ai_family = family == 0 ? AF_UNSPEC : family == 4 ? AF_INET : family == 6 ? AF_INET6 : -1;
  hints->ai_socktype = socktype == 0 ? 0 : sock_type(socktype);
  if (hints->ai_family == -1 || hints->ai_socktype < 0 || flags < 0 || flags > 7) return -EINVAL;
  if (flags & 1) hints->ai_flags |= AI_PASSIVE;
  if (flags & 2) hints->ai_flags |= AI_NUMERICHOST;
  if (flags & 4) hints->ai_flags |= AI_ADDRCONFIG;
  return 0;
}

/* The records of a getaddrinfo result into out; their number. */
static int64_t dns_collect(struct addrinfo *res) {
  int64_t count = 0;
  for (struct addrinfo *ai = res; ai; ai = ai->ai_next) {
    if (ai->ai_family != AF_INET && ai->ai_family != AF_INET6) continue;
    struct sockaddr_storage ss;
    memset(&ss, 0, sizeof ss);
    size_t l = (size_t)ai->ai_addrlen < sizeof ss ? (size_t)ai->ai_addrlen : sizeof ss;
    memcpy(&ss, ai->ai_addr, l);
    unsigned char h[2] = {(unsigned char)(ai->ai_socktype == SOCK_STREAM ? 1 : ai->ai_socktype == SOCK_DGRAM ? 2 : 0), 0};
    size_t at = out_len;
    out_put(h, 2);
    addr_put(&ss, (socklen_t)l);
    out_p[at + 1] = (unsigned char)(out_len - at - 2);
    count++;
  }
  return count;
}

EC_FN(int64_t, ec_dns_lookup, (int32_t family, int32_t socktype, int32_t flags)) {
  struct addrinfo hints, *res = NULL;
  if (dns_hints(&hints, family, socktype, flags) != 0) return -EINVAL;
  const char *host = arg(0), *serv = arg(1);
  if (host && !*host) host = NULL;
  if (serv && !*serv) serv = NULL;
  out_len = 0;
  int e = getaddrinfo(host, serv, &hints, &res);
  if (e != 0) return eai_status(e);
  int64_t count = dns_collect(res);
  freeaddrinfo(res);
  return count;
}

/* ---- name resolution with a deadline (decision C879). getaddrinfo can't be interrupted, so a
   lookup that must be abandoned at a deadline runs on a thread of its own: ec_dns_start starts
   it, its read end becomes readable when it is done (the caller waits for that with
   ec_fd_wait, which parks a task), ec_dns_finish collects the result, ec_dns_cancel lets go of
   a lookup nobody waits for any more: the thread then frees it when getaddrinfo returns. */
typedef struct dns_job {
  char *host, *serv;
  struct addrinfo hints, *res;
  int e, rfd, wfd, hold;
  atomic_int state; /* 0 running, 1 done, 2 abandoned */
} dns_job;
#define DNS_JOBS 64
static dns_job *dns_jobs[DNS_JOBS];
static pthread_mutex_t dns_mu = PTHREAD_MUTEX_INITIALIZER;

static void dns_job_free(dns_job *j) {
  if (j->res) freeaddrinfo(j->res);
  free(j->host);
  free(j->serv);
  close(j->rfd);
  close(j->wfd);
  free(j);
}

static void *dns_thread(void *p) {
  dns_job *j = p;
  /* the test hook (ec_dns_start flags 64): the lookup waits for the caller to let go of the job
     (ec_dns_cancel), not for a time, so a test that expects it to be still running does not depend
     on how long a descheduled thread takes (#210); a minute at most, if the caller never does */
  for (int i = 0; j->hold && i < 60000 && atomic_load(&j->state) != 2; i++) {
    struct timespec t = {0, 1000000L};
    nanosleep(&t, NULL);
  }
  j->e = getaddrinfo(j->host, j->serv, &j->hints, &j->res);
  /* signal first: after the state changes to done the caller may free the job */
  char b = 1;
  ssize_t w = write(j->wfd, &b, 1);
  (void)w;
#ifdef EI_CORE_TEST_HOOKS
  /* test hook (tests/core/os_test.c, "a lookup whose thread is slow to publish"): the thread is descheduled between the byte
     and the state change, as on a busy machine */
  { struct timespec d = {0, 30000000L}; nanosleep(&d, NULL); }
#endif
  int running = 0;
  if (!atomic_compare_exchange_strong(&j->state, &running, 1)) dns_job_free(j); /* abandoned */
  return NULL;
}

/* in[0] host, in[1] service; family, socktype, flags as ec_dns_lookup (flags 64: the thread does not
   resolve until the job is cancelled, so tests can pass a deadline). A job number (> 0), or -errno. */
EC_FN(int64_t, ec_dns_start, (int32_t family, int32_t socktype, int32_t flags)) {
  dns_job *j = calloc(1, sizeof *j);
  if (!j) return -ENOMEM;
  int hold = (flags & 64) != 0;
  int64_t r = dns_hints(&j->hints, family, socktype, flags & ~64);
  const char *host = arg(0), *serv = arg(1);
  if (r == 0) {
    j->host = host && *host ? strdup(host) : NULL;
    j->serv = serv && *serv ? strdup(serv) : NULL;
    if ((host && *host && !j->host) || (serv && *serv && !j->serv)) r = -ENOMEM;
  }
  int p[2] = {-1, -1};
  if (r == 0 && (cloexec_pipe(p) != 0 || set_cloexec_nonblock(p[0], 1) != 0 || set_cloexec_nonblock(p[1], 1) != 0)) r = fail();
  j->rfd = p[0];
  j->wfd = p[1];
  j->hold = hold;
  int slot = -1;
  if (r == 0) {
    pthread_mutex_lock(&dns_mu);
    for (int i = 0; i < DNS_JOBS && slot < 0; i++)
      if (!dns_jobs[i]) slot = i;
    if (slot >= 0) dns_jobs[slot] = j;
    pthread_mutex_unlock(&dns_mu);
    if (slot < 0) r = -EMFILE;
  }
  if (r == 0) {
    pthread_t th;
    pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    int pe = pthread_create(&th, &at, dns_thread, j);
    pthread_attr_destroy(&at);
    if (pe != 0) {
      pthread_mutex_lock(&dns_mu);
      dns_jobs[slot] = NULL;
      pthread_mutex_unlock(&dns_mu);
      r = -pe;
    }
  }
  if (r != 0) {
    if (p[0] >= 0) close(p[0]);
    if (p[1] >= 0) close(p[1]);
    free(j->host);
    free(j->serv);
    free(j);
    return r;
  }
  return slot + 1;
}

/* Takes job out of the table: its record, or NULL for a number that is no job. */
static dns_job *dns_take(int64_t job) {
  if (job < 1 || job > DNS_JOBS) return NULL;
  pthread_mutex_lock(&dns_mu);
  dns_job *j = dns_jobs[job - 1];
  pthread_mutex_unlock(&dns_mu);
  return j;
}

static void dns_untable(int64_t job) {
  pthread_mutex_lock(&dns_mu);
  dns_jobs[job - 1] = NULL;
  pthread_mutex_unlock(&dns_mu);
}

/* The descriptor to wait on (readable once the lookup is done), or -EINVAL. */
EC_FN(int64_t, ec_dns_job_fd, (int64_t job)) {
  dns_job *j = dns_take(job);
  return j ? j->rfd : -EINVAL;
}

/* The result of a finished lookup, as ec_dns_lookup gives it (the number of records in out, or a
   resolver status), and the job is gone; -EAGAIN while it still runs (the job stays). */
EC_FN(int64_t, ec_dns_finish, (int64_t job)) {
  dns_job *j = dns_take(job);
  if (!j) return -EINVAL;
  for (int i = 0; i < 2000 && atomic_load(&j->state) == 0; i++) sched_yield();
  if (atomic_load(&j->state) == 0) {
    /* The thread writes the byte to the pipe BEFORE it publishes the state ("signal first": after the state changes the caller
       may free the job), so a caller woken by the byte can get here first. If the byte is there the thread has answered and
       is only about to publish: wait for it (a descheduled thread on a busy machine takes milliseconds; giving up after 2000
       yields returned -EAGAIN, "cannot resolve localhost: Resource temporarily unavailable"). With no byte the lookup is still
       running: -EAGAIN at once, as the contract says. */
    struct pollfd pf = {j->rfd, POLLIN, 0};
    if (poll(&pf, 1, 0) == 1 && (pf.revents & POLLIN)) {
      for (int i = 0; i < 20000 && atomic_load(&j->state) == 0; i++) {
        struct timespec t = {0, 100000L}; /* 20000 x 100 us: 2 s at most */
        nanosleep(&t, NULL);
      }
    }
    if (atomic_load(&j->state) == 0) return -EAGAIN;
  }
  dns_untable(job);
  out_len = 0;
  int64_t r = j->e != 0 ? eai_status(j->e) : dns_collect(j->res);
  dns_job_free(j);
  return r;
}

/* Lets go of a lookup: the thread frees it if it is still running. 0, or -EINVAL. */
EC_FN(int64_t, ec_dns_cancel, (int64_t job)) {
  dns_job *j = dns_take(job);
  if (!j) return -EINVAL;
  dns_untable(job);
  int running = 0;
  if (!atomic_compare_exchange_strong(&j->state, &running, 2)) dns_job_free(j);
  return 0;
}

/* in = address. flags 1 numeric host, 2 numeric service, 4 name required, 8 datagram
   service. out = host NUL service. */
EC_FN(int64_t, ec_dns_reverse, (int32_t flags)) {
  struct sockaddr_storage ss;
  socklen_t len = addr_get(in_bytes(), in_len, &ss);
  out_len = 0;
  if (!len || flags < 0 || flags > 15) return -EINVAL;
  int f = 0;
  if (flags & 1) f |= NI_NUMERICHOST;
  if (flags & 2) f |= NI_NUMERICSERV;
  if (flags & 4) f |= NI_NAMEREQD;
  if (flags & 8) f |= NI_DGRAM;
  char host[1025], serv[32];
  int e = getnameinfo((struct sockaddr *)&ss, len, host, sizeof host, serv, sizeof serv, f);
  if (e != 0) return eai_status(e);
  out_put(host, strlen(host) + 1);
  out_put(serv, strlen(serv));
  return 0;
}

/* Blocking calls of a task (core/RUNTIME.md "Tasks"): the runtime's scheduler registers these
   when it starts; a call made in a task parks the task instead of blocking its thread. A hook
   answers EC_NOT_A_TASK when the caller is not a task (the core then blocks as usual), so the
   core knows nothing about the scheduler and a program without one never sets the hook. */
#define EC_NOT_A_TASK INT64_MIN
typedef struct {
  int64_t (*fd_wait)(int32_t fd, int32_t interest, int64_t timeout_ns);
  int64_t (*sleep_ns)(int64_t ns);
  int64_t (*fd_wait2)(int32_t fd, int32_t interest, int32_t fd2, int32_t interest2, int64_t timeout_ns);
  int64_t (*wait_ev)(int32_t fd, int32_t interest, int32_t fd2, int32_t interest2, int64_t parker, int64_t timeout_ns, int stops);
  void (*dump)(void);
  int (*in_task)(void); /* whether the caller is a task (its file operations then go through io_uring) */
} ec_block_ops;
_Atomic(const ec_block_ops *) ec_block_hook;

/* Waits are in nanoseconds inside the core (< 0 forever, 0 not at all); the functions of the
   ABI that take milliseconds convert (#53: a deadline is honoured to the clock's resolution,
   not the millisecond's). */
static int64_t ms_to_ns(int64_t ms) { return ms < 0 ? -1 : ms > INT64_MAX / 1000000 ? INT64_MAX : ms * 1000000; }

/* The clock of ec_time_mono_ns and of every deadline here: one clock, or a wait could end early by the
   other. macOS has two, and they drift apart: CLOCK_MONOTONIC follows the adjustments of the time, and
   was seen to jump by 13 ms. */
#if defined(__APPLE__) && defined(CLOCK_UPTIME_RAW)
#define EC_CLOCK CLOCK_UPTIME_RAW
#else
#define EC_CLOCK CLOCK_MONOTONIC
#endif

/* Nanoseconds on the monotonic clock (for the deadline of a wait that is resumed). */
static int64_t mono_ns(void) {
  struct timespec t;
  if (clock_gettime(EC_CLOCK, &t) != 0) return 0;
  return (int64_t)t.tv_sec * 1000000000 + (int64_t)t.tv_nsec;
}

/* When a wait of timeout_ns that starts now ends (INT64_MAX: too far to count), and what is
   left of it for one system call: -1 forever, else at most an hour (the caller waits again
   until `end`), so the seconds fit a 32-bit time_t. */
#define EC_WAIT_CHUNK_NS 3600000000000
static int64_t wait_end(int64_t timeout_ns) {
  if (timeout_ns <= 0) return 0;
  int64_t now = mono_ns();
  return timeout_ns > INT64_MAX - now ? INT64_MAX : now + timeout_ns;
}
static int64_t wait_left(int64_t timeout_ns, int64_t end) {
  if (timeout_ns < 0) return -1;
  if (timeout_ns == 0) return 0;
  int64_t d = end - mono_ns();
  return d < 0 ? 0 : d > EC_WAIT_CHUNK_NS ? EC_WAIT_CHUNK_NS : d;
}

#if !defined(_WIN32) && !defined(__linux__) && !defined(__FreeBSD__) && !defined(__OpenBSD__)
static int poll_ms_up(struct pollfd *p, nfds_t n, int64_t ns) {
  int64_t ms = ns < 0 ? -1 : ns / 1000000 + (ns % 1000000 != 0);
  return poll(p, n, ms > INT_MAX ? INT_MAX : (int)ms);
}
#endif

#if defined(__APPLE__)
#include "platform/macos/poll_timer.inc"
#endif

/* poll(2) with the timeout in nanoseconds (< 0 forever): ppoll where the system has it; on macOS
   poll, and poll_timer for the last 100 ms; else poll with the milliseconds rounded up. It may
   answer 0 before the time is up: its callers wait again until it is. */
static int poll_ns(struct pollfd *p, nfds_t n, int64_t ns) {
#if defined(_WIN32)
  return w32_poll_ns(p, n, ns);
#else
#if defined(__linux__) || defined(__FreeBSD__) || defined(__OpenBSD__)
  struct timespec ts = {(time_t)(ns < 0 ? 0 : ns / 1000000000), (long)(ns < 0 ? 0 : ns % 1000000000)};
  return ppoll(p, n, ns < 0 ? NULL : &ts, NULL);
#elif defined(__APPLE__)
  if (ns <= 0) return poll(p, n, ns < 0 ? -1 : 0);
  return ns <= EC_TIMER_NS ? poll_timer(p, n, ns) : poll_ms_up(p, n, ns - EC_TIMER_NS);
#else
  return poll_ms_up(p, n, ns);
#endif
#endif
}

// ---- readiness (ABI.md "Readiness")

#define EC_POLL_MAX 1024

#if defined(EC_EPOLL) || defined(EC_KQUEUE) || defined(_WIN32)
/* One event record into out: token (8 bytes LE), flags (4), 4 zero bytes. */
static void event_put(uint64_t token, uint32_t flags) {
  out_u64(token);
  out_u32(flags);
  out_u32(0);
}
#endif

/* Wait up to timeout_ms (< 0 forever, 0 don't wait) for at most max events: their number;
   out = that many 16-byte records (event_put). flags: 1 readable, 2 writable, 4 error,
   8 hang-up, 16 the peer finished sending. A signal ends the wait early: what is ready then
   (the signal pipe, if the signal is watched) is collected without waiting again. */
/* The thread-local state a poll uses (out, errno) is touched only here and in poll_collect, never
   in the function that parks: a task resumes on another thread, and a thread-local address
   computed before the park (AArch64 keeps the thread pointer in a register, x86-64 compilers
   keep a computed address) would write the buffer of the thread it left (#204,
   docs/design/lightweight-tasks.md "Thread-locals across a park"). */
EC_NOINLINE static void out_reset(void) { out_len = 0; }
__attribute__((noinline)) static int64_t poll_collect(int32_t pfd, int m, int64_t t);

/* A new poller (epoll or kqueue descriptor, close-on-exec). */
/* op 0 add, 1 modify, 2 remove fd. interest: 1 readable, 2 writable, 4 edge-triggered,
   8 one-shot (disarmed after one event until modified). token comes back with its events. */
#if defined(EC_EPOLL)
#include "platform/linux/poller.inc"
#elif defined(EC_KQUEUE)
#include "platform/bsd/poller.inc"
#elif defined(_WIN32)
#include "platform/windows/poller.inc"
#else
EC_FN(int64_t, ec_poll_new, (void)) {
  return -ENOSYS;
}

EC_FN(int64_t, ec_poll_ctl, (int32_t pfd, int32_t op, int32_t fd, int32_t interest, int64_t token)) {
  if (op < 0 || op > 2 || interest < 0 || interest > 15) return -EINVAL;
  (void)pfd; (void)fd; (void)token;
  return -ENOSYS;
}

__attribute__((noinline)) static int64_t poll_collect(int32_t pfd, int m, int64_t t) {
  out_len = 0; /* a task that parked is on another thread now: this is that thread's buffer */
  (void)pfd;
  (void)m;
  (void)t;
  return -ENOSYS;
}
#endif

static int until_cut(int64_t *timeout_ns);
static int stop_wait(int32_t fd, int32_t interest, int32_t fd2, int32_t interest2, int64_t timeout_ns, int64_t *r);
int64_t ei_scope_now(void);
_Bool ei_stopped(void);

/* ec_poll_wait with the timeout in nanoseconds. */
EC_FN(int64_t, ec_poll_wait_ns, (int32_t pfd, int32_t max, int64_t timeout_ns)) {
  out_reset();
  if (max <= 0) return -EINVAL;
  int m = max < EC_POLL_MAX ? max : EC_POLL_MAX;
  int64_t t = timeout_ns < 0 ? -1 : timeout_ns;
  int cut = until_cut(&t);
  if (cut < 0) return cut;
  if (t != 0) {
    /* a task waits on the poller's own descriptor (it is readable while events are pending), so
       the worker is free meanwhile; what is ready is then collected without waiting */
    const ec_block_ops *blk = atomic_load(&ec_block_hook);
    if (blk) {
      int64_t r = blk->fd_wait(pfd, 1, t);
      if (r != EC_NOT_A_TASK) {
        if (r < 0) return r;
        t = 0;
      }
    }
  }
  int64_t got;
#if defined(_WIN32)
  /* (its poller has no descriptor to wait on: a thread that can be stopped looks again and again, at most 10 ms apart) */
  if (t != 0 && ei_scope_now()) {
    int64_t end = wait_end(t);
    for (;;) {
      int64_t left = t < 0 ? 10000000 : wait_left(t, end);
      got = poll_collect(pfd, m, left < 10000000 ? left : 10000000);
      if (got != 0 || (t >= 0 && left <= 0)) break;
      if (ei_stopped()) return -EINTR;
    }
    return got == 0 && cut ? -ETIMEDOUT : got;
  }
#else
  if (t != 0 && stop_wait(pfd, 1, -1, 0, t, &got)) {
    if (got < 0) return got;
    t = 0;
  }
#endif
  got = poll_collect(pfd, m, t);
  return got == 0 && cut ? -ETIMEDOUT : got;
}

EC_FN(int64_t, ec_poll_wait, (int32_t pfd, int32_t max, int64_t timeout_ms)) {
  return ec_poll_wait_ns(pfd, max, ms_to_ns(timeout_ms));
}

/* A cross-thread wakeup: out = read end, write end (one eventfd on Linux, so both are the
   same descriptor; a pipe elsewhere). Both non-blocking and close-on-exec. Register the read
   end with a poller; ec_waker_wake makes it readable; drain it with ec_read_fd. */
EC_FN(int64_t, ec_waker_new, (void)) {
  out_len = 0;
#if defined(__linux__)
  int fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
  if (fd < 0) return fail();
  two_fds(fd, fd);
#else
  int p[2];
  if (cloexec_pipe(p) != 0) return fail();
  if (set_cloexec_nonblock(p[0], 1) != 0 || set_cloexec_nonblock(p[1], 1) != 0) {
    int64_t r = fail();
    close(p[0]);
    close(p[1]);
    return r;
  }
  two_fds(p[0], p[1]);
#endif
  return 0;
}

/* Make the waker readable. Async-signal-safe; a wake already pending is not an error. */
EC_FN(int64_t, ec_waker_wake, (int32_t wfd)) {
#if defined(__linux__)
  uint64_t one = 1;
  ssize_t w;
  do w = write(wfd, &one, sizeof one); while (w < 0 && errno == EINTR);
#else
  unsigned char one = 1;
  ssize_t w;
  do w = write(wfd, &one, 1); while (w < 0 && errno == EINTR);
#endif
  if (w < 0 && errno != EAGAIN && errno != EWOULDBLOCK) return fail();
  return 0;
}

// ---- parkers (ABI.md "Parkers")

/* A Parker is a table entry named by a generation-checked handle (like the atomic cells): a
   permit that one unpark leaves and one park takes, and at most one waiter. A thread waits on
   its own thread-local waker; a task's wait is a record in the scheduler, attached through
   ec_pk_attach (the scheduler's side of this protocol, core/RUNTIME.md "Tasks"). An entry is
   guarded by one of a few stripe mutexes, held while the waiter is woken, so a waiter that
   detaches (under the same mutex) is never woken afterwards and its record can go. */
#define PK_STRIPES 128
#define PK_CHUNK 4096
#define PK_CHUNKS 1024 /* 4M parkers */
#define PK_FLAG 0x100  /* the parker was unparked (in the result of a wait) */
typedef struct {
  void *waiter;
  void (*wake)(void *);
  uint32_t gen, next;
  uint8_t used, permit;
} pk_ent;
static _Atomic(pk_ent *) pk_tab[PK_CHUNKS];
static pthread_mutex_t pk_stripe[PK_STRIPES];
static pthread_mutex_t pk_glob = PTHREAD_MUTEX_INITIALIZER;
static _Atomic uint32_t pk_n; /* entries made; those up to here have a chunk */
static uint32_t pk_free;      /* the free list (entry numbers), under pk_glob */
static pthread_once_t pk_once = PTHREAD_ONCE_INIT;

static void pk_reinit(void) {
  for (int i = 0; i < PK_STRIPES; i++) pthread_mutex_init(&pk_stripe[i], NULL);
}

#if !defined(_WIN32)
static void pk_atfork_child(void) {
  pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
  pk_glob = m;
  pk_reinit();
  /* the waiters were threads and tasks of the parent: none of them exists here */
  uint32_t n = atomic_load(&pk_n);
  for (uint32_t i = 1; i <= n; i++) {
    pk_ent *c = atomic_load(&pk_tab[(i - 1) / PK_CHUNK]);
    c[(i - 1) % PK_CHUNK].waiter = NULL;
  }
}
#endif

static void pk_init(void) {
  pk_reinit();
#if !defined(_WIN32)
  pthread_atfork(NULL, NULL, pk_atfork_child);
#endif
}

static pk_ent *pk_at(uint32_t idx) { return &atomic_load_explicit(&pk_tab[(idx - 1) / PK_CHUNK], memory_order_acquire)[(idx - 1) % PK_CHUNK]; }

/* The entry of handle h with its stripe locked (*mp), or NULL for a handle that is not (or no
   longer) a parker. */
static pk_ent *pk_lock(int64_t h, pthread_mutex_t **mp) {
  if (h <= 0) return NULL;
  uint32_t idx = (uint32_t)(uint64_t)h, gen = (uint32_t)((uint64_t)h >> 32);
  if (idx == 0 || idx > atomic_load(&pk_n)) return NULL;
  pk_ent *e = pk_at(idx);
  pthread_mutex_t *m = &pk_stripe[(idx - 1) % PK_STRIPES];
  pthread_mutex_lock(m);
  if (!e->used || e->gen != gen) {
    pthread_mutex_unlock(m);
    return NULL;
  }
  *mp = m;
  return e;
}

/* A new parker: its handle (> 0), or -errno. */
EC_FN(int64_t, ec_parker_new, (void)) {
  pthread_once(&pk_once, pk_init);
  pthread_mutex_lock(&pk_glob);
  uint32_t idx = pk_free;
  if (idx) {
    pk_free = pk_at(idx)->next;
  } else {
    uint32_t n = atomic_load(&pk_n);
    if (n >= (uint32_t)PK_CHUNK * PK_CHUNKS) {
      pthread_mutex_unlock(&pk_glob);
      return -EMFILE;
    }
    if (n % PK_CHUNK == 0) {
      pk_ent *c = calloc(PK_CHUNK, sizeof *c);
      if (!c) {
        pthread_mutex_unlock(&pk_glob);
        return -ENOMEM;
      }
      atomic_store_explicit(&pk_tab[n / PK_CHUNK], c, memory_order_release);
    }
    idx = n + 1;
    atomic_store(&pk_n, idx);
  }
  pthread_mutex_unlock(&pk_glob);
  pk_ent *e = pk_at(idx);
  pthread_mutex_t *m = &pk_stripe[(idx - 1) % PK_STRIPES];
  pthread_mutex_lock(m);
  e->used = 1;
  e->permit = 0;
  e->waiter = NULL;
  if (e->gen == 0) e->gen = 1;
  int64_t h = (int64_t)(((uint64_t)e->gen << 32) | idx);
  pthread_mutex_unlock(m);
  return h;
}

EC_FN(int64_t, ec_parker_close, (int64_t h)) {
  pthread_mutex_t *m;
  pk_ent *e = pk_lock(h, &m);
  if (!e) return -EBADF;
  uint32_t idx = (uint32_t)(uint64_t)h;
  e->used = 0;
  e->waiter = NULL;
  e->permit = 0;
  e->gen = (e->gen + 1) & 0x7fffffffu;
  if (e->gen == 0) e->gen = 1;
  pthread_mutex_unlock(m);
  pthread_mutex_lock(&pk_glob);
  e->next = pk_free;
  pk_free = idx;
  pthread_mutex_unlock(&pk_glob);
  return 0;
}

/* Leaves a permit and wakes the waiter, if there is one. A handle that is closed is ignored. */
EC_FN(int64_t, ec_parker_unpark, (int64_t h)) {
  pthread_mutex_t *m;
  pk_ent *e = pk_lock(h, &m);
  if (!e) return -EBADF;
  e->permit = 1;
  if (e->waiter) e->wake(e->waiter);
  pthread_mutex_unlock(m);
  return 0;
}

/* Takes the permit away without waiting. */
EC_FN(int64_t, ec_parker_clear, (int64_t h)) {
  pthread_mutex_t *m;
  pk_ent *e = pk_lock(h, &m);
  if (!e) return -EBADF;
  e->permit = 0;
  pthread_mutex_unlock(m);
  return 0;
}

/* The scheduler's side: attach a waiter record (and the function that completes it) to the
   parker, unless a permit is there (taken: 1). detach removes it (taking the permit if the
   wait ended by it: consume) and says whether a permit is there. */
int64_t ec_pk_attach(int64_t h, void *waiter, void (*wake)(void *)) {
  pthread_mutex_t *m;
  pk_ent *e = pk_lock(h, &m);
  if (!e) return -EBADF;
  if (e->permit) {
    e->permit = 0;
    pthread_mutex_unlock(m);
    return 1;
  }
  e->waiter = waiter;
  e->wake = wake;
  pthread_mutex_unlock(m);
  return 0;
}

int64_t ec_pk_detach(int64_t h, int consume) {
  pthread_mutex_t *m;
  pk_ent *e = pk_lock(h, &m);
  if (!e) return 0;
  e->waiter = NULL;
  int got = e->permit;
  if (got && consume) e->permit = 0;
  pthread_mutex_unlock(m);
  return got;
}

/* A thread's own waker, made when it first waits for a descriptor and a parker at once (where
   PK_COND is not defined: when it first parks). */
typedef struct {
  int r, w;
} pk_waker;
static pthread_key_t pk_key;
static pthread_once_t pk_key_once = PTHREAD_ONCE_INIT;

static void pk_waker_free(void *p) {
  pk_waker *k = p;
  if (k->r >= 0) close(k->r);
  if (k->w >= 0 && k->w != k->r) close(k->w);
  free(k);
}
static void pk_key_make(void) { pthread_key_create(&pk_key, pk_waker_free); }

static pk_waker *pk_thread_waker(void) {
  pthread_once(&pk_key_once, pk_key_make);
  pk_waker *k = pthread_getspecific(pk_key);
  if (k) return k;
  k = malloc(sizeof *k);
  if (!k) { /* (malloc need not set errno) */
    errno = ENOMEM;
    return NULL;
  }
#if defined(__linux__)
  k->r = k->w = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
  if (k->r < 0) {
    int e = errno;
    free(k);
    errno = e;
    return NULL;
  }
#else
  int p[2];
  if (cloexec_pipe(p) != 0) {
    int e = errno;
    free(k);
    errno = e;
    return NULL;
  }
  if (set_cloexec_nonblock(p[0], 1) != 0 || set_cloexec_nonblock(p[1], 1) != 0) {
    int e = errno;
    close(p[0]);
    close(p[1]);
    free(k);
    errno = e;
    return NULL;
  }
  k->r = p[0];
  k->w = p[1];
#endif
  pthread_setspecific(pk_key, k);
  return k;
}

static void pk_wake_fd(void *w) { ec_waker_wake((int32_t)(intptr_t)w); }

static int64_t poll_flags(short revents);

#if defined(_WIN32)
#include "platform/windows/parker.inc"
#elif !defined(__APPLE__)
#include "platform/posix/parker.inc"
#endif

/* The deadline of the calling code (std/task `within`): the runtime's ei_until replaces this one. */
int64_t ei_until(void);
__attribute__((weak)) int64_t ei_until(void) { return INT64_MAX; }
int ei_wait_begin(void (*wake)(int64_t), int64_t h);
void ei_wait_end(void);
__attribute__((weak)) int ei_wait_begin(void (*wake)(int64_t), int64_t h) { (void)wake; (void)h; return 0; }
__attribute__((weak)) void ei_wait_end(void) {}
__attribute__((weak)) int64_t ei_scope_now(void) { return 0; }
__attribute__((weak)) _Bool ei_stopped(void) { return 0; }

/* Shortens a wait to that deadline: 0 when it stays as it is, 1 when it is shorter now (so the end of its time is
   -ETIMEDOUT, not 0), -ETIMEDOUT when the deadline has passed, -EINTR when the calling task was stopped. A wait of no time at all only asks, and stays. */
static int until_cut(int64_t *timeout_ns) {
  int64_t at = ei_until();
  if (at == INT64_MAX || *timeout_ns == 0) return 0;
  int64_t left = at - mono_ns();
  if (left <= 0) return ei_stopped() ? -EINTR : -ETIMEDOUT;
  if (*timeout_ns >= 0 && *timeout_ns <= left) return 0;
  *timeout_ns = left;
  return 1;
}

/* Waits for the parker's permit, for fd if it is >= 0, and then for fd2 if it is: their flags as in ec_fd_wait2, plus
   PK_FLAG if the permit was taken; 0 when timeout_ns ran out; -errno. */
static int64_t pk_wait(int32_t fd, int32_t interest, int32_t fd2, int32_t interest2, int64_t h, int64_t timeout_ns, int stops) {
  pthread_mutex_t *m;
  pk_ent *e = pk_lock(h, &m);
  if (!e) return -EBADF;
  if (e->permit) {
    e->permit = 0;
    pthread_mutex_unlock(m);
    return PK_FLAG;
  }
  pthread_mutex_unlock(m);
  const ec_block_ops *blk = atomic_load(&ec_block_hook);
  if (blk && blk->wait_ev) {
    int64_t r = blk->wait_ev(fd, interest, fd2, interest2, h, timeout_ns, stops);
    if (r != EC_NOT_A_TASK) return r;
  }
  if (timeout_ns == 0 && fd < 0) return 0;
#if defined(PK_COND)
  if (fd < 0) return pk_wait_cond(h, timeout_ns);
#endif
  pk_waker *k = pk_thread_waker();
  if (!k) return fail();
  int64_t got = ec_pk_attach(h, (void *)(intptr_t)k->w, pk_wake_fd);
  if (got < 0) return got;
  if (got == 1) return PK_FLAG;
  struct pollfd p[3];
  int nf = fd < 0 ? 0 : fd2 < 0 ? 1 : 2, np = nf;
  const int32_t fds[2] = {fd, fd2}, ints[2] = {interest, interest2};
  for (int j = 0; j < nf; j++) {
    p[j].fd = fds[j];
    p[j].events = (short)(((ints[j] & 1) ? POLLIN : 0) | ((ints[j] & 2) ? POLLOUT : 0));
  }
  p[np].fd = k->r;
  p[np].events = POLLIN;
  np++;
  int64_t end = wait_end(timeout_ns);
  int64_t res = 0;
  for (;;) {
    for (int j = 0; j < np; j++) p[j].revents = 0;
    int n = poll_ns(p, (nfds_t)np, wait_left(timeout_ns, end));
    if (n < 0 && errno == EINTR) continue;
    if (n < 0) {
      res = fail();
      break;
    }
    if (n == 0) {
      if (timeout_ns > 0 && mono_ns() < end) continue; /* a wait longer than one call's */
      break;
    }
    /* (the parker's side is read from the permit below) */
    for (int j = 0; j < nf && res >= 0; j++) {
      if (p[j].revents & POLLNVAL) res = -EBADF;
      else res |= poll_flags(p[j].revents) << (4 * j);
    }
    break;
  }
  int64_t pend = ec_pk_detach(h, 1);
  /* no wake can arrive now: empty the waker */
  {
    uint64_t sink[8];
    while (read(k->r, sink, sizeof sink) > 0) {
    }
  }
  if (res >= 0 && pend) res |= PK_FLAG;
  return res;
}

static void stop_wake(int64_t h) { ec_parker_unpark(h); }

/* pk_wait that a stop ends with -EINTR: a stop wakes a plain thread through the parker (a task needs nothing for that). */
static int64_t pk_wait_stop(int32_t fd, int32_t interest, int32_t fd2, int32_t interest2, int64_t h, int64_t timeout_ns) {
  int on = timeout_ns == 0 ? 0 : ei_wait_begin(stop_wake, h);
  if (on < 0) return -EINTR;
  int64_t r = pk_wait(fd, interest, fd2, interest2, h, timeout_ns, 1);
  if (on) {
    ei_wait_end();
    if (r == PK_FLAG && ei_stopped()) return -EINTR;
  }
  return r;
}

/* A plain thread in a scope waits for the descriptors (fd < 0: none), the time or a stop: 1 and the result in *r, or 0 when the
   calling code is something else (then nothing has happened). The parker lives as long as the wait. */
static int stop_wait(int32_t fd, int32_t interest, int32_t fd2, int32_t interest2, int64_t timeout_ns, int64_t *r) {
  if (timeout_ns == 0) return 0;
  int on = ei_wait_begin(NULL, 0);
  if (on == 0) return 0;
  *r = -EINTR;
  if (on < 0) return 1;
  ei_wait_end();
  int64_t h = ec_parker_new();
  if (h < 0) {
    *r = h;
    return 1;
  }
  *r = pk_wait_stop(fd, interest, fd2, interest2, h, timeout_ns);
  ec_parker_close(h);
  return 1;
}

/* Prints the live tasks to stderr (number, state, what each waits for, how long, its function):
   1 when there is a scheduler to ask, 0 when the program runs on threads. */
EC_FN(int64_t, ec_task_dump, (void)) {
  const ec_block_ops *blk = atomic_load(&ec_block_hook);
  if (!blk || !blk->dump) return 0;
  blk->dump();
  return 1;
}

/* Waits until unparked or timeout_ns passes (< 0 forever, 0 not at all): 1 when unparked (the
   permit is taken), 0 when the time ran out, -errno (-EBADF: not a parker). */
EC_FN(int64_t, ec_parker_park_ns, (int64_t h, int64_t timeout_ns)) {
  int64_t r = pk_wait(-1, 0, -1, 0, h, timeout_ns, 0);
  if (r < 0) return r;
  return (r & PK_FLAG) ? 1 : 0;
}

/* ... that a stop of the calling task ends too: -EINTR then (std/chan; a parker of one's own waits for its unpark). */
EC_FN(int64_t, ec_parker_park_stop_ns, (int64_t h, int64_t timeout_ns)) {
  if (timeout_ns != 0 && ei_stopped()) return -EINTR;
  int64_t r = pk_wait_stop(-1, 0, -1, 0, h, timeout_ns);
  if (r < 0) return r;
  return (r & PK_FLAG) ? 1 : 0;
}

EC_FN(int64_t, ec_parker_park, (int64_t h, int64_t timeout_ms)) { return ec_parker_park_ns(h, ms_to_ns(timeout_ms)); }

/* ec_fd_wait that also ends when the parker is unparked: the flags as ec_fd_wait plus 256 if
   the permit was taken. How a wait on a descriptor is cancelled (std/task Token.wait_fd). */
EC_FN(int64_t, ec_fd_wait_ev_ns, (int32_t fd, int32_t interest, int64_t h, int64_t timeout_ns)) {
  if ((interest & 3) == 0 || (interest & ~3) != 0 || fd < 0) return -EINVAL;
  int cut = until_cut(&timeout_ns);
  if (cut < 0) return cut;
  int64_t r = pk_wait_stop(fd, interest, -1, 0, h, timeout_ns);
  return r == 0 && cut ? -ETIMEDOUT : r;
}

/* ec_fd_wait2 that also ends when the parker is unparked (std/task Token.wait_fds). */
EC_FN(int64_t, ec_fd_wait2_ev_ns, (int32_t fd, int32_t interest, int32_t fd2, int32_t interest2, int64_t h, int64_t timeout_ns)) {
  if ((interest & 3) == 0 || (interest & ~3) != 0 || (interest2 & 3) == 0 || (interest2 & ~3) != 0 || fd < 0 || fd2 < 0 || fd == fd2) return -EINVAL;
  int cut = until_cut(&timeout_ns);
  if (cut < 0) return cut;
  int64_t r = pk_wait_stop(fd, interest, fd2, interest2, h, timeout_ns);
  return r == 0 && cut ? -ETIMEDOUT : r;
}

EC_FN(int64_t, ec_fd_wait_ev, (int32_t fd, int32_t interest, int64_t h, int64_t timeout_ms)) {
  return ec_fd_wait_ev_ns(fd, interest, h, ms_to_ns(timeout_ms));
}

/* One descriptor's readiness: poll(2) on fd for interest (1 readable, 2 writable), waiting at
   most timeout_ns (< 0 forever, 0 not at all). The flags that are set (1 readable,
   2 writable, 4 error, 8 hang-up), or 0 when the time ran out. A signal doesn't end the
   wait: it is resumed with the time that is left. */
static int64_t fd_wait_ns_raw(int32_t fd, int32_t interest, int64_t timeout_ns) {
  const ec_block_ops *blk = atomic_load(&ec_block_hook);
  if (blk) {
    int64_t r = blk->fd_wait(fd, interest, timeout_ns);
    if (r != EC_NOT_A_TASK) return r;
  }
  struct pollfd p;
  p.fd = fd;
  p.events = (short)(((interest & 1) ? POLLIN : 0) | ((interest & 2) ? POLLOUT : 0));
  int64_t end = wait_end(timeout_ns);
  for (;;) {
    p.revents = 0;
    int n = poll_ns(&p, 1, wait_left(timeout_ns, end));
    if (n < 0 && errno == EINTR) continue;
    if (n < 0) return fail();
    if (n == 0) {
      if (timeout_ns > 0 && mono_ns() < end) continue; /* a wait longer than one call's */
      return 0;
    }
    if (p.revents & POLLNVAL) return -EBADF;
    int64_t f = 0;
    if (p.revents & POLLIN) f |= 1;
    if (p.revents & POLLOUT) f |= 2;
    if (p.revents & POLLERR) f |= 4;
    if (p.revents & POLLHUP) f |= 8;
    return f;
  }
}

EC_FN(int64_t, ec_fd_wait_ns, (int32_t fd, int32_t interest, int64_t timeout_ns)) {
  if ((interest & 3) == 0 || (interest & ~3) != 0) return -EINVAL;
  int cut = until_cut(&timeout_ns);
  if (cut < 0) return cut;
  int64_t r;
  if (!stop_wait(fd, interest, -1, 0, timeout_ns, &r)) r = fd_wait_ns_raw(fd, interest, timeout_ns);
  return r == 0 && cut ? -ETIMEDOUT : r;
}

EC_FN(int64_t, ec_fd_wait, (int32_t fd, int32_t interest, int64_t timeout_ms)) {
  return ec_fd_wait_ns(fd, interest, ms_to_ns(timeout_ms));
}

/* Two descriptors' readiness at once (poll(2) on both): the flags of `fd` in bits 0-3, those of
   `fd2` in bits 4-7 (the same flags as ec_fd_wait), 0 when the time ran out. How a connection waits
   for its socket and for the server's stop signal without a poller of its own. */
static int64_t poll_flags(short revents) {
  int64_t f = 0;
  if (revents & POLLIN) f |= 1;
  if (revents & POLLOUT) f |= 2;
  if (revents & POLLERR) f |= 4;
  if (revents & POLLHUP) f |= 8;
  return f;
}

static int64_t fd_wait2_ns_raw(int32_t fd, int32_t interest, int32_t fd2, int32_t interest2, int64_t timeout_ns) {
  const ec_block_ops *blk = atomic_load(&ec_block_hook);
  if (blk) {
    int64_t r = blk->fd_wait2(fd, interest, fd2, interest2, timeout_ns);
    if (r != EC_NOT_A_TASK) return r;
  }
  struct pollfd p[2];
  p[0].fd = fd;
  p[0].events = (short)(((interest & 1) ? POLLIN : 0) | ((interest & 2) ? POLLOUT : 0));
  p[1].fd = fd2;
  p[1].events = (short)(((interest2 & 1) ? POLLIN : 0) | ((interest2 & 2) ? POLLOUT : 0));
  int64_t end = wait_end(timeout_ns);
  for (;;) {
    p[0].revents = p[1].revents = 0;
    int n = poll_ns(p, 2, wait_left(timeout_ns, end));
    if (n < 0 && errno == EINTR) continue;
    if (n < 0) return fail();
    if (n == 0) {
      if (timeout_ns > 0 && mono_ns() < end) continue; /* a wait longer than one call's */
      return 0;
    }
    if ((p[0].revents | p[1].revents) & POLLNVAL) return -EBADF;
    return poll_flags(p[0].revents) | (poll_flags(p[1].revents) << 4);
  }
}

EC_FN(int64_t, ec_fd_wait2_ns, (int32_t fd, int32_t interest, int32_t fd2, int32_t interest2, int64_t timeout_ns)) {
  if ((interest & 3) == 0 || (interest & ~3) != 0 || (interest2 & 3) == 0 || (interest2 & ~3) != 0) return -EINVAL;
  int cut = until_cut(&timeout_ns);
  if (cut < 0) return cut;
  int64_t r;
  if (!stop_wait(fd, interest, fd2, interest2, timeout_ns, &r)) r = fd_wait2_ns_raw(fd, interest, fd2, interest2, timeout_ns);
  return r == 0 && cut ? -ETIMEDOUT : r;
}

EC_FN(int64_t, ec_fd_wait2, (int32_t fd, int32_t interest, int32_t fd2, int32_t interest2, int64_t timeout_ms)) {
  return ec_fd_wait2_ns(fd, interest, fd2, interest2, ms_to_ns(timeout_ms));
}

// ---- io_uring (ABI.md "Async file I/O")

#if defined(__linux__)
#include "platform/linux/io_uring.inc"
#endif

/* q 0: whether file operations of tasks go through io_uring: 1 (the ring is made now if it was
   not), 0 with EIDER_IO_URING=off, -errno when the system has no io_uring or forbids it
   (io_uring_setup's error; -ENOSYS on a system that is not Linux). q 1: how many operations the
   ring has completed. */
EC_FN(int64_t, ec_io_uring, (int32_t q)) {
#if defined(__linux__)
  if (q == 1) return (int64_t)atomic_load(&UR.count);
  if (q != 0) return -EINVAL;
  int st = ur_state();
  return st == UR_ON ? 1 : st == UR_OFF ? 0 : -(int64_t)(UR.err ? UR.err : ENOSYS);
#else
  return q == 0 ? -ENOSYS : q == 1 ? 0 : -EINVAL;
#endif
}

// ---- time (ABI.md "Time")

/* Nanoseconds on a clock that never goes backwards or jumps (not counting suspend), from an
   arbitrary start. */
EC_FN(int64_t, ec_time_mono_ns, (void)) {
  struct timespec t;
  if (clock_gettime(EC_CLOCK, &t) != 0) return fail();
  return (int64_t)t.tv_sec * 1000000000 + (int64_t)t.tv_nsec;
}

/* Nanoseconds since 1970-01-01 UTC (CLOCK_REALTIME; it can jump). */
EC_FN(int64_t, ec_time_wall_ns, (void)) {
  struct timespec t;
  if (clock_gettime(CLOCK_REALTIME, &t) != 0) return fail();
  return (int64_t)t.tv_sec * 1000000000 + (int64_t)t.tv_nsec;
}

/* Sleep at least ns nanoseconds; a signal doesn't cut it short. */
static int64_t sleep_raw(int64_t ns) {
  const ec_block_ops *blk = atomic_load(&ec_block_hook);
  if (blk) {
    int64_t r = blk->sleep_ns(ns);
    if (r != EC_NOT_A_TASK) return r;
  }
  if (ns <= 0) return 0;
#if defined(__APPLE__)
  int64_t end = wait_end(ns);
  for (int64_t left; (left = wait_left(ns, end)) > 0;)
    if (poll_ns(NULL, 0, left) < 0 && errno != EINTR) return fail();
  return 0;
#else
  struct timespec t = {(time_t)(ns / 1000000000), (long)(ns % 1000000000)}, rem;
  while (nanosleep(&t, &rem) != 0) {
    if (errno != EINTR) return fail();
    t = rem;
  }
  return 0;
#endif
}

/* ... or until the deadline of the calling code: -ETIMEDOUT then. */
EC_FN(int64_t, ec_sleep_ns, (int64_t ns)) {
  int cut = ns > 0 ? until_cut(&ns) : 0;
  if (cut < 0) return cut;
  int64_t r;
  if (ns <= 0 || !stop_wait(-1, 0, -1, 0, ns, &r)) r = sleep_raw(ns);
  return r == 0 && cut ? -ETIMEDOUT : r;
}

// ---- signals (ABI.md "Signals")

static int64_t make_sig_pipe(void) {
  int p[2];
  if (cloexec_pipe(p) != 0) return fail();
  if (set_cloexec_nonblock(p[0], 1) != 0 || set_cloexec_nonblock(p[1], 1) != 0) {
    int64_t e = fail();
    close(p[0]);
    close(p[1]);
    return e;
  }
  sig_pipe[1] = p[1];
  sig_pipe[0] = p[0];
  return p[0];
}

/* The read end of the process's signal pipe (created on first use; the same descriptor every
   time; never close it). Each delivery of a signal set to 2 by ec_signal_set is one byte,
   its Eider number. Non-blocking. A failure is not kept: the next call tries again. */
EC_FN(int64_t, ec_signal_fd, (void)) {
  pthread_mutex_lock(&sig_pipe_mu);
  int64_t r = sig_pipe[0] >= 0 ? sig_pipe[0] : make_sig_pipe();
  pthread_mutex_unlock(&sig_pipe_mu);
  return r;
}

#if defined(_WIN32)
#include "platform/windows/signals.inc"
#include "platform/windows/terminal.inc"
#else
#include "platform/posix/terminal.inc"
#include "platform/posix/signals.inc"
#endif

// ---- randomness (ABI.md "Randomness")

/* n bytes (at most EC_READ_MAX) from the OS's CSPRNG into out. Linux: getrandom, which
   waits until the kernel pool is first seeded, or with nonblock != 0 returns -EAGAIN then.
   macOS and the BSDs: arc4random_buf (never fails, never blocks). */
EC_FN(int64_t, ec_random, (int64_t n, int32_t nonblock)) {
  out_len = 0;
  if (n < 0 || n > EC_READ_MAX) return -EINVAL;
  reserve(&out_p, &out_cap, (size_t)n + 1);
#if defined(__linux__)
  size_t got = 0;
  while (got < (size_t)n) {
    ssize_t r = getrandom(out_p + got, (size_t)n - got, nonblock ? GRND_NONBLOCK : 0);
    if (r < 0) {
      if (errno == EINTR) continue;
      return fail();
    }
    got += (size_t)r;
  }
#elif defined(__APPLE__) || defined(EC_BSD)
  (void)nonblock;
  arc4random_buf(out_p, (size_t)n);
#elif defined(_WIN32)
  (void)nonblock;
  if (BCryptGenRandom(NULL, out_p, (ULONG)n, BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) return -EIO;
#else
  (void)nonblock;
  return -ENOSYS; /* never a time-based fallback */
#endif
  out_len = (size_t)n;
  out_p[out_len] = 0;
  return n;
}

/* n bytes (at most 256) of OS randomness straight into dst, for the language runtime's Map
   seeds (core/RUNTIME.md "Map hashing"): as ec_random, but through no buffer, so it can run in
   the middle of a sequence of core calls. 0, or -errno; blocks until the kernel pool is seeded.
   There is no fallback. */
int64_t ec_random_fill(void *dst, uint64_t n) {
  if (n > 256) return -EINVAL;
#if defined(__linux__)
  size_t got = 0;
  while (got < (size_t)n) {
    ssize_t r = getrandom((unsigned char *)dst + got, (size_t)n - got, 0);
    if (r < 0) {
      if (errno == EINTR) continue;
      return -(int64_t)errno;
    }
    got += (size_t)r;
  }
  return 0;
#elif defined(__APPLE__) || defined(EC_BSD)
  arc4random_buf(dst, (size_t)n);
  return 0;
#elif defined(_WIN32)
  return BCryptGenRandom(NULL, dst, (ULONG)n, BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0 ? 0 : -EIO;
#else
  return -ENOSYS;
#endif
}

// ---- processes (ABI.md "Processes")

#if defined(__APPLE__)
#define EC_ENVIRON (*_NSGetEnviron())
#elif !defined(_WIN32)
extern char **environ;
#define EC_ENVIRON environ
#endif

// ---- namespaces, TUN/TAP, netlink (ABI.md "Namespaces", "TUN/TAP", "Netlink"); Linux only

/* Namespace kinds (Eider's numbers, a bit each): 1 user, 2 network, 4 mount, 8 pid, 16 UTS,
   32 IPC, 64 cgroup. */
#define EC_NS_ALL 127
#if defined(__linux__)
#include "platform/linux/namespaces.inc"
#endif

/* ec_spawn_ex flags, stream modes and failure stages (ABI.md "Processes"). */
#define SPAWN_NEW_SESSION 1
#define SPAWN_NEW_GROUP 2
#define SPAWN_CLEAR_ENV 4
#define SPAWN_CWD 8
#define SPAWN_PROGRAM 32
#define SPAWN_USER 64
#define SPAWN_FDS 128
#define SPAWN_TERMINAL 256
#define SPAWN_UNQUOTED 512
#define SPAWN_MAX_FDS 64    /* further descriptors of a child */
#define SPAWN_TOP_FD 1023   /* the highest number one of them can have */
#define SPAWN_MODES 0xff
#define SPAWN_MAX_STRINGS 100000000 /* arguments or environment entries: far above any ARG_MAX */
enum { SP_FORK = 0, SP_OPEN = 10 /* + stream 0..2 */, SP_CHDIR = 20, SP_SESSION = 21, SP_STDIO = 22, SP_EXEC = 23, SP_UNSHARE = 24, SP_IDMAP = 25, SP_USER = 26, SP_FDS = 27, SP_TERMINAL = 28, SP_UNQUOTED = 29 };

/* The decimal numbers of `s`, separated by one space, into v: how many, or -1 (none, more than max, something else). */
static int spawn_numbers(const char *s, uint32_t *v, int max) {
  int n = 0;
  for (;; s++) {
    uint64_t x = 0;
    if (n == max || *s < '0' || *s > '9') return -1;
    for (; *s >= '0' && *s <= '9'; s++)
      if ((x = x * 10 + (uint64_t)(*s - '0')) > UINT32_MAX) return -1;
    v[n++] = (uint32_t)x;
    if (*s != ' ') return *s ? -1 : n;
  }
}

/* The child's environment: ours without the names `ent` sets, then `ent` (NAME=value); or only
   `ent` when `clear`. Built before the fork (it allocates). NULL: out of memory. */
#if defined(_WIN32)
typedef wchar_t *spawn_envp;
static spawn_envp spawn_env(int clear, int n, const char **ent) { return w32_env_block(clear, n, ent); }
#else
typedef char **spawn_envp;
static char **spawn_env(int clear, int n, const char **ent) {
  size_t base = 0;
  if (!clear)
    while (EC_ENVIRON && EC_ENVIRON[base]) base++;
  char **envp = calloc(base + (size_t)n + 1, sizeof *envp);
  if (!envp) return NULL;
  size_t m = 0;
  if (!clear) {
    for (size_t i = 0; i < base; i++) {
      int hidden = 0;
      for (int j = 0; j < n && !hidden; j++) {
        size_t nl = (size_t)(strchr(ent[j], '=') - ent[j]);
        hidden = strncmp(EC_ENVIRON[i], ent[j], nl) == 0 && EC_ENVIRON[i][nl] == '=';
      }
      if (!hidden) envp[m++] = EC_ENVIRON[i];
    }
  }
  for (int j = 0; j < n; j++) envp[m++] = (char *)ent[j];
  return envp;
}
#endif

#if !defined(_WIN32)
/* What the child does between its start and exec, and with what. It may share our memory (spawn_start), so it writes nothing that we read:
   no environ, and the C library's functions only where they change nothing of the process. */
struct spawn_child {
  const char *prog;
  char **argv, **envp; /* envp: NULL is ours */
  const char *path;    /* where a program without a `/` is looked for */
  char *room;          /* for a directory of it and the program's name */
  const char *cwd;
  int32_t flags, ns;
  int mode[3], src[3], low, report, nfds;
  const uint32_t *fds, *ids;
  const char *umap, *gmap;
};

/* The PATH of the child's own environment, and room for the names made with it. 0: out of memory. */
static int spawn_path(struct spawn_child *c) {
  char **e = c->envp ? c->envp : EC_ENVIRON;
  c->path = "/bin:/usr/bin";
  for (; e && *e; e++)
    if (strncmp(*e, "PATH=", 5) == 0) {
      c->path = *e + 5;
      break;
    }
  c->room = malloc(strlen(c->path) + strlen(c->prog) + 4);
  return c->room != NULL;
}

/* The next name to try for the program, and *at moves on; NULL after the last one. */
static const char *spawn_next(const struct spawn_child *c, const char **at) {
  const char *s = *at;
  if (!s) return NULL;
  size_t n = strcspn(s, ":");
  *at = s[n] ? s + n + 1 : NULL;
  char *w = c->room;
  if (n == 0) *w++ = '.'; /* an empty part of PATH is the current directory */
  memcpy(w, s, n);
  w += n;
  *w++ = '/';
  strcpy(w, c->prog);
  return c->room;
}

/* Becomes the program; comes back with errno when that fails. */
static void spawn_exec(const struct spawn_child *c) {
#if defined(__linux__)
  char **envp = c->envp ? c->envp : EC_ENVIRON;
  if (!c->prog[0]) {
    errno = ENOENT;
    return;
  }
  if (strchr(c->prog, '/')) {
    execvpe(c->prog, c->argv, envp);
    return;
  }
  /* not execvpe's own search, which uses our PATH and not the child's */
  int denied = 0;
  for (const char *at = c->path, *name; (name = spawn_next(c, &at));) {
    execvpe(name, c->argv, envp);
    if (errno == EACCES) denied = 1;
    else if (errno != ENOENT && errno != ENOTDIR && errno != ESTALE && errno != ENODEV && errno != ETIMEDOUT) return;
  }
  errno = denied ? EACCES : ENOENT;
#else
  if (c->envp) EC_ENVIRON = c->envp; /* a forked child: its own memory */
  execvp(c->prog, c->argv);
#endif
}

/* The child, with every signal blocked. Only async-signal-safe calls; every source is lifted above what the child gets first, so no dup2
   overwrites one still needed. */
static int spawn_child_main(void *arg) {
  const struct spawn_child *c = arg;
  const int *mode = c->mode, low = c->low, nfds = c->nfds;
  const int32_t flags = c->flags;
  child_reset_signals((flags & SPAWN_TERMINAL) != 0);
  int x = lifted(c->report, low);
  int src[3];
  for (int k = 0; k < 3; k++) src[k] = lifted(c->src[k], low);
  if (x < 0) { /* no descriptor to spare: report on the pipe itself, so the parent sees a failed start, not a child that exited 127 */
    int e[2] = {SP_STDIO, errno};
    (void)!write(c->report, e, sizeof e);
    _exit(127);
  }
  int rep[2];
#define SPAWN_FAIL(st) \
  do { \
    rep[0] = (st); \
    rep[1] = errno; \
    (void)!write(x, rep, sizeof rep); \
    _exit(127); \
  } while (0)
#if defined(EC_LINUX_SETUP)
  if (c->ns) {
    if (unshare(ns_clone_flags(c->ns)) < 0) SPAWN_FAIL(SP_UNSHARE);
    if ((c->ns & 1) && ns_map_self(c->umap, c->gmap) < 0) SPAWN_FAIL(SP_IDMAP);
  }
#endif
  if ((flags & (SPAWN_NEW_SESSION | SPAWN_TERMINAL)) ? setsid() < 0 : (flags & SPAWN_NEW_GROUP) && setpgid(0, 0) < 0) SPAWN_FAIL(SP_SESSION);
  /* the groups while there is the right to change them, the user last; the directory with the new user's rights */
  if ((flags & SPAWN_USER) && (setgroups(0, NULL) < 0 || setgid((gid_t)c->ids[1]) < 0 || setuid((uid_t)c->ids[0]) < 0)) SPAWN_FAIL(SP_USER);
  if (c->cwd && chdir(c->cwd) < 0) SPAWN_FAIL(SP_CHDIR);
  int from[SPAWN_MAX_FDS];
  for (int k = 0; k < nfds; k += 2)
    if ((from[k / 2] = lifted((int)c->fds[k + 1], low)) < 0) SPAWN_FAIL(SP_FDS);
  for (int k = 0; k < 3; k++) {
    if (mode[k] == 0 || mode[k] == 6) continue;
    if (src[k] < 0 || dup2(src[k], k) < 0) SPAWN_FAIL(SP_STDIO);
  }
  if (mode[2] == 6 && dup2(1, 2) < 0) SPAWN_FAIL(SP_STDIO);
  if ((flags & SPAWN_TERMINAL) && ioctl(0, TIOCSCTTY, 0) < 0) SPAWN_FAIL(SP_TERMINAL);
  for (int k = 0; k < nfds; k += 2)
    if (dup2(from[k / 2], (int)c->fds[k]) < 0) SPAWN_FAIL(SP_FDS);
  spawn_exec(c);
  SPAWN_FAIL(SP_EXEC);
#undef SPAWN_FAIL
}

#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#define SPAWN_FORKS 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer)
#define SPAWN_FORKS 1
#endif
#endif

/* Starts the child: its pid, or -1. A fork copies the page tables and makes each page that we write afterwards fault once, which takes
   longer the more memory we use. So on Linux the child uses our memory, on a stack of its own, and this thread waits until it is another
   program or has ended, as in posix_spawn. Not for another user (the kernel then protects the shared memory from us, too) nor for
   new namespaces; and not with a sanitizer, whose records the child would change. */
static pid_t spawn_start(struct spawn_child *c) {
#if defined(__linux__) && !defined(SPAWN_FORKS)
  if (!c->ns && !(c->flags & SPAWN_USER)) {
    size_t n = 0, guard = 65536;
    while (c->argv[n]) n++;
    /* (the C library copies argv to the stack to run a script without `#!`) */
    size_t size = guard + ((65536 + n * sizeof *c->argv + 65535) & ~(size_t)65535);
    char *stack = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_STACK, -1, 0);
    if (stack == MAP_FAILED) return -1;
    pid_t pid = -1;
    if (mprotect(stack, guard, PROT_NONE) == 0) pid = clone(spawn_child_main, stack + size, CLONE_VM | CLONE_VFORK | SIGCHLD, c);
    int e = errno;
    munmap(stack, size);
    errno = e;
    return pid;
  }
#endif
  pid_t pid = fork();
  if (pid == 0) _exit(spawn_child_main(c));
  return pid;
}

#if defined(__APPLE__)
/* The same with posix_spawn, which copies no memory either: the pid, or -1 when it can't do what is asked for, or failed. The caller then
   forks, which also finds the step that fails. */
static pid_t spawn_quick(const struct spawn_child *c) {
  if (c->flags & (SPAWN_USER | SPAWN_TERMINAL)) return -1;
  posix_spawn_file_actions_t acts;
  posix_spawnattr_t attr;
  if (posix_spawn_file_actions_init(&acts) != 0) return -1;
  if (posix_spawnattr_init(&attr) != 0) {
    posix_spawn_file_actions_destroy(&acts);
    return -1;
  }
  int held[3 + SPAWN_MAX_FDS], n = 0, bad = 0;
  pid_t pid = -1;
  sigset_t none, pipe_only;
  sigemptyset(&none);
  sigemptyset(&pipe_only);
  sigaddset(&pipe_only, SIGPIPE);
  short how = POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF;
  if (c->flags & SPAWN_NEW_SESSION) how |= POSIX_SPAWN_SETSID;
  else if (c->flags & SPAWN_NEW_GROUP) how |= POSIX_SPAWN_SETPGROUP;
  bad |= posix_spawnattr_setsigmask(&attr, &none) | posix_spawnattr_setsigdefault(&attr, &pipe_only) | posix_spawnattr_setpgroup(&attr, 0);
  bad |= posix_spawnattr_setflags(&attr, how);
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations" /* since macOS 26 it has a name without _np, which macOS 15 lacks */
  if (c->cwd) bad |= posix_spawn_file_actions_addchdir_np(&acts, c->cwd);
#pragma clang diagnostic pop
  /* each source as a duplicate above all that the child gets, so none is overwritten before its turn */
  for (int k = 0; k < 3 && !bad; k++) {
    if (c->mode[k] == 0 || c->mode[k] == 6) continue;
    int d = fcntl(c->src[k], F_DUPFD_CLOEXEC, c->low);
    if (d < 0) bad = 1;
    else bad |= posix_spawn_file_actions_adddup2(&acts, held[n++] = d, k);
  }
  if (!bad && c->mode[2] == 6) bad |= posix_spawn_file_actions_adddup2(&acts, 1, 2);
  for (int k = 0; k < c->nfds && !bad; k += 2) {
    int d = fcntl((int)c->fds[k + 1], F_DUPFD_CLOEXEC, c->low);
    if (d < 0) bad = 1;
    else bad |= posix_spawn_file_actions_adddup2(&acts, held[n++] = d, (int)c->fds[k]);
  }
  if (!bad) {
    char **envp = c->envp ? c->envp : EC_ENVIRON;
    const char *at = c->path;
    /* a name from the current directory is left to the fork: which one is meant, ours or the child's, is not promised here */
    if (c->prog[0] == '/') {
      if (posix_spawn(&pid, c->prog, &acts, &attr, c->argv, envp) != 0) pid = -1;
    } else if (!strchr(c->prog, '/') && c->prog[0]) {
      for (const char *name; pid < 0 && (name = spawn_next(c, &at));) {
        if (name[0] != '/') break;
        int e = posix_spawn(&pid, name, &acts, &attr, c->argv, envp);
        if (e != 0) pid = -1;
        if (e != 0 && e != ENOENT && e != ENOTDIR && e != EACCES) break;
      }
    }
  }
  for (int k = 0; k < n; k++) close(held[k]);
  posix_spawn_file_actions_destroy(&acts);
  posix_spawnattr_destroy(&attr);
  return pid;
}
#endif
#endif

static int spawn_extra_strings(int flags) {
  return ((flags & SPAWN_CWD) != 0) + ((flags & SPAWN_PROGRAM) != 0) + ((flags & SPAWN_USER) != 0) + ((flags & SPAWN_FDS) != 0);
}

/* The one process start. `*_spec`: stream mode in the low byte (0 inherit, 1 /dev/null, 2 pipe,
   3 file: read for stdin, created and truncated for stdout and stderr, 4 file appended (not stdin),
   5 a descriptor of ours in bits 8.. (a duplicate), 6 stderr only: the same as stdout), `flags`:
   1 new session, 2 new process group, 4 the environment is only the given entries, 8 a working
   directory, 32 the program to run is not argv[0], 64 another user, 128 further descriptors, 256 a new
   session whose terminal is the child's stdin. `in` = argc
   argument strings, envc `NAME=value` strings, the directory when flag 8, the program when 32, `uid gid`
   when 64, `to from to from ...` when 128 (the child's number, then ours; decimal), then the path of each
   stream of mode 3 or 4, in stream order, all NUL-terminated. On failure
   -errno and out = u32 stage (SP_*: which step, 10 + n a stream's file or descriptor), the child
   already reaped; else the pid and out = our ends of the three pipes, as ec_spawn.
   `ns` (ec_spawn_ns; 0 for ec_spawn_ex): the namespace kinds the child leaves ours for before
   anything else (unshare), plus 256: in a new user namespace it is user and group 0 (else it
   keeps its ids); the child writes its own one-id maps. Stages 24 (unshare) and 25 (the maps). */
static int64_t spawn_impl(int32_t in_spec, int32_t out_spec, int32_t err_spec, int32_t flags, int32_t argc, int32_t envc, int32_t ns) {
  int32_t spec[3] = {in_spec, out_spec, err_spec};
  int mode[3], sfd[3];
  out_len = 0;
  if (argc < 1 || envc < 0 || flags < 0 || (flags & ~(15 | SPAWN_PROGRAM | SPAWN_USER | SPAWN_FDS | SPAWN_TERMINAL | SPAWN_UNQUOTED))) return -EINVAL;
  if (ns < 0 || ns > (EC_NS_ALL | 256) || ((ns & 256) && !(ns & 1))) return -EINVAL;
#if defined(EC_LINUX_SETUP)
  char umap[48] = "", gmap[48] = "";
  if (ns & 1) { /* made before the fork: snprintf is not for the child */
    unsigned uid = (unsigned)geteuid(), gid = (unsigned)getegid();
    snprintf(umap, sizeof umap, "%u %u 1", (ns & 256) ? 0u : uid, uid);
    snprintf(gmap, sizeof gmap, "%u %u 1", (ns & 256) ? 0u : gid, gid);
  }
#else
  if (ns) return -ENOSYS;
#endif
  if (argc > SPAWN_MAX_STRINGS || envc > SPAWN_MAX_STRINGS) return -EINVAL; /* nstr below cannot overflow */
  int nstr = argc + envc + spawn_extra_strings(flags);
  for (int k = 0; k < 3; k++) {
    if (spec[k] < 0) return -EINVAL;
    mode[k] = spec[k] & SPAWN_MODES;
    sfd[k] = spec[k] >> 8;
    int top = k == 2 ? 6 : 5;
    if (mode[k] > top || (k == 0 && mode[k] == 4)) return -EINVAL;
    if (mode[k] == 3 || mode[k] == 4) nstr++;
  }
  if (!arg(nstr - 1) || arg(nstr)) return -EINVAL;
  char **argv = calloc((size_t)argc + 1, sizeof *argv);
  const char **ent = calloc((size_t)envc + 1, sizeof *ent);
  if (!argv || !ent) {
    free(argv);
    free(ent);
    return -ENOMEM;
  }
  for (int k = 0; k < argc; k++) argv[k] = (char *)arg(k);
  for (int k = 0; k < envc; k++) {
    ent[k] = arg(argc + k);
    if (ent[k][0] == '=' || !strchr(ent[k], '=')) {
      free(argv);
      free(ent);
      return -EINVAL;
    }
  }
  int next = argc + envc;
  const char *cwd = (flags & SPAWN_CWD) ? arg(next++) : NULL;
  const char *prog = (flags & SPAWN_PROGRAM) ? arg(next++) : argv[0];
  uint32_t ids[2] = {0, 0}, fds[2 * SPAWN_MAX_FDS];
  int nfds = 0, low = 3; /* what the child still needs is moved to `low` or above */
  int bad = (flags & SPAWN_USER) && (spawn_numbers(arg(next++), ids, 2) != 2 || ids[0] == UINT32_MAX || ids[1] == UINT32_MAX);
  if (flags & SPAWN_FDS) {
    nfds = spawn_numbers(arg(next++), fds, 2 * SPAWN_MAX_FDS);
    if (nfds < 0 || nfds % 2) bad = 1;
    for (int k = 0; k < nfds && !bad; k += 2) {
      if (fds[k] < 3 || fds[k] > SPAWN_TOP_FD || fds[k + 1] > INT32_MAX) bad = 1;
      else if ((int)fds[k] >= low) low = (int)fds[k] + 1;
    }
  }
  if (bad) {
    free(argv);
    free(ent);
    return -EINVAL;
  }
  const char *path[3] = {NULL, NULL, NULL};
  for (int k = 0; k < 3; k++)
    if (mode[k] == 3 || mode[k] == 4) path[k] = arg(next++);
  spawn_envp envp = (envc > 0 || (flags & SPAWN_CLEAR_ENV)) ? spawn_env(flags & SPAWN_CLEAR_ENV, envc, ent) : NULL;
  free(ent);
  if ((envc > 0 || (flags & SPAWN_CLEAR_ENV)) && !envp) {
    free(argv);
    return -ENOMEM;
  }
  int p[3][2] = {{-1, -1}, {-1, -1}, {-1, -1}}, nul = -1, fsrc[3] = {-1, -1, -1};
  int64_t err = 0;
  int stage = SP_FORK;
  if (mode[0] == 2) ignore_sigpipe_once();
  for (int k = 0; k < 3 && !err; k++)
#if defined(_WIN32)
    if (mode[k] == 2 && w32_real_pipe(p[k]) != 0) err = fail();
#else
    if (mode[k] == 2 && cloexec_pipe(p[k]) != 0) err = fail();
#endif
  if (!err && (mode[0] == 1 || mode[1] == 1 || mode[2] == 1)) {
    nul = open("/dev/null", O_RDWR | O_CLOEXEC);
    if (nul < 0) err = fail();
  }
  for (int k = 0; k < 3 && !err; k++) {
    if (mode[k] == 3 || mode[k] == 4) {
      int of = k == 0 ? O_RDONLY : O_WRONLY | O_CREAT | (mode[k] == 4 ? O_APPEND : O_TRUNC);
      do fsrc[k] = open(path[k], of | O_CLOEXEC, 0666); while (fsrc[k] < 0 && errno == EINTR);
      if (fsrc[k] < 0) {
        err = fail();
        stage = SP_OPEN + k;
      }
    } else if (mode[k] == 5 && fcntl(sfd[k], F_GETFD) < 0) {
      err = fail();
      stage = SP_OPEN + k;
    }
  }
  for (int k = 1; k < nfds && !err; k += 2)
    if (fcntl((int)fds[k], F_GETFD) < 0) {
      err = fail();
      stage = SP_FDS;
    }
#if !defined(_WIN32)
  if (!err && (flags & SPAWN_UNQUOTED)) {
    err = -ENOSYS;
    stage = SP_UNQUOTED;
  }
#endif
#if defined(_WIN32)
  if (!err && (flags & SPAWN_USER)) {
    err = -ENOSYS;
    stage = SP_USER;
  }
  (void)low;
  int64_t pid = -1;
  if (!err) {
    int src[3];
    for (int k = 0; k < 3; k++)
      src[k] = mode[k] == 0 ? k : mode[k] == 1 ? nul : mode[k] == 2 ? p[k][k == 0 ? 0 : 1] : mode[k] == 5 ? sfd[k] : mode[k] == 6 ? src[1] : fsrc[k];
    pid = w32_spawn(prog, argc, argv, cwd, envp, src, fds, nfds, (flags & SPAWN_NEW_GROUP) != 0, (flags & SPAWN_NEW_SESSION) != 0,
                    (flags & SPAWN_TERMINAL) != 0, (flags & SPAWN_UNQUOTED) != 0, &stage);
    if (pid < 0) err = fail();
  }
#else
  int xp[2] = {-1, -1};
  pid_t pid = -1;
  struct spawn_child c = {.prog = prog, .argv = argv, .envp = envp, .cwd = cwd, .flags = flags, .low = low, .fds = fds, .nfds = nfds, .ids = ids, .ns = ns};
#if defined(EC_LINUX_SETUP)
  c.umap = umap;
  c.gmap = gmap;
#endif
  for (int k = 0; k < 3; k++) {
    c.mode[k] = mode[k];
    c.src[k] = mode[k] == 2 ? p[k][k == 0 ? 0 : 1] : mode[k] == 1 ? nul : (mode[k] == 3 || mode[k] == 4) ? fsrc[k] : mode[k] == 5 ? sfd[k] : -1;
  }
  if (!err) {
    fflush(stdout);
    fflush(stderr);
    if (!spawn_path(&c)) err = -ENOMEM;
  }
#if defined(__APPLE__)
  if (!err) pid = spawn_quick(&c);
#endif
  if (!err && pid < 0 && cloexec_pipe(xp) != 0) err = fail();
  if (!err && pid < 0) {
    c.report = xp[1];
    sigset_t oldmask;
    block_signals(&oldmask);
    pid = spawn_start(&c);
    int e = errno;
    restore_signals(&oldmask);
    errno = e;
    if (pid < 0) err = fail();
  }
  free(c.room);
#endif
  free(argv);
  free(envp);
  close_fd(&nul);
  close_fd(&p[0][0]);
  close_fd(&p[1][1]);
  close_fd(&p[2][1]);
  for (int k = 0; k < 3; k++) close_fd(&fsrc[k]);
#if !defined(_WIN32)
  close_fd(&xp[1]);
  if (!err && xp[0] >= 0) {
    int rep[2] = {0, 0};
    ssize_t got;
    do got = read(xp[0], rep, sizeof rep); while (got < 0 && errno == EINTR);
    if (got > 0) { /* the child failed before or at exec and has exited */
      int st;
      while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
      err = got == (ssize_t)sizeof rep && rep[1] > 0 ? -(int64_t)rep[1] : -EIO;
      stage = got == (ssize_t)sizeof rep ? rep[0] : SP_EXEC;
    }
  }
  close_fd(&xp[0]);
#endif
  if (err) {
    close_fd(&p[0][1]);
    close_fd(&p[1][0]);
    close_fd(&p[2][0]);
    out_len = 0;
    out_u32((uint32_t)stage);
    return err;
  }
  out_u32((uint32_t)p[0][1]);
  out_u32((uint32_t)p[1][0]);
  out_u32((uint32_t)p[2][0]);
  return pid;
}

EC_FN(int64_t, ec_spawn_ex, (int32_t in_spec, int32_t out_spec, int32_t err_spec, int32_t flags, int32_t argc, int32_t envc)) {
  return spawn_impl(in_spec, out_spec, err_spec, flags, argc, envc, 0);
}

/* ec_spawn_ex with the child in new namespaces (`ns`, above). -ENOSYS where there are none. */
EC_FN(int64_t, ec_spawn_ns, (int32_t in_spec, int32_t out_spec, int32_t err_spec, int32_t flags, int32_t argc, int32_t envc, int32_t ns)) {
  return spawn_impl(in_spec, out_spec, err_spec, flags, argc, envc, ns);
}

/* The calling thread leaves the namespaces of `kinds` for new ones (unshare(2)). */
EC_FN(int64_t, ec_unshare, (int32_t kinds)) {
  if (kinds <= 0 || kinds > EC_NS_ALL) return -EINVAL;
#if defined(EC_LINUX_SETUP)
  return unshare(ns_clone_flags(kinds)) < 0 ? fail() : 0;
#else
  return -ENOSYS;
#endif
}

/* The calling thread joins the namespace `fd` refers to (setns(2)); `kind` 0 for any kind, or the
   one kind it must be. */
EC_FN(int64_t, ec_setns, (int32_t fd, int32_t kind)) {
  if (fd < 0 || kind < 0 || kind > EC_NS_ALL || (kind & (kind - 1))) return -EINVAL;
#if defined(EC_LINUX_SETUP)
  return setns(fd, ns_clone_flags(kind)) < 0 ? fail() : 0;
#else
  return -ENOSYS;
#endif
}

#if defined(EC_LINUX_SETUP)
#include "platform/linux/namespace_jobs.inc"
#endif

/* A netlink socket of `protocol` (0 is rtnetlink), bound, with the kernel as its peer; made in
   network namespace `nsfd` when that is >= 0. Written with ec_sock_send, read with ec_sock_recv. */
EC_FN(int64_t, ec_netlink_open, (int32_t protocol, int32_t nsfd)) {
  if (protocol < 0 || protocol > 31) return -EINVAL;
#if defined(EC_LINUX_SETUP)
  struct ns_job j = {NSJOB_NETLINK, nsfd, protocol, 0, 0, "", 0};
  return ns_job_run(&j);
#else
  (void)nsfd;
  return -ENOSYS;
#endif
}

/* The three calls a netlink conversation needs after ec_netlink_open, under their own names so that
   core/osadmin.ei can bind them (an Eider module can't bind a C function another module binds). */
EC_FN(int64_t, ec_netlink_send, (int32_t fd)) { return ec_sock_send(fd); }
EC_FN(int64_t, ec_netlink_recv, (int32_t fd, int64_t max)) { return ec_sock_recv(fd, max, 0); }
EC_FN(int64_t, ec_netlink_close, (int32_t fd)) { return ec_fd_close(fd); }

/* ec_sock_open in network namespace `nsfd`. */
EC_FN(int64_t, ec_sock_open_in, (int32_t nsfd, int32_t family, int32_t type, int32_t nonblock)) {
  if (nsfd < 0) return -EBADF;
#if defined(EC_LINUX_SETUP)
  struct ns_job j = {NSJOB_SOCK, nsfd, family, type, nonblock, "", 0};
  return ns_job_run(&j);
#else
  (void)family;
  (void)type;
  (void)nonblock;
  return -ENOSYS;
#endif
}

/* Open /dev/net/tun and attach to (or create) the interface named in[0] (tun_open's flags), in
   network namespace `nsfd` when that is >= 0. The descriptor; out = the interface's name. */
EC_FN(int64_t, ec_tun_open, (int32_t flags, int32_t nsfd)) {
  out_len = 0;
  if (flags < 0 || flags > 63) return -EINVAL;
#if defined(EC_LINUX_SETUP)
  const char *n = arg(0);
  size_t len = n ? strlen(n) : 0;
  if (len != in_len || len >= IFNAMSIZ) return -EINVAL; /* one name, no NUL inside, short enough */
  struct ns_job j = {NSJOB_TUN, nsfd, flags, 0, 0, "", 0};
  if (len) memcpy(j.name, n, len);
  int64_t r = ns_job_run(&j);
  if (r >= 0) out_put(j.name, strlen(j.name));
  return r;
#else
  (void)nsfd;
  return -ENOSYS;
#endif
}

/* Whether the interface of tun descriptor `fd` stays when its last descriptor closes. */
EC_FN(int64_t, ec_tun_persist, (int32_t fd, int32_t on)) {
#if defined(EC_LINUX_SETUP)
  return ioctl(fd, TUNSETPERSIST, (unsigned long)(on ? 1 : 0)) < 0 ? fail() : 0;
#else
  (void)fd;
  (void)on;
  return -ENOSYS;
#endif
}

/* Start in = argv (searched on PATH). in_mode/out_mode/err_mode for the child's 0/1/2:
   0 inherit, 1 /dev/null, 2 a pipe. Returns the pid; out = our ends of the three pipes (4
   bytes LE each, -1 where not a pipe), close-on-exec and blocking. ec_spawn_ex with no options. */
EC_FN(int64_t, ec_spawn, (int32_t in_mode, int32_t out_mode, int32_t err_mode)) {
  out_len = 0;
  if (in_len == 0) return -EINVAL;
  int32_t mode[3] = {in_mode, out_mode, err_mode};
  for (int k = 0; k < 3; k++)
    if (mode[k] < 0 || mode[k] > 2) return -EINVAL;
  int argc = 0;
  while (arg(argc)) argc++;
  int64_t r = ec_spawn_ex(in_mode, out_mode, err_mode, 0, argc, 0);
  if (r < 0) out_len = 0;
  return r;
}

/* The one run: the child is started by ec_spawn_ex (so it has the same options: environment,
   directory, session), its stdout/stderr are collected, `sdata` is fed to its stdin when `has_in`
   (then closed), and it is reaped; contract in ABI.md "Running a program". `in` holds the strings
   ec_spawn_ex takes (NUL-separated). */
static int64_t run_impl(int out_mode, int err_mode, int64_t timeout_ms, int64_t max_out, int flags, int argc, int envc, int has_in, const unsigned char *sdata, size_t slen) {
  int64_t own = timeout_ms > 0 ? ms_to_ns(timeout_ms) : -1;
  int cut = until_cut(&own); /* the deadline of the calling code is a time limit like the call's own */
  if (cut < 0) return cut;
  if (cut) timeout_ms = (own + 999999) / 1000000;
  int scoped = ei_scope_now() != 0, stopped = 0; /* a stop ends the child as the time limit does, and is looked for every 10 ms */
  int limited = timeout_ms > 0, grouped = limited || max_out > 0, over = 0;
  if (timeout_ms > 1000000000000) timeout_ms = 1000000000000; /* ~31 years: no overflow */
  int64_t deadline = limited ? now_ms() + timeout_ms : 0;
  /* a limit puts the child in its own group, so it reaches `sh -c` pipelines and other
     grandchildren; without one the child stays in ours (terminal job control works as usual) */
  int64_t sp = ec_spawn_ex(has_in ? 2 : 0, out_mode ? 2 : 0, err_mode ? 2 : 0, (flags & ~16) | (grouped ? SPAWN_NEW_GROUP : 0), argc, envc);
  if (sp < 0) return sp; /* out = the failed step (ec_spawn_ex) */
  pid_t pid = (pid_t)sp;
  int ip = -1, op = -1, ep = -1;
  if (out_len >= 12) {
    ip = (int)le32_at(out_p);
    op = (int)le32_at(out_p + 4);
    ep = (int)le32_at(out_p + 8);
  }
#if !defined(_WIN32)
  if (grouped) setpgid(pid, pid); /* also here, so the group exists whichever runs first */
#endif
  size_t soff = 0;
  if (ip >= 0) {
    int fl = fcntl(ip, F_GETFL);
    if (fl >= 0) fcntl(ip, F_SETFL, fl | O_NONBLOCK);
    if (slen == 0) close_fd(&ip); /* nothing to feed: the child sees end of input at once */
  }
  int status = 0, reaped = 0, stage = 0; /* stage: 0 running, 1 TERM sent, 2 KILL sent */
  int64_t err = 0;
  out_len = 0;
  out_put("\0\0\0\0\0\0\0\0", 8);
  unsigned char *eb = NULL;
  size_t elen = 0, ecap = 0;
  char buf[65536];
  for (;;) {
    struct pollfd pf[3];
    nfds_t n = 0;
    if (op >= 0) { pf[n].fd = op; pf[n].events = POLLIN; pf[n].revents = 0; n++; }
    if (ep >= 0) { pf[n].fd = ep; pf[n].events = POLLIN; pf[n].revents = 0; n++; }
    if (ip >= 0) { pf[n].fd = ip; pf[n].events = POLLOUT; pf[n].revents = 0; n++; }
    if (scoped && !stopped && ei_stopped()) {
      stopped = limited = 1;
      if (stage == 0) deadline = now_ms();
    }
    if (n == 0 && !limited && !scoped) break; /* all pipes closed: the blocking reap below */
    if (n == 0) {                   /* the child closed its pipes; it may still be running */
      pid_t w = waitpid(pid, &status, WNOHANG);
      if (w == pid) { reaped = 1; break; }
      if (w < 0 && errno != EINTR) { err = fail(); break; }
    }
    int wait_ms = -1;
    if (limited) {
      int64_t now = now_ms(), left = deadline - now;
      if (left <= 0) {
        if (stage == 2) break; /* give up on the pipes; the child got SIGKILL */
        int sig = stage == 0 ? SIGTERM : SIGKILL;
        if (kill(-pid, sig) != 0) kill(pid, sig);
        stage++;
        deadline = now + EC_RUN_GRACE_MS;
        continue;
      }
      int64_t cap = n == 0 ? 10 : 1000000; /* without pipes, poll the child every 10 ms */
      wait_ms = (int)(left < cap ? left : cap);
    }
    if (scoped && !stopped && (wait_ms < 0 || wait_ms > 10)) wait_ms = 10;
    if (n == 0) {
      if (poll(pf, 0, wait_ms) < 0 && errno != EINTR) { err = fail(); break; }
      continue;
    }
    if (poll(pf, n, wait_ms) < 0) {
      if (errno == EINTR) continue;
      err = fail();
      break;
    }
    for (nfds_t i = 0; i < n; i++) {
      if (!pf[i].revents) continue;
      if (pf[i].fd == ip) { /* the child's stdin: feed what is left; done or closed by it: close ours */
        size_t chunk = slen - soff < sizeof buf ? slen - soff : sizeof buf;
        ssize_t w = write(ip, sdata + soff, chunk);
        if (w < 0 && (errno == EINTR || errno == EAGAIN)) continue;
        if (w < 0) { close_fd(&ip); continue; } /* EPIPE: it stopped reading; its exit status says why */
        soff += (size_t)w;
        if (soff >= slen) close_fd(&ip);
        continue;
      }
      ssize_t r = read(pf[i].fd, buf, sizeof buf);
      if (r < 0 && (errno == EINTR || errno == EAGAIN)) continue;
      int *fd = pf[i].fd == op ? &op : &ep;
      if (r <= 0) { close_fd(fd); continue; }
      if (max_out > 0) {
        int64_t room = max_out - (int64_t)(out_len - 8 + elen);
        if (r > room) {
          if (stage == 0) { /* stop it as at a deadline; what it still writes is dropped */
            over = limited = 1;
            deadline = now_ms();
          }
          r = (ssize_t)room;
          if (r == 0) continue;
        }
      }
      if (fd == &op) {
        out_put(buf, (size_t)r);
      } else {
        reserve(&eb, &ecap, elen + (size_t)r);
        memcpy(eb + elen, buf, (size_t)r);
        elen += (size_t)r;
      }
    }
  }
  close_fd(&ip);
  close_fd(&op);
  close_fd(&ep);
  if (!reaped) {
    if (err && (!grouped || kill(-pid, SIGKILL) != 0)) kill(pid, SIGKILL);
    pid_t w;
    while ((w = waitpid(pid, &status, 0)) < 0 && errno == EINTR) {}
    if (w < 0 && !err) err = fail();
  }
  if (err) {
    free(eb);
    return err;
  }
  uint64_t olen = (uint64_t)(out_len - 8);
  for (int i = 0; i < 8; i++) out_p[i] = (unsigned char)(olen >> (8 * i));
  out_put(eb, elen);
  free(eb);
  if (stopped && stage > 0) return -EINTR;
  if (over) return EC_RUN_TOO_MUCH;
  if (stage > 0) return EC_RUN_TIMEOUT;
  return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
}

/* Run argv = in[0..] (searched on PATH); contract in ABI.md "Running a program".
   out_mode / err_mode: 0 inherit, 1 capture. timeout_ms > 0: SIGTERM the child's process
   group at the deadline, SIGKILL after EC_RUN_GRACE_MS. Returns the exit code, 128+signal,
   EC_RUN_TIMEOUT, or -errno. out = 8-byte little-endian stdout length, stdout, stderr. */
EC_FN(int64_t, ec_run, (int32_t out_mode, int32_t err_mode, int64_t timeout_ms)) {
  if (in_len == 0 || out_mode < 0 || out_mode > 1 || err_mode < 0 || err_mode > 1) return -EINVAL;
  int argc = 0;
  while (arg(argc)) argc++;
  int64_t r = run_impl(out_mode, err_mode, timeout_ms, 0, 0, argc, 0, 0, NULL, 0);
  if (r < 0) out_len = 0;
  return r;
}

/* ec_run with the options of ec_spawn_ex: its flags but 2, and 16 the child's stdin is the data at the end
   of `in` (else it is ours). max_out > 0: at more captured bytes than that (both streams together) the child
   is stopped as at a deadline, the result is EC_RUN_TOO_MUCH and out has the first max_out.
   `in` = the strings of ec_spawn_ex without files, each followed by
   NUL, then (flag 16) the stdin bytes to the end. On a failure to start: `-errno` and out = the step
   (ec_spawn_ex); otherwise as ec_run. A child that does not read all its input, or exits first, is not
   an error: its exit status is the result. */
EC_FN(int64_t, ec_run_ex, (int32_t out_mode, int32_t err_mode, int64_t timeout_ms, int64_t max_out, int32_t flags, int32_t argc, int32_t envc)) {
  out_len = 0;
  if (out_mode < 0 || out_mode > 1 || err_mode < 0 || err_mode > 1 || argc < 1 || envc < 0) return -EINVAL;
  if (argc > SPAWN_MAX_STRINGS || envc > SPAWN_MAX_STRINGS) return -EINVAL;
  if (max_out < 0 || flags < 0 || (flags & ~(SPAWN_NEW_SESSION | SPAWN_CLEAR_ENV | SPAWN_CWD | 16 | SPAWN_PROGRAM | SPAWN_USER | SPAWN_FDS | SPAWN_UNQUOTED))) return -EINVAL;
  int nstr = argc + envc + spawn_extra_strings(flags);
  size_t pos = 0;
  for (int k = 0; k < nstr; k++) { /* past the NUL that ends each string */
    while (pos < in_len && in_p[pos]) pos++;
    if (pos >= in_len) return -EINVAL;
    pos++;
  }
  size_t slen = (flags & 16) ? in_len - pos : 0;
  if (!(flags & 16) && pos != in_len) return -EINVAL;
  unsigned char *data = NULL;
  if (slen) {
    data = malloc(slen);
    if (!data) return -ENOMEM;
    memcpy(data, in_p + pos, slen);
  }
  in_len = pos - 1; /* the strings as ec_spawn_ex takes them: separated, none after the last */
  in_p[in_len] = 0;
  int64_t r = run_impl(out_mode, err_mode, timeout_ms, max_out, flags, argc, envc, (flags & 16) != 0, data, slen);
  free(data);
  return r;
}

#if defined(_WIN32)
/* A process group is what ec_spawn_ex starts; a process cannot move to another one. */
EC_FN(int64_t, ec_setsid, (void)) { return -ENOSYS; }
EC_FN(int64_t, ec_setpgid, (int32_t pid, int32_t pgid)) {
  (void)pid;
  (void)pgid;
  return -ENOSYS;
}
#else
/* setsid(2): this process leads a new session and group; the new id. */
EC_FN(int64_t, ec_setsid, (void)) {
  pid_t r = setsid();
  return r < 0 ? fail() : (int64_t)r;
}

/* setpgid(2): process pid (0: this one) joins group pgid (0: its own pid). */
EC_FN(int64_t, ec_setpgid, (int32_t pid, int32_t pgid)) { return setpgid((pid_t)pid, (pid_t)pgid) == 0 ? 0 : fail(); }

#endif

/* getpgid(2): the group of pid (0: this process). */
EC_FN(int64_t, ec_getpgid, (int32_t pid)) {
  pid_t r = getpgid((pid_t)pid);
  return r < 0 ? fail() : (int64_t)r;
}

/* waitpid(pid) (pid -1: any child). 0..255 exit code, 256 + Eider signal number if a signal
   killed it, -EAGAIN if nohang != 0 and it is still running. out = the reaped pid (4 bytes
   LE). EINTR is retried. */
static int64_t wait_raw(int32_t pid, int32_t nohang) {
  int st = 0;
  pid_t r;
  out_len = 0;
  do r = waitpid((pid_t)pid, &st, nohang ? WNOHANG : 0); while (r < 0 && errno == EINTR);
  if (r < 0) return fail();
  if (r == 0) return -EAGAIN;
  out_u32((uint32_t)r);
  if (WIFEXITED(st)) return WEXITSTATUS(st);
  return 256 + sig_portable(WTERMSIG(st));
}

/* ... with the deadline of the calling code: -ETIMEDOUT then, and the child goes on. The system has no wait for a child
   with a time limit on every platform, so this one looks again and again, at most 10 ms apart. */
EC_FN(int64_t, ec_wait, (int32_t pid, int32_t nohang)) {
  if (nohang || (ei_until() == INT64_MAX && !ei_scope_now())) return wait_raw(pid, nohang);
  for (int64_t step = 200000;; step = step < 5000000 ? step * 2 : 10000000) {
    int64_t r = wait_raw(pid, 1);
    if (r != -EAGAIN) return r;
    int64_t ns = step;
    int cut = until_cut(&ns);
    if (cut < 0) return cut;
    sleep_raw(ns);
  }
}

/* kill(2) with an Eider signal number (0: only check that pid exists). */
EC_FN(int64_t, ec_kill, (int32_t pid, int32_t sig)) {
  int n = sig_native(sig);
  if (n < 0) return -EINVAL;
  return kill((pid_t)pid, n) == 0 ? 0 : fail();
}

EC_FN(int64_t, ec_getpid, (void)) { return (int64_t)getpid(); }

// ---- atomic cells (ABI.md "Atomic cells")
//
// A cell is a 64-bit integer that every thread may read and change with atomic operations.
// Eider holds it by a handle, never a pointer: (generation << 32) | index, always > 0. Cells
// live in chunks that are allocated once and never freed or moved, so an operation on any
// handle touches valid memory; a handle whose generation doesn't match its cell (freed, or
// never made) ends the process with a runtime error rather than reading another cell.
// The generation is odd while the cell is in use and even while it is free; a slot whose
// generation would no longer fit 31 bits is retired instead of reused.

#define EC_CELL_CHUNK 4096
#define EC_CELL_CHUNKS 4096 /* at most 16M cells at once */

typedef struct {
  _Atomic(int64_t) v;
  _Atomic(uint32_t) gen;
  uint32_t next_free; /* under cell_mu, while free */
} ec_cell;

static ec_cell *_Atomic cell_chunks[EC_CELL_CHUNKS];
static pthread_mutex_t cell_mu = PTHREAD_MUTEX_INITIALIZER;
static uint32_t cell_used;           /* slots handed out so far (under cell_mu) */
static uint32_t cell_free = UINT32_MAX; /* free list head (under cell_mu) */

static memory_order cell_mo_rmw(int32_t o) {
  return o == 0 ? memory_order_relaxed : o == 1 ? memory_order_acquire : o == 2 ? memory_order_release
       : o == 3 ? memory_order_acq_rel : memory_order_seq_cst;
}
static memory_order cell_mo_load(int32_t o) {
  return o == 0 ? memory_order_relaxed : o == 1 ? memory_order_acquire : memory_order_seq_cst;
}
static memory_order cell_mo_store(int32_t o) {
  return o == 0 ? memory_order_relaxed : o == 2 ? memory_order_release : memory_order_seq_cst;
}
static memory_order cell_mo_fail(int32_t o) {
  return o == 0 || o == 2 ? memory_order_relaxed : o == 1 || o == 3 ? memory_order_acquire : memory_order_seq_cst;
}

static ec_cell *cell_slot(uint32_t i) {
  ec_cell *c = atomic_load_explicit(&cell_chunks[i / EC_CELL_CHUNK], memory_order_acquire);
  return c ? &c[i % EC_CELL_CHUNK] : NULL;
}

/* The cell of handle h, or the end of the process. */
static ec_cell *cell_of(int64_t h) {
  ec_cell *c = NULL;
  if (h > 0) {
    uint32_t i = (uint32_t)(h & 0xffffffff), g = (uint32_t)(h >> 32);
    if (i / EC_CELL_CHUNK < EC_CELL_CHUNKS) c = cell_slot(i);
    if (c && (atomic_load_explicit(&c->gen, memory_order_acquire) != g || !(g & 1))) c = NULL; /* an odd generation: in use */
  }
  if (!c) {
    fflush(stdout);
    fputs("eider: runtime error: invalid atomic handle (freed, or not made by atomic.new)\n", stderr);
    exit(101);
  }
  return c;
}

/* A new cell holding v: its handle (> 0), or -ENOMEM. */
EC_FN(int64_t, ec_atomic_new, (int64_t v)) {
  pthread_mutex_lock(&cell_mu);
  uint32_t i;
  ec_cell *c;
  if (cell_free != UINT32_MAX) {
    i = cell_free;
    c = cell_slot(i);
    cell_free = c->next_free;
  } else {
    if (cell_used == (uint32_t)EC_CELL_CHUNK * EC_CELL_CHUNKS) {
      pthread_mutex_unlock(&cell_mu);
      return -ENOMEM;
    }
    i = cell_used;
    c = cell_slot(i);
    if (!c) {
      ec_cell *chunk = calloc(EC_CELL_CHUNK, sizeof *chunk);
      if (!chunk) {
        pthread_mutex_unlock(&cell_mu);
        return -ENOMEM;
      }
      for (uint32_t k = 0; k < EC_CELL_CHUNK; k++) {
        atomic_init(&chunk[k].v, 0);
        atomic_init(&chunk[k].gen, 0);
      }
      atomic_store_explicit(&cell_chunks[i / EC_CELL_CHUNK], chunk, memory_order_release);
      c = &chunk[i % EC_CELL_CHUNK];
    }
    cell_used++;
  }
  atomic_store_explicit(&c->v, v, memory_order_relaxed);
  uint32_t g = atomic_load_explicit(&c->gen, memory_order_relaxed) + 1; /* even -> odd: in use */
  atomic_store_explicit(&c->gen, g, memory_order_release);
  pthread_mutex_unlock(&cell_mu);
  return (int64_t)((uint64_t)g << 32 | i);
}

/* Frees the cell of h: 0, or -EINVAL if h is not a cell in use (nothing changes). */
EC_FN(int64_t, ec_atomic_free, (int64_t h)) {
  if (h <= 0) return -EINVAL;
  uint32_t i = (uint32_t)(h & 0xffffffff), g = (uint32_t)(h >> 32);
  if (i / EC_CELL_CHUNK >= EC_CELL_CHUNKS) return -EINVAL;
  pthread_mutex_lock(&cell_mu);
  ec_cell *c = i < cell_used ? cell_slot(i) : NULL;
  if (!c || atomic_load_explicit(&c->gen, memory_order_relaxed) != g || !(g & 1)) { /* odd: in use; a free slot's even generation is not a handle */
    pthread_mutex_unlock(&cell_mu);
    return -EINVAL;
  }
  atomic_store_explicit(&c->gen, g + 1, memory_order_release); /* odd -> even: free */
  if (g + 1 < 0x7ffffffe) {                                   /* else retired */
    c->next_free = cell_free;
    cell_free = i;
  }
  pthread_mutex_unlock(&cell_mu);
  return 0;
}

/* order (here and below): 0 relaxed, 1 acquire, 2 release, 3 acquire-release, 4 sequentially
   consistent; one that doesn't apply to the operation, or an unknown number, is sequentially
   consistent. */
EC_FN(int64_t, ec_atomic_load, (int64_t h, int32_t order)) {
  return atomic_load_explicit(&cell_of(h)->v, cell_mo_load(order));
}

EC_FN(int64_t, ec_atomic_store, (int64_t h, int64_t v, int32_t order)) {
  atomic_store_explicit(&cell_of(h)->v, v, cell_mo_store(order));
  return 0;
}

/* The previous value; the cell becomes v. */
EC_FN(int64_t, ec_atomic_swap, (int64_t h, int64_t v, int32_t order)) {
  return atomic_exchange_explicit(&cell_of(h)->v, v, cell_mo_rmw(order));
}

/* The previous value; the cell becomes previous + n, wrapping (two's complement). */
EC_FN(int64_t, ec_atomic_add, (int64_t h, int64_t n, int32_t order)) {
  return atomic_fetch_add_explicit(&cell_of(h)->v, n, cell_mo_rmw(order));
}

/* If the cell holds expected it becomes desired. The value it held (== expected: done). */
EC_FN(int64_t, ec_atomic_cas, (int64_t h, int64_t expected, int64_t desired, int32_t order)) {
  int64_t e = expected;
  atomic_compare_exchange_strong_explicit(&cell_of(h)->v, &e, desired, cell_mo_rmw(order), cell_mo_fail(order));
  return e;
}

/* ---- profiling control (core/ABI.md "Profiling"). A program built with `--profile` links the
   runtime's profiler (core/eider_prof.c), which registers itself here when it starts; any
   other program has no profiler, and every call answers -ENOSYS. The core does no profiling
   itself: it forwards the call and the input buffer (a path, a label's key and value). */
typedef int64_t (*ec_prof_fn)(int32_t op, int64_t arg, const unsigned char *in, size_t len);
_Atomic(ec_prof_fn) ec_prof_hook;

EC_FN(int64_t, ec_prof, (int32_t op, int64_t arg)) {
  ec_prof_fn h = atomic_load(&ec_prof_hook);
  if (!h) return -ENOSYS;
  reserve(&in_p, &in_cap, 1);
  in_p[in_len] = 0;
  return h(op, arg, in_p, in_len);
}

/* ---- math (core/ABI.md "Math"): one libm call each, on doubles; no state, no buffers, no
   errors (a domain error is a NaN, an overflow an infinity: IEEE). std/math is built on these
   and on the bit casts below. libm is a weak reference here: a program that never calls
   std/math (the seed's cc-only bootstrap, a C consumer of an Eider library's .a) links without
   -lm, and `eiderc build` adds it for every Eider program. */
/* A static link takes no archive member for a weak reference, so there every function would be
   missing (#284): with EC_STATIC_LIBM (`eiderc build` defines it for a
   static link: --target, or -static in EIDER_CFLAGS) the references are ordinary ones, and the
   link needs -lm. */
#if defined(EC_STATIC_LIBM) || defined(_WIN32) /* (the UCRT, which every program has, holds libm) */
#define EC_LIBM(f) 1
#define no_libm() 0.0 /* (never called) */
#else
#define EC_LIBM(f) f
/* Without libm there is no right answer, and a wrong one must not pass for a result. */
__attribute__((noreturn, cold, noinline)) static double no_libm(void) {
  fflush(stdout);
  fputs("eider_core: a math function was called, but the program was linked without the C math library: link it with -Wl,--no-as-needed -lm\n", stderr);
  exit(101);
}
#pragma weak sqrt
#pragma weak cbrt
#pragma weak exp
#pragma weak exp2
#pragma weak expm1
#pragma weak log
#pragma weak log2
#pragma weak log10
#pragma weak log1p
#pragma weak sin
#pragma weak cos
#pragma weak tan
#pragma weak asin
#pragma weak acos
#pragma weak atan
#pragma weak sinh
#pragma weak cosh
#pragma weak tanh
#pragma weak asinh
#pragma weak acosh
#pragma weak atanh
#pragma weak floor
#pragma weak ceil
#pragma weak trunc
#pragma weak round
#pragma weak rint
#pragma weak pow
#pragma weak atan2
#pragma weak hypot
#pragma weak fmod
#pragma weak fma
#endif
EC_FN(double, ec_m_sqrt, (double x)) { return EC_LIBM(sqrt) ? sqrt(x) : no_libm(); }
EC_FN(double, ec_m_cbrt, (double x)) { return EC_LIBM(cbrt) ? cbrt(x) : no_libm(); }
EC_FN(double, ec_m_exp, (double x)) { return EC_LIBM(exp) ? exp(x) : no_libm(); }
EC_FN(double, ec_m_exp2, (double x)) { return EC_LIBM(exp2) ? exp2(x) : no_libm(); }
EC_FN(double, ec_m_expm1, (double x)) { return EC_LIBM(expm1) ? expm1(x) : no_libm(); }
EC_FN(double, ec_m_log, (double x)) { return EC_LIBM(log) ? log(x) : no_libm(); }
EC_FN(double, ec_m_log2, (double x)) { return EC_LIBM(log2) ? log2(x) : no_libm(); }
EC_FN(double, ec_m_log10, (double x)) { return EC_LIBM(log10) ? log10(x) : no_libm(); }
EC_FN(double, ec_m_log1p, (double x)) { return EC_LIBM(log1p) ? log1p(x) : no_libm(); }
EC_FN(double, ec_m_sin, (double x)) { return EC_LIBM(sin) ? sin(x) : no_libm(); }
EC_FN(double, ec_m_cos, (double x)) { return EC_LIBM(cos) ? cos(x) : no_libm(); }
EC_FN(double, ec_m_tan, (double x)) { return EC_LIBM(tan) ? tan(x) : no_libm(); }
EC_FN(double, ec_m_asin, (double x)) { return EC_LIBM(asin) ? asin(x) : no_libm(); }
EC_FN(double, ec_m_acos, (double x)) { return EC_LIBM(acos) ? acos(x) : no_libm(); }
EC_FN(double, ec_m_atan, (double x)) { return EC_LIBM(atan) ? atan(x) : no_libm(); }
EC_FN(double, ec_m_sinh, (double x)) { return EC_LIBM(sinh) ? sinh(x) : no_libm(); }
EC_FN(double, ec_m_cosh, (double x)) { return EC_LIBM(cosh) ? cosh(x) : no_libm(); }
EC_FN(double, ec_m_tanh, (double x)) { return EC_LIBM(tanh) ? tanh(x) : no_libm(); }
EC_FN(double, ec_m_asinh, (double x)) { return EC_LIBM(asinh) ? asinh(x) : no_libm(); }
EC_FN(double, ec_m_acosh, (double x)) { return EC_LIBM(acosh) ? acosh(x) : no_libm(); }
EC_FN(double, ec_m_atanh, (double x)) { return EC_LIBM(atanh) ? atanh(x) : no_libm(); }
EC_FN(double, ec_m_floor, (double x)) { return EC_LIBM(floor) ? floor(x) : no_libm(); }
EC_FN(double, ec_m_ceil, (double x)) { return EC_LIBM(ceil) ? ceil(x) : no_libm(); }
EC_FN(double, ec_m_trunc, (double x)) { return EC_LIBM(trunc) ? trunc(x) : no_libm(); }
EC_FN(double, ec_m_round, (double x)) { return EC_LIBM(round) ? round(x) : no_libm(); }
EC_FN(double, ec_m_rint, (double x)) { return EC_LIBM(rint) ? rint(x) : no_libm(); }
EC_FN(double, ec_m_pow, (double x, double y)) { return EC_LIBM(pow) ? pow(x, y) : no_libm(); }
EC_FN(double, ec_m_atan2, (double x, double y)) { return EC_LIBM(atan2) ? atan2(x, y) : no_libm(); }
EC_FN(double, ec_m_hypot, (double x, double y)) { return EC_LIBM(hypot) ? hypot(x, y) : no_libm(); }
EC_FN(double, ec_m_fmod, (double x, double y)) { return EC_LIBM(fmod) ? fmod(x, y) : no_libm(); }
EC_FN(double, ec_m_fma, (double x, double y, double z)) { return EC_LIBM(fma) ? fma(x, y, z) : no_libm(); }
EC_FN(uint64_t, ec_f64_bits, (double x)) {
  uint64_t b;
  memcpy(&b, &x, 8);
  return b;
}
EC_FN(double, ec_f64_from_bits, (uint64_t b)) {
  double x;
  memcpy(&x, &b, 8);
  return x;
}
EC_FN(uint32_t, ec_f32_bits, (float x)) {
  uint32_t b;
  memcpy(&b, &x, 4);
  return b;
}
EC_FN(float, ec_f32_from_bits, (uint32_t b)) {
  float x;
  memcpy(&x, &b, 4);
  return x;
}

#include "platform/linux/sandbox.inc"
