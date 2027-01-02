// The POSIX calls eider_core.c makes, over Win32 (Windows 10 1809 and later, x86-64;
// built with a mingw-w64 clang against the UCRT). Part of eider_core.c (included there, before
// everything else), as platform/linux/sandbox.inc is. Contract: core/ABI.md "Windows".
//
// The contract of the core stays the one eider_core.c has on POSIX; this file only gives it
// descriptors (a table of our own over HANDLEs and SOCKETs: the C runtime's cannot hold a socket),
// UTF-8 paths with `/`, errno values, poll over sockets and pipes, child processes and signals.
// Every function here is static, named w32_<call>, and mapped onto the POSIX name at the end.

#define WIN32_LEAN_AND_MEAN 1
#define _FILE_OFFSET_BITS 64
#if !defined(_WIN32_WINNT) || _WIN32_WINNT < 0x0A00
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#ifndef NTDDI_VERSION
#define NTDDI_VERSION 0x0A000006 /* 1809: the POSIX rename and delete, high-resolution timers */
#endif

#include <winsock2.h>
#include <ws2tcpip.h>
#include <afunix.h>
#include <mstcpip.h>
#include <mswsock.h>
#include <iphlpapi.h>
#include <windows.h>
#include <wincrypt.h>
#include <aclapi.h>
#include <bcrypt.h>
#include <sddl.h>
#include <shellapi.h>
#include <winioctl.h>

#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <limits.h>
#include <math.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <wchar.h>

/* the system libraries, named here so that every link of the core finds them */
__asm__(".section .drectve,\"yni\"\n .ascii \" -defaultlib:ws2_32 -defaultlib:bcrypt -defaultlib:advapi32 -defaultlib:shell32 -defaultlib:crypt32 -defaultlib:iphlpapi\"\n .text\n");

// ---- constants the C library lacks (ours: they only meet functions of this file)

#ifndef O_CLOEXEC
#define O_CLOEXEC 0x1000000
#endif
#define O_NONBLOCK 0x2000000
#define O_DIRECTORY 0x4000000
#define O_NOFOLLOW 0x8000000
#define O_SYNC 0x10000000
#define O_DSYNC 0x20000000
#define F_GETFD 1
#define F_SETFD 2
#define F_GETFL 3
#define F_SETFL 4
#define F_DUPFD_CLOEXEC 5
#define FD_CLOEXEC 1
#define LOCK_SH 1
#define LOCK_EX 2
#define LOCK_UN 8
#define LOCK_NB 4
#define SHUT_RD SD_RECEIVE
#define SHUT_WR SD_SEND
#define SHUT_RDWR SD_BOTH
#define WNOHANG 1
#define WIFEXITED(s) (((s) & 0x7f) == 0)
#define WEXITSTATUS(s) (((s) >> 8) & 0xff)
#define WTERMSIG(s) ((s) & 0x7f)
#ifndef S_IFLNK
#define S_IFLNK 0xA000
#endif
#ifndef S_IFSOCK
#define S_IFSOCK 0xC000
#endif
#undef S_ISLNK
#undef S_ISSOCK
#define S_ISLNK(m) (((m) & 0xF000) == S_IFLNK)
#define S_ISSOCK(m) (((m) & 0xF000) == S_IFSOCK)
#ifndef EAI_OVERFLOW
#define EAI_OVERFLOW 99001 /* never answered here; the table of resolver statuses names it */
#endif
#ifndef EAI_SYSTEM
#define EAI_SYSTEM 99002
#endif

typedef unsigned long nfds_t;
typedef long suseconds_t;
/* Overlapped, although every call here waits: on another socket the system runs one operation at a
   time, so that a send would wait for as long as another thread waits to read. */
#define W32_SOCK_FLAGS (WSA_FLAG_OVERLAPPED | WSA_FLAG_NO_HANDLE_INHERIT)

struct w32_pollfd {
  int fd;
  short events, revents;
};
struct w32_stat {
  uint32_t st_mode;
  uint64_t st_dev, st_ino; /* the volume and the file on it */
  int64_t st_size, st_blocks;
  struct timespec st_mtim, st_atim, st_ctim, st_btim;
  uint32_t st_uid, st_gid; /* always 0: an owner is no number here */
  uint32_t st_nlink;
};
struct w32_statvfs {
  uint64_t f_frsize, f_blocks, f_bfree, f_bavail, f_files, f_ffree, f_favail;
};

// ---- errors

static int w32_errno_of(DWORD e) {
  switch (e) {
  case ERROR_SUCCESS: return 0;
  case ERROR_FILE_NOT_FOUND: case ERROR_PATH_NOT_FOUND: case ERROR_INVALID_DRIVE: case ERROR_BAD_NETPATH:
  case ERROR_BAD_NET_NAME: case ERROR_BAD_PATHNAME: case ERROR_INVALID_NAME: case ERROR_NOT_READY: case ERROR_MOD_NOT_FOUND:
    return ENOENT;
  case ERROR_ACCESS_DENIED: case ERROR_SHARING_VIOLATION: case ERROR_WRITE_PROTECT: case ERROR_CANT_ACCESS_FILE:
  case ERROR_USER_MAPPED_FILE: case ERROR_ACCESS_DISABLED_BY_POLICY: case ERROR_NETWORK_ACCESS_DENIED:
    return EACCES;
  case ERROR_PRIVILEGE_NOT_HELD: case ERROR_ELEVATION_REQUIRED: return EPERM;
  case ERROR_FILE_EXISTS: case ERROR_ALREADY_EXISTS: return EEXIST;
  case ERROR_DIR_NOT_EMPTY: return ENOTEMPTY;
  case ERROR_DIRECTORY: return ENOTDIR;
  case ERROR_TOO_MANY_OPEN_FILES: case ERROR_NO_MORE_SEARCH_HANDLES: return EMFILE;
  case ERROR_INVALID_HANDLE: case ERROR_INVALID_TARGET_HANDLE: return EBADF;
  case ERROR_NOT_ENOUGH_MEMORY: case ERROR_OUTOFMEMORY: case ERROR_COMMITMENT_LIMIT: case ERROR_NO_SYSTEM_RESOURCES: return ENOMEM;
  case ERROR_DISK_FULL: case ERROR_HANDLE_DISK_FULL: return ENOSPC;
  case ERROR_BROKEN_PIPE: case ERROR_NO_DATA: case ERROR_PIPE_NOT_CONNECTED: return EPIPE;
  case ERROR_LOCK_VIOLATION: case ERROR_PIPE_BUSY: return EAGAIN;
  case ERROR_NOT_SAME_DEVICE: return EXDEV;
  case ERROR_FILENAME_EXCED_RANGE: case ERROR_BUFFER_OVERFLOW: return ENAMETOOLONG;
  case ERROR_NOT_SUPPORTED: case ERROR_CALL_NOT_IMPLEMENTED: case ERROR_INVALID_FUNCTION: return ENOSYS;
  case ERROR_BAD_EXE_FORMAT: case ERROR_EXE_MACHINE_TYPE_MISMATCH: return ENOEXEC;
  case ERROR_CANT_RESOLVE_FILENAME: return ELOOP;
  case ERROR_INVALID_PARAMETER: case ERROR_NEGATIVE_SEEK: return EINVAL;
  case ERROR_OPERATION_ABORTED: return EINTR;
  case ERROR_SEEK_ON_DEVICE: return ESPIPE;
  case WSAEINTR: return EINTR;
  case WSAEBADF: return EBADF;
  case WSAEACCES: return EACCES;
  case WSAEFAULT: return EFAULT;
  case WSAEINVAL: return EINVAL;
  case WSAEMFILE: return EMFILE;
  case WSAEWOULDBLOCK: return EAGAIN;
  case WSAETIMEDOUT: return ETIMEDOUT;
  case WSAEINPROGRESS: return EINPROGRESS;
  case WSAEALREADY: return EALREADY;
  case WSAENOTSOCK: return ENOTSOCK;
  case WSAEDESTADDRREQ: return EDESTADDRREQ;
  case WSAEMSGSIZE: return EMSGSIZE;
  case WSAEPROTOTYPE: return EPROTOTYPE;
  case WSAENOPROTOOPT: return ENOPROTOOPT;
  case WSAEPROTONOSUPPORT: case WSAESOCKTNOSUPPORT: return EPROTONOSUPPORT;
  case WSAEOPNOTSUPP: return EOPNOTSUPP;
  case WSAEAFNOSUPPORT: case WSAEPFNOSUPPORT: return EAFNOSUPPORT;
  case WSAEADDRINUSE: return EADDRINUSE;
  case WSAEADDRNOTAVAIL: return EADDRNOTAVAIL;
  case WSAENETDOWN: return ENETDOWN;
  case WSAENETUNREACH: return ENETUNREACH;
  case WSAENETRESET: return ENETRESET;
  case WSAECONNABORTED: return ECONNABORTED;
  case WSAECONNRESET: return ECONNRESET;
  case WSAENOBUFS: return ENOBUFS;
  case WSAEISCONN: return EISCONN;
  case WSAENOTCONN: return ENOTCONN;
  case WSAESHUTDOWN: return EPIPE;
  case WSAECONNREFUSED: return ECONNREFUSED;
  case WSAEHOSTUNREACH: return EHOSTUNREACH;
  case WSAEHOSTDOWN: return EHOSTUNREACH;
  default: return EIO;
  }
}

static int w32_err(void) {
  errno = w32_errno_of(GetLastError());
  if (!errno) errno = EIO;
  return -1;
}
static int w32_sockerr(void) {
  errno = w32_errno_of((DWORD)WSAGetLastError());
  if (!errno) errno = EIO;
  return -1;
}

/* The messages the POSIX systems give for the errors the UCRT words differently. */
static const char *w32_strerror(int e) {
  switch (e) {
  case EPERM: return "Operation not permitted";
  case EACCES: return "Permission denied";
  case EIO: return "Input/output error";
  case ENOMEM: return "Cannot allocate memory";
  case EAGAIN: return "Resource temporarily unavailable";
  case EXDEV: return "Invalid cross-device link";
  case EMFILE: return "Too many open files";
  case ENOTTY: return "Inappropriate ioctl for device";
  case ESPIPE: return "Illegal seek";
  case ENOTEMPTY: return "Directory not empty";
  case ENOSYS: return "Function not implemented";
  case ENAMETOOLONG: return "File name too long";
  case EADDRINUSE: return "Address already in use";
  case EADDRNOTAVAIL: return "Cannot assign requested address";
  case EAFNOSUPPORT: return "Address family not supported by protocol";
  case ECONNABORTED: return "Software caused connection abort";
  case ECONNREFUSED: return "Connection refused";
  case ECONNRESET: return "Connection reset by peer";
  case EHOSTUNREACH: return "No route to host";
  case EINPROGRESS: return "Operation now in progress";
  case EISCONN: return "Transport endpoint is already connected";
  case ENETUNREACH: return "Network is unreachable";
  case ENOTCONN: return "Transport endpoint is not connected";
  case ENOPROTOOPT: return "Protocol not available";
  case ENOTSOCK: return "Socket operation on non-socket";
  case EOPNOTSUPP: return "Operation not supported";
  case EPROTONOSUPPORT: return "Protocol not supported";
  case ETIMEDOUT: return "Connection timed out";
  case ELOOP: return "Too many levels of symbolic links";
  case EMSGSIZE: return "Message too long";
  default: return (strerror)(e);
  }
}

// ---- text: UTF-8 outside, UTF-16 for the system

static wchar_t *w32_wide_n(const char *s, size_t n) {
  if (n > INT_MAX / 4) { errno = ENAMETOOLONG; return NULL; }
  wchar_t *w = malloc((n + 1) * sizeof *w);
  if (!w) { errno = ENOMEM; return NULL; }
  int k = n ? MultiByteToWideChar(CP_UTF8, 0, s, (int)n, w, (int)n) : 0;
  w[k] = 0;
  return w;
}
static wchar_t *w32_wide(const char *s) { return w32_wide_n(s, strlen(s)); }

static char *w32_utf8(const wchar_t *w) {
  int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
  char *s = malloc((size_t)(n > 0 ? n : 1));
  if (!s) { errno = ENOMEM; return NULL; }
  if (n <= 0 || !WideCharToMultiByte(CP_UTF8, 0, w, -1, s, n, NULL, NULL)) s[0] = 0;
  return s;
}

static void w32_slashes(char *s) {
  for (; *s; s++)
    if (*s == '\\') *s = '/';
}

/* A path for the wide functions: `/` or `\`, "/dev/null" is NUL, and one too long for the plain
   form becomes the \\?\ form. NULL with errno for no or an empty path. */
static wchar_t *w32_path(const char *p) {
  if (!p) { errno = EFAULT; return NULL; }
  if (!*p) { errno = ENOENT; return NULL; }
  if (strcmp(p, "/dev/null") == 0) p = "NUL";
  if (strcmp(p, "/proc/self/exe") == 0) { /* how a program finds itself on Linux */
    wchar_t *m = malloc(32768 * sizeof *m);
    if (!m) { errno = ENOMEM; return NULL; }
    if (GetModuleFileNameW(NULL, m, 32768)) return m;
    free(m);
  }
  wchar_t *w = w32_wide(p);
  if (!w) return NULL;
  for (wchar_t *c = w; *c; c++)
    if (*c == L'/') *c = L'\\';
  size_t n = wcslen(w);
  if (wcsncmp(w, L"\\\\?\\", 4) == 0) return w;
  /* (a relative path is counted with the current directory) */
  int abs = (n > 1 && w[1] == L':') || w[0] == L'\\';
  if (n + (abs ? 0 : GetCurrentDirectoryW(0, NULL)) < 240) return w;
  DWORD m = GetFullPathNameW(w, 0, NULL, NULL);
  wchar_t *f = m ? malloc(((size_t)m + 8) * sizeof *f) : NULL;
  if (!f) return w;
  int unc = w[0] == L'\\' && w[1] == L'\\';
  wcscpy(f, unc ? L"\\\\?\\UNC\\" : L"\\\\?\\");
  wchar_t *full = malloc((size_t)m * sizeof *full);
  if (!full || !GetFullPathNameW(w, m, full, NULL)) {
    free(full);
    free(f);
    return w;
  }
  wcscat(f, unc ? full + 2 : full);
  free(full);
  free(w);
  return f;
}

/* A system path as Eider sees it: no \\?\ prefix, `/` separators. */
static char *w32_path_out(const wchar_t *w) {
  int unc = wcsncmp(w, L"\\\\?\\UNC\\", 8) == 0;
  if (unc) w += 7; /* keeps one '\' ; the other is put back below */
  else if (wcsncmp(w, L"\\\\?\\", 4) == 0) w += 4;
  char *s = w32_utf8(w);
  if (!s) return NULL;
  if (unc) {
    size_t n = strlen(s);
    char *t = malloc(n + 2);
    if (!t) { free(s); errno = ENOMEM; return NULL; }
    t[0] = '\\';
    memcpy(t + 1, s, n + 1);
    free(s);
    s = t;
  }
  w32_slashes(s);
  return s;
}

// ---- the descriptor table

enum { K_FILE = 1, K_PIPE, K_CHAR, K_DIR, K_SOCK, K_POLL, K_PTY, K_NPIPE };
struct w32_poller;
struct w32_np;

/* A named pipe's address, in the place of a sockaddr (named_pipes.inc). */
#define AF_W32_NPIPE 126
typedef struct {
  ADDRESS_FAMILY family;
  char name[126]; /* what follows \\.\pipe\, ended by NUL */
} w32_np_addr;
enum { NP_BIND, NP_CONNECT, NP_LISTEN, NP_ACCEPT, NP_READ, NP_PEEK, NP_WRITE, NP_NAME, NP_ERROR };

/* A pseudo-console. The system keeps it when its programs have ended, so it is closed here once nobody has the programs' end any more:
   descriptors of it, and children that were started on it. Then a read of our end gets to its end. */
typedef struct w32_pty {
  atomic_int refs;  /* both ends, and who closes it */
  atomic_int users; /* of the programs' end */
  SRWLOCK mu;       /* closed, size */
  int closed;
  HPCON pc;
  COORD size;
} w32_pty;
static void w32_pty_unref(w32_pty *p) {
  if (atomic_fetch_sub(&p->refs, 1) == 1) free(p);
}
static DWORD WINAPI w32_pty_end(void *x) {
  w32_pty *p = x;
  ClosePseudoConsole(p->pc);
  w32_pty_unref(p);
  return 0;
}
/* On a thread of its own: the call waits until what is on the screen has been read. */
static void w32_pty_close(w32_pty *p) {
  AcquireSRWLockExclusive(&p->mu);
  int was = p->closed;
  p->closed = 1;
  ReleaseSRWLockExclusive(&p->mu);
  if (was) return;
  atomic_fetch_add(&p->refs, 1);
  HANDLE t = CreateThread(NULL, 65536, w32_pty_end, p, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
  if (t) CloseHandle(t);
  else w32_pty_end(p);
}
static void w32_pty_use(w32_pty *p) {
  atomic_fetch_add(&p->refs, 1);
  atomic_fetch_add(&p->users, 1);
}
static void w32_pty_leave(w32_pty *p) {
  if (atomic_fetch_sub(&p->users, 1) == 1) w32_pty_close(p);
  w32_pty_unref(p);
}

typedef struct w32_file {
  atomic_int refs; /* descriptors, and calls that use it now */
  int kind;
  HANDLE h;
  SOCKET s;
  int fl;              /* O_* : access, O_APPEND, O_NONBLOCK */
  int is_pipe;         /* a socket that plays a pipe's end: 1 the read end, 2 the write end */
  int pair;            /* one of a socket pair (an unnamed address) */
  int family, stype;   /* of a socket: Eider's numbers */
  int reuse;           /* SO_REUSEADDR as it was set */
  int listening, connecting;
  atomic_int shared;   /* another process has it too, or had it first */
  int keep;            /* the handle is not ours to close (the standard ones) */
  int lock;            /* flock: 0, LOCK_SH, LOCK_EX */
  HANDLE dirlock;      /* flock of a directory: the file that stands for it */
  atomic_int watched;  /* registrations in pollers */
  uint64_t id;         /* never reused */
  struct w32_poller *poll;
  HANDLE h2;           /* our end of a pseudo-console: where it is written (h: where it is read) */
  w32_pty *pty;        /* either end of one */
  struct w32_np *np;   /* a named pipe */
  pthread_mutex_t mu;  /* the file position around a positional read or write; of a pair: one send at a time */
  struct w32_shared *sh; /* of a stream pair: what both ends know, in memory that a process with either end has too */
  HANDLE map, smu;     /* the section of that memory, and the mutex around it */
  int end;             /* which end this is: 0 or 1 */
} w32_file;

#define W32_FDS 65536
static w32_file **w32_tab; /* W32_FDS entries, under w32_tab_mu */
static int w32_low;        /* no free entry below */
static SRWLOCK w32_tab_mu = SRWLOCK_INIT;
static atomic_uint_fast64_t w32_ids;

static void w32_poll_free(struct w32_poller *p);
static void w32_forget(w32_file *f);
static void w32_share_leave(w32_file *f);
static w32_file *w32_get(int fd);
static int np_socket(int type);
static void np_free(w32_file *f);
static short np_ready(struct w32_np *p, short ev);
static ssize_t np_call(w32_file *f, int op, void *b, size_t n);

static w32_file *w32_new(int kind, HANDLE h, SOCKET s, int fl) {
  w32_file *f = calloc(1, sizeof *f);
  if (!f) { errno = ENOMEM; return NULL; }
  atomic_init(&f->refs, 1);
  f->kind = kind;
  f->h = h;
  f->s = s;
  f->fl = fl;
  f->id = atomic_fetch_add(&w32_ids, 1) + 1;
  pthread_mutex_init(&f->mu, NULL);
  return f;
}

static void w32_unref(w32_file *f) {
  if (!f || atomic_fetch_sub(&f->refs, 1) != 1) return;
  if (f->sh) w32_share_leave(f);
  if (f->kind == K_SOCK) closesocket(f->s);
  else if (f->kind == K_POLL) w32_poll_free(f->poll);
  else if (f->kind == K_NPIPE) np_free(f);
  else if (!f->keep && f->kind != K_PTY) CloseHandle(f->h);
  if (f->h2) CloseHandle(f->h2);
  if (f->kind == K_PTY) {
    w32_pty_leave(f->pty);
  } else if (f->pty) {
    w32_pty_close(f->pty);
    w32_pty_unref(f->pty);
  }
  if (f->dirlock) CloseHandle(f->dirlock);
  pthread_mutex_destroy(&f->mu);
  free(f);
}

static int w32_kind_of(HANDLE h) {
  DWORD t = GetFileType(h);
  return t == FILE_TYPE_DISK ? K_FILE : t == FILE_TYPE_PIPE ? K_PIPE : K_CHAR;
}

/* A file as another process gets it: its handles there, and what a handle can't say about itself. */
typedef struct w32_given {
  int32_t fd, fl, is_pipe, pair, family, stype, end, unused;
  uint64_t h, map, smu; /* the last two only of a stream pair's end, else 0 */
} w32_given;

/* A process: a pid alone can be another one's by now. */
typedef struct w32_who { uint64_t pid, start; } w32_who;

#define W32_LISTS 16
#define W32_LIST_MAX 64
/* Files on their way over a pair (ec_sock_send_fds): they go with the byte number `at` of what end `to` receives. */
typedef struct w32_list {
  uint64_t at;
  int32_t n, to; /* n == 0: free */
  w32_who owner; /* the process that has the handles */
  w32_given g[W32_LIST_MAX];
} w32_list;
typedef struct w32_shared {
  _Atomic uint64_t sent[2], got[2]; /* bytes, by end */
  _Atomic int32_t waiting[2];       /* lists that go to this end */
  w32_who holder[2];                /* the process that has the end: the last one that it was given to */
  w32_list l[W32_LISTS];
} w32_shared;

static void w32_lock_shared(w32_file *f) { WaitForSingleObject(f->smu, INFINITE); } /* (a process that ended with it lets it go) */
static void w32_unlock_shared(w32_file *f) { ReleaseMutex(f->smu); }
/* The count of l's files. The other process can write there too, so no number in it is used as an index before a check. */
static int w32_list_n(const w32_list *l) { int n = l->n; return n < 0 || n > W32_LIST_MAX ? 0 : n; }

static w32_who w32_who_is(HANDLE p) {
  FILETIME c, e, k, u;
  w32_who w = {GetProcessId(p), 0};
  if (GetProcessTimes(p, &c, &e, &k, &u)) w.start = (uint64_t)c.dwHighDateTime << 32 | c.dwLowDateTime;
  return w;
}
/* The process w to put handles in and take them out of (w32_who_close ends its use), or NULL when it is gone. */
static HANDLE w32_who_open(w32_who w) {
  if (w.pid == GetCurrentProcessId()) return GetCurrentProcess();
  HANDLE p = OpenProcess(PROCESS_DUP_HANDLE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, (DWORD)w.pid);
  DWORD code;
  if (p && (w32_who_is(p).start != w.start || !GetExitCodeProcess(p, &code) || code != STILL_ACTIVE)) {
    CloseHandle(p);
    p = NULL;
  }
  return p;
}
static void w32_who_close(HANDLE p) {
  if (p && p != GetCurrentProcess()) CloseHandle(p);
}

/* Closes what w32_pack made in process p. */
static void w32_given_close(HANDLE p, const w32_given *g, int n) {
  for (int i = 0; p && i < n; i++) {
    uint64_t h[3] = {g[i].h, g[i].map, g[i].smu};
    for (int k = 0; k < 3; k++)
      if (h[k]) DuplicateHandle(p, (HANDLE)(uintptr_t)h[k], NULL, NULL, 0, FALSE, DUPLICATE_CLOSE_SOURCE);
  }
}

/* Our descriptor `ours` for process p (with `inherit`: for a child that we start, and p is this process). 0, or -1 with errno. */
static int w32_pack(int ours, HANDLE p, BOOL inherit, w32_given *g) {
  w32_file *f = w32_get(ours);
  if (!f) return -1;
  int r = 0;
  *g = (w32_given){.fl = f->fl, .is_pipe = f->is_pipe, .pair = f->pair, .family = f->family, .stype = f->stype, .end = f->end};
  if (f->pty || f->kind == K_DIR || f->kind == K_POLL || f->kind == K_NPIPE) { /* (a terminal goes with `with_terminal`) */
    errno = EINVAL;
    r = -1;
  } else {
    HANDLE from[3] = {f->kind == K_SOCK ? (HANDLE)f->s : f->h, f->map, f->smu};
    uint64_t *to[3] = {&g->h, &g->map, &g->smu};
    for (int k = 0; k < 3 && r == 0; k++) {
      HANDLE d;
      if (!from[k]) continue;
      if (DuplicateHandle(GetCurrentProcess(), from[k], p, &d, 0, inherit, DUPLICATE_SAME_ACCESS)) *to[k] = (uint64_t)(uintptr_t)d;
      else r = w32_err();
    }
    if (r == 0) atomic_store(&f->shared, 1);
    if (r != 0) {
      int e = errno;
      w32_given_close(p, g, 1);
      errno = e;
    }
  }
  w32_unref(f);
  return r;
}

/* The file of what w32_pack made, whose handles are in this process now: it owns them. NULL with errno, and they are closed.
   known == 0: only h and fl are (a list of Microsoft's C library). */
static w32_file *w32_unpack(const w32_given *g, int known) {
  HANDLE h = (HANDLE)(uintptr_t)g->h;
  WSAPROTOCOL_INFOW pi;
  int len = sizeof pi, sock = GetFileType(h) == FILE_TYPE_PIPE && getsockopt((SOCKET)h, SOL_SOCKET, SO_PROTOCOL_INFOW, (char *)&pi, &len) == 0;
  w32_file *f = sock ? w32_new(K_SOCK, INVALID_HANDLE_VALUE, (SOCKET)h, g->fl) : w32_new(w32_kind_of(h), h, INVALID_SOCKET, g->fl);
  if (!f) {
    w32_given_close(GetCurrentProcess(), g, 1);
    errno = ENOMEM;
    return NULL;
  }
  if (known) {
    f->is_pipe = g->is_pipe;
    f->pair = g->pair;
  }
  atomic_init(&f->shared, 1);
  if (sock) {
    BOOL on = FALSE;
    len = sizeof on;
    f->family = known ? g->family : pi.iAddressFamily;
    f->stype = known ? g->stype : pi.iSocketType;
    f->listening = getsockopt((SOCKET)h, SOL_SOCKET, SO_ACCEPTCONN, (char *)&on, &len) == 0 && on;
  }
  if (known && g->map) {
    f->map = (HANDLE)(uintptr_t)g->map;
    f->smu = (HANDLE)(uintptr_t)g->smu;
    f->end = g->end & 1;
    f->sh = MapViewOfFile(f->map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof *f->sh);
    if (!f->sh) {
      w32_err();
      int e = errno;
      CloseHandle(f->map);
      CloseHandle(f->smu);
      w32_unref(f);
      errno = e;
      return NULL;
    }
    w32_lock_shared(f);
    f->sh->holder[f->end] = w32_who_is(GetCurrentProcess());
    w32_unlock_shared(f);
  }
  return f;
}

/* The ends a and b of a new stream pair get the memory that they share. */
static int w32_share(w32_file *a, w32_file *b) {
  w32_file *f[2] = {a, b};
  w32_who me = w32_who_is(GetCurrentProcess());
  HANDLE map = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(w32_shared), NULL), mu = CreateMutexW(NULL, FALSE, NULL);
  int r = map && mu ? 0 : w32_err();
  for (int i = 0; i < 2 && r == 0; i++) {
    w32_given g = {0};
    HANDLE m, x;
    if (!DuplicateHandle(GetCurrentProcess(), map, GetCurrentProcess(), &m, 0, FALSE, DUPLICATE_SAME_ACCESS)) r = w32_err();
    else if (g.map = (uint64_t)(uintptr_t)m, !DuplicateHandle(GetCurrentProcess(), mu, GetCurrentProcess(), &x, 0, FALSE, DUPLICATE_SAME_ACCESS)) r = w32_err();
    else if (g.smu = (uint64_t)(uintptr_t)x, !(f[i]->sh = MapViewOfFile(m, FILE_MAP_ALL_ACCESS, 0, 0, sizeof *f[i]->sh))) r = w32_err();
    if (r != 0) {
      int e = errno;
      w32_given_close(GetCurrentProcess(), &g, 1);
      errno = e;
      break;
    }
    f[i]->map = m;
    f[i]->smu = x;
    f[i]->end = i;
    f[i]->sh->holder[i] = me;
  }
  int e = errno;
  if (map) CloseHandle(map);
  if (mu) CloseHandle(mu);
  errno = e;
  return r;
}

/* Under the lock: list l is not waiting any more, and its files are closed where they are. */
static void w32_list_drop(w32_file *f, w32_list *l) {
  HANDLE p = w32_who_open(l->owner);
  w32_given_close(p, l->g, w32_list_n(l));
  w32_who_close(p);
  l->n = 0;
  atomic_fetch_sub(&f->sh->waiting[l->to & 1], 1);
}

/* This process closes its end: files that were sent to it and that nobody took go with it, and so do those that we
   kept for a process that is gone. */
static void w32_share_leave(w32_file *f) {
  w32_lock_shared(f);
  DWORD me = GetCurrentProcessId();
  for (int i = 0; i < W32_LISTS; i++) {
    w32_list *l = &f->sh->l[i];
    if (!l->n || l->owner.pid != me) continue;
    w32_who who = f->sh->holder[l->to & 1];
    HANDLE p = who.pid == me ? NULL : w32_who_open(who);
    if (who.pid == me ? l->to == f->end : !p) w32_list_drop(f, l);
    w32_who_close(p);
  }
  w32_unlock_shared(f);
  UnmapViewOfFile(f->sh);
  CloseHandle(f->map);
  CloseHandle(f->smu);
  f->sh = NULL;
}

/* End f of a pair received k bytes without asking for files: those that came with them are closed, as elsewhere. */
static void w32_share_got(w32_file *f, int k) {
  uint64_t got = atomic_fetch_add(&f->sh->got[f->end], (uint64_t)k) + (uint64_t)k;
  if (atomic_load(&f->sh->waiting[f->end]) == 0) return;
  w32_lock_shared(f);
  for (int i = 0; i < W32_LISTS; i++) {
    w32_list *l = &f->sh->l[i];
    if (l->n && l->to == f->end && l->at < got) w32_list_drop(f, l);
  }
  w32_unlock_shared(f);
}

/* After its end, we add to the list of files that Microsoft's C library gives a child (w32_give): this mark, then a w32_given for each. */
static const char w32_given_mark[8] = {'E', 'I', 'D', 'E', 'R', 'F', 'D', '1'};
#define W32_CRT_OPEN 0x01 /* the C library's flags of a file */
#define W32_CRT_PIPE 0x08
#define W32_CRT_APPEND 0x20
#define W32_CRT_DEV 0x40

/* The further descriptors that whoever started us gave us (std/child's `with_fd`), at their numbers: STARTUPINFO.lpReserved2 holds a
   count n, n flags of a byte, and n handles. */
static void w32_take_given(void) {
  STARTUPINFOW si;
  si.cb = sizeof si;
  GetStartupInfoW(&si);
  const unsigned char *b = si.lpReserved2;
  size_t size = si.cbReserved2;
  int32_t n;
  if (!b || size < sizeof n) return;
  memcpy(&n, b, sizeof n);
  size_t used = sizeof n + (size_t)(n < 0 ? 0 : n) * (1 + sizeof(HANDLE)); /* (n is checked before it counts) */
  if (n <= 3 || n > W32_FDS || used > size) return;
  const unsigned char *more = b + used, *end = b + size;
  if ((size_t)(end - more) < sizeof w32_given_mark || memcmp(more, w32_given_mark, sizeof w32_given_mark) != 0) more = end;
  else more += sizeof w32_given_mark;
  for (int i = 3; i < n; i++) {
    unsigned char flag = b[sizeof n + (size_t)i];
    HANDLE h;
    DWORD x;
    memcpy(&h, b + sizeof n + (size_t)n + (size_t)i * sizeof h, sizeof h);
    if (!(flag & W32_CRT_OPEN) || h == NULL || h == INVALID_HANDLE_VALUE || !GetHandleInformation(h, &x)) continue;
    w32_given g = {.fd = -1};
    for (const unsigned char *p = more; (size_t)(end - p) >= sizeof g && g.fd != i; p += sizeof g) memcpy(&g, p, sizeof g);
    int known = g.fd == i;
    if (!known) g = (w32_given){.fl = O_RDWR | (flag & W32_CRT_APPEND ? O_APPEND : 0), .h = (uint64_t)(uintptr_t)h};
    uint64_t hs[3] = {g.h, g.map, g.smu};
    for (int k = 0; k < 3; k++)
      if (hs[k]) SetHandleInformation((HANDLE)(uintptr_t)hs[k], HANDLE_FLAG_INHERIT, 0);
    w32_tab[i] = w32_unpack(&g, known);
  }
}

/* The table, with the standard descriptors in it. */
static pthread_once_t w32_once = PTHREAD_ONCE_INIT;
static void w32_init(void) {
  WSADATA d;
  WSAStartup(MAKEWORD(2, 2), &d);
  w32_tab = calloc(W32_FDS, sizeof *w32_tab);
  if (!w32_tab) { fputs("eider_core: out of memory\n", stderr); exit(101); }
  static const DWORD std[3] = {STD_INPUT_HANDLE, STD_OUTPUT_HANDLE, STD_ERROR_HANDLE};
  for (int i = 0; i < 3; i++) {
    HANDLE h = GetStdHandle(std[i]);
    if (h == NULL || h == INVALID_HANDLE_VALUE) continue;
    w32_file *f = w32_new(w32_kind_of(h), h, INVALID_SOCKET, i == 0 ? O_RDONLY : O_RDWR);
    if (f) f->keep = 1;
    w32_tab[i] = f;
  }
  w32_take_given();
}

/* The file of fd with a reference taken (w32_unref), or NULL with EBADF. */
static w32_file *w32_get(int fd) {
  pthread_once(&w32_once, w32_init);
  w32_file *f = NULL;
  if (fd >= 0 && fd < W32_FDS) {
    AcquireSRWLockShared(&w32_tab_mu);
    f = w32_tab[fd];
    if (f) atomic_fetch_add(&f->refs, 1);
    ReleaseSRWLockShared(&w32_tab_mu);
  }
  if (!f) errno = EBADF;
  return f;
}

/* The lowest free descriptor from `from` on becomes f (whose reference it takes). */
static int w32_put(w32_file *f, int from) {
  if (!f) return -1;
  pthread_once(&w32_once, w32_init);
  AcquireSRWLockExclusive(&w32_tab_mu);
  int i = from > w32_low ? from : w32_low;
  while (i < W32_FDS && w32_tab[i]) i++;
  if (i < W32_FDS) {
    w32_tab[i] = f;
    if (from <= w32_low) w32_low = i + 1;
  }
  ReleaseSRWLockExclusive(&w32_tab_mu);
  if (i < W32_FDS) return i;
  w32_unref(f);
  errno = EMFILE;
  return -1;
}

static int w32_close(int fd) {
  pthread_once(&w32_once, w32_init);
  w32_file *f = NULL;
  int last = 0;
  if (fd >= 0 && fd < W32_FDS) {
    AcquireSRWLockExclusive(&w32_tab_mu);
    f = w32_tab[fd];
    w32_tab[fd] = NULL;
    if (f && fd < w32_low) w32_low = fd;
    if (f && atomic_load(&f->watched)) {
      last = 1; /* registrations go with the last descriptor of the file */
      for (int i = 0; i < W32_FDS && last; i++) last = w32_tab[i] != f;
    }
    ReleaseSRWLockExclusive(&w32_tab_mu);
  }
  if (!f) { errno = EBADF; return -1; }
  if (last) w32_forget(f);
  w32_unref(f);
  return 0;
}

// ---- files

/* A file nobody else is to read (a mode without group and other bits) gets an access list of its
   own that names its owner, the administrators and the system, and inherits nothing. */
static PSECURITY_DESCRIPTOR w32_private_sd(int dir) {
  PSECURITY_DESCRIPTOR sd = NULL;
  HANDLE tok;
  if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) return NULL;
  union { TOKEN_USER u; unsigned char b[512]; } u;
  DWORD n = 0;
  LPWSTR sid = NULL;
  if (GetTokenInformation(tok, TokenUser, &u, sizeof u, &n) && ConvertSidToStringSidW(u.u.User.Sid, &sid)) {
    wchar_t t[400];
    /* a directory's entries are inherited (OICI): without that, what is in it would be nobody's */
    const wchar_t *in = dir ? L"OICI" : L"";
    swprintf(t, 400, L"D:P(A;%ls;FA;;;%ls)(A;%ls;FA;;;SY)(A;%ls;FA;;;BA)", in, sid, in, in);
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(t, SDDL_REVISION_1, &sd, NULL)) sd = NULL;
    LocalFree(sid);
  }
  CloseHandle(tok);
  return sd;
}

/* Whether h's access list is one of those: it inherits nothing and names neither everyone, nor the
   users, nor the authenticated users. */
static int w32_is_private(HANDLE h) {
  PSECURITY_DESCRIPTOR sd = NULL;
  PACL acl = NULL;
  if (GetSecurityInfo(h, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, NULL, NULL, &acl, NULL, &sd) != ERROR_SUCCESS) return 0;
  SECURITY_DESCRIPTOR_CONTROL c = 0;
  DWORD rev;
  int priv = GetSecurityDescriptorControl(sd, &c, &rev) && (c & SE_DACL_PROTECTED) && acl;
  for (DWORD i = 0; priv && i < acl->AceCount; i++) {
    ACE_HEADER *a = NULL;
    if (!GetAce(acl, i, (void **)&a) || a->AceType != ACCESS_ALLOWED_ACE_TYPE) continue;
    PSID sid = &((ACCESS_ALLOWED_ACE *)a)->SidStart;
    if (IsWellKnownSid(sid, WinWorldSid) || IsWellKnownSid(sid, WinBuiltinUsersSid) || IsWellKnownSid(sid, WinAuthenticatedUserSid)) priv = 0;
  }
  LocalFree(sd);
  return priv;
}

/* Whether what is in directory h inherits its access list (before 0.12.4 a private one had none to inherit). */
static int w32_inherited(HANDLE h) {
  PSECURITY_DESCRIPTOR sd = NULL;
  PACL acl = NULL;
  if (GetSecurityInfo(h, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, NULL, NULL, &acl, NULL, &sd) != ERROR_SUCCESS) return 0;
  int yes = 0;
  for (DWORD i = 0; !yes && acl && i < acl->AceCount; i++) {
    ACE_HEADER *a = NULL;
    yes = GetAce(acl, i, (void **)&a) && (a->AceFlags & (OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE)) == (OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE);
  }
  LocalFree(sd);
  return yes;
}

/* CreateFileW, tried again for a moment while a scanner holds the file. */
static HANDLE w32_create(const wchar_t *w, DWORD access, DWORD disp, DWORD flags, SECURITY_ATTRIBUTES *sa) {
  HANDLE h;
  for (int i = 0;; i++) {
    h = CreateFileW(w, access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, sa, disp, flags, NULL);
    if (h != INVALID_HANDLE_VALUE || GetLastError() != ERROR_SHARING_VIOLATION || i == 8) return h;
    Sleep(1u << i);
  }
}

static int w32_symlink_tag(HANDLE h) {
  FILE_ATTRIBUTE_TAG_INFO t;
  if (!GetFileInformationByHandleEx(h, FileAttributeTagInfo, &t, sizeof t)) return 0;
  return (t.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && (t.ReparseTag == IO_REPARSE_TAG_SYMLINK || t.ReparseTag == IO_REPARSE_TAG_MOUNT_POINT);
}

/* ENOENT or ENOTDIR for a path the system did not find: a parent that is a file is the latter. */
static void w32_notdir(const wchar_t *w) {
  if (errno != ENOENT) return;
  wchar_t *d = _wcsdup(w);
  if (!d) return;
  for (wchar_t *s; (s = wcsrchr(d, L'\\')) && s != d && s[-1] != L':';) {
    *s = 0;
    DWORD a = GetFileAttributesW(d);
    if (a == INVALID_FILE_ATTRIBUTES) continue;
    if (!(a & FILE_ATTRIBUTE_DIRECTORY)) errno = ENOTDIR;
    break;
  }
  free(d);
}

static int w32_dup(int fd, int from) {
  w32_file *f = w32_get(fd);
  return f ? w32_put(f, from) : -1; /* the reference goes to the new descriptor */
}

/* The certificates the system trusts for servers, as a PEM file to read: what a program that wants a
   bundle such as Linux's opens (W32_ROOTS; std programs find it by core/ABI.md "Windows"). Left out
   are expired ones, those in the Disallowed store and those not trusted for server authentication. */
#define W32_ROOTS "/dev/eider/roots.pem"
static int w32_root_ok(PCCERT_CONTEXT c, HCERTSTORE bad) {
  if (CertVerifyTimeValidity(NULL, c->pCertInfo) != 0) return 0;
  if (bad) {
    BYTE h[64];
    CRYPT_HASH_BLOB b = {sizeof h, h};
    DWORD n = sizeof h;
    if (!CertGetCertificateContextProperty(c, CERT_SIGNATURE_HASH_PROP_ID, h, &n)) return 0;
    b.cbData = n;
    PCCERT_CONTEXT f = CertFindCertificateInStore(bad, X509_ASN_ENCODING, 0, CERT_FIND_SIGNATURE_HASH, &b, NULL);
    if (f) {
      CertFreeCertificateContext(f);
      return 0;
    }
  }
  DWORD n = 0;
  if (!CertGetEnhancedKeyUsage(c, CERT_FIND_PROP_ONLY_ENHKEY_USAGE_FLAG, NULL, &n)) return GetLastError() == (DWORD)CRYPT_E_NOT_FOUND;
  CERT_ENHKEY_USAGE *u = malloc(n);
  int ok = 0;
  if (u && CertGetEnhancedKeyUsage(c, CERT_FIND_PROP_ONLY_ENHKEY_USAGE_FLAG, u, &n)) {
    ok = u->cUsageIdentifier == 0 && GetLastError() == (DWORD)CRYPT_E_NOT_FOUND;
    for (DWORD i = 0; i < u->cUsageIdentifier; i++)
      if (strcmp(u->rgpszUsageIdentifier[i], szOID_PKIX_KP_SERVER_AUTH) == 0) ok = 1;
  }
  free(u);
  return ok;
}

static int w32_open_roots(void) {
  wchar_t dir[MAX_PATH + 2], name[MAX_PATH + 64];
  uint64_t r[2];
  DWORD n = GetTempPathW(MAX_PATH + 1, dir);
  if (!n || n > MAX_PATH + 1) return w32_err();
  if (BCryptGenRandom(NULL, (PUCHAR)r, sizeof r, BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) { errno = EIO; return -1; }
  swprintf(name, MAX_PATH + 64, L"%lseider-roots-%016llx%016llx.pem", dir, (unsigned long long)r[0], (unsigned long long)r[1]);
  HCERTSTORE st = CertOpenSystemStoreW(0, L"ROOT");
  if (!st) return w32_err();
  HCERTSTORE bad = CertOpenSystemStoreW(0, L"Disallowed");
  /* (nobody else can open it, and it goes with the handle) */
  HANDLE h = CreateFileW(name, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
  int e = 0;
  if (h == INVALID_HANDLE_VALUE) {
    w32_err();
    e = errno;
  }
  for (PCCERT_CONTEXT c = NULL; !e && (c = CertEnumCertificatesInStore(st, c));) {
    DWORD k = 0, w = 0;
    if (!w32_root_ok(c, bad) || !CryptBinaryToStringA(c->pbCertEncoded, c->cbCertEncoded, CRYPT_STRING_BASE64HEADER | CRYPT_STRING_NOCR, NULL, &k)) continue;
    char *s = malloc(k);
    if (!s) e = ENOMEM;
    else if (CryptBinaryToStringA(c->pbCertEncoded, c->cbCertEncoded, CRYPT_STRING_BASE64HEADER | CRYPT_STRING_NOCR, s, &k) && !(WriteFile(h, s, k, &w, NULL) && w == k)) {
      w32_err();
      e = errno;
    }
    free(s);
    if (e) CertFreeCertificateContext(c);
  }
  if (bad) CertCloseStore(bad, 0);
  CertCloseStore(st, 0);
  if (!e) {
    LARGE_INTEGER z;
    z.QuadPart = 0;
    SetFilePointerEx(h, z, NULL, FILE_BEGIN);
    w32_file *f = w32_new(K_FILE, h, INVALID_SOCKET, O_RDONLY);
    if (f) return w32_put(f, 0);
    e = errno;
  }
  if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
  errno = e;
  return -1;
}

static int w32_open(const char *path, int fl, ...) {
  int mode = 0666;
  if (fl & O_CREAT) {
    va_list ap;
    va_start(ap, fl);
    mode = va_arg(ap, int);
    va_end(ap);
  }
  pthread_once(&w32_once, w32_init);
  if (path && strcmp(path, "/dev/stdin") == 0) return w32_dup(0, 0);
  if (path && strcmp(path, "/dev/stdout") == 0) return w32_dup(1, 0);
  if (path && strcmp(path, "/dev/stderr") == 0) return w32_dup(2, 0);
  if (path && strcmp(path, W32_ROOTS) == 0) {
    if ((fl & (O_WRONLY | O_RDWR)) == O_RDONLY) return w32_open_roots();
    errno = EACCES;
    return -1;
  }
  wchar_t *w = w32_path(path);
  if (!w) return -1;
  int acc = fl & (O_WRONLY | O_RDWR);
  /* appending without the right to write elsewhere: every write goes to the end, atomically */
  DWORD wr = (fl & O_APPEND) ? (FILE_GENERIC_WRITE & ~(DWORD)FILE_WRITE_DATA) : GENERIC_WRITE;
  if ((fl & O_APPEND) && (fl & O_TRUNC)) wr |= FILE_WRITE_DATA;
  DWORD access = acc == O_RDONLY ? GENERIC_READ : acc == O_WRONLY ? wr | FILE_READ_ATTRIBUTES : GENERIC_READ | wr;
  DWORD disp = (fl & O_CREAT) ? ((fl & O_EXCL) ? CREATE_NEW : OPEN_ALWAYS) : OPEN_EXISTING;
  DWORD flags = FILE_FLAG_BACKUP_SEMANTICS | FILE_ATTRIBUTE_NORMAL; /* (opens directories too) */
  if ((fl & O_NOFOLLOW) || (fl & (O_CREAT | O_EXCL)) == (O_CREAT | O_EXCL)) flags |= FILE_FLAG_OPEN_REPARSE_POINT;
  if (fl & (O_SYNC | O_DSYNC)) flags |= FILE_FLAG_WRITE_THROUGH;
  SECURITY_ATTRIBUTES sa = {sizeof sa, NULL, FALSE};
  if ((fl & O_CREAT) && (mode & 077) == 0) sa.lpSecurityDescriptor = w32_private_sd(0);
  HANDLE h = w32_create(w, access, disp, flags, sa.lpSecurityDescriptor ? &sa : NULL);
  DWORD ge = GetLastError();
  int made = h != INVALID_HANDLE_VALUE && (fl & O_CREAT) && ge != ERROR_ALREADY_EXISTS;
  if (sa.lpSecurityDescriptor) LocalFree(sa.lpSecurityDescriptor);
  if (h == INVALID_HANDLE_VALUE) {
    DWORD a = GetFileAttributesW(w);
    SetLastError(ge);
    w32_err();
    if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY)) {
      if ((fl & (O_CREAT | O_EXCL)) == (O_CREAT | O_EXCL)) errno = EEXIST;
      else if (acc != O_RDONLY || (fl & O_CREAT)) errno = EISDIR;
    }
    w32_notdir(w);
    free(w);
    return -1;
  }
  free(w);
  int kind = w32_kind_of(h), e = 0;
  if (kind == K_FILE) {
    BY_HANDLE_FILE_INFORMATION bi;
    if (GetFileInformationByHandle(h, &bi) && (bi.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) kind = K_DIR;
    if ((flags & FILE_FLAG_OPEN_REPARSE_POINT) && w32_symlink_tag(h)) e = ELOOP;
    else if (kind == K_DIR && (acc != O_RDONLY || (fl & O_CREAT))) e = EISDIR;
    else if (kind != K_DIR && (fl & O_DIRECTORY)) e = ENOTDIR;
    else if ((fl & O_TRUNC) && acc != O_RDONLY && !made) {
      FILE_END_OF_FILE_INFO z;
      z.EndOfFile.QuadPart = 0;
      if (!SetFileInformationByHandle(h, FileEndOfFileInfo, &z, sizeof z)) { w32_err(); e = errno; }
    }
    if (!e && made && !(mode & 0200)) {
      FILE_BASIC_INFO b;
      memset(&b, 0, sizeof b);
      b.FileAttributes = FILE_ATTRIBUTE_READONLY;
      SetFileInformationByHandle(h, FileBasicInfo, &b, sizeof b);
    }
  }
  w32_file *f = e ? NULL : w32_new(kind, h, INVALID_SOCKET, fl & (O_WRONLY | O_RDWR | O_APPEND | O_NONBLOCK | O_SYNC | O_DSYNC));
  if (!f) {
    if (!e) e = ENOMEM;
    CloseHandle(h);
    errno = e;
    return -1;
  }
  return w32_put(f, 0);
}

static void w32_rearm(w32_file *f, int dir);

static ssize_t w32_recv_f(w32_file *f, void *b, size_t n, int flags, struct sockaddr *from, socklen_t *fl) {
  int k = n > INT_MAX ? INT_MAX : (int)n;
  int r = from ? recvfrom(f->s, b, k, flags, from, fl) : recv(f->s, b, k, flags);
  if (r > 0 && f->sh && !(flags & MSG_PEEK)) w32_share_got(f, r);
  if (r >= 0) return r;
  int e = WSAGetLastError();
  if (e == WSAEMSGSIZE) return k; /* a longer datagram: the rest is dropped */
  if (e == WSAETIMEDOUT) { errno = EAGAIN; return -1; } /* SO_RCVTIMEO */
  if (e == WSAESHUTDOWN) return 0;                       /* shut down for reading: end of stream */
  if (e == WSAEWOULDBLOCK) w32_rearm(f, 1);
  if (f->is_pipe && (e == WSAECONNRESET || e == WSAECONNABORTED)) return 0;
  WSASetLastError(e);
  return w32_sockerr();
}

static ssize_t w32_send_raw(w32_file *f, const void *b, size_t n, const struct sockaddr *to, socklen_t tl) {
  int k = n > INT_MAX ? INT_MAX : (int)n;
  /* a non-blocking send is taken whole, however large, while there is any room: in pieces, so that
     a pipe is full at some point */
  if (f->pair && (f->fl & O_NONBLOCK) && k > 65536) k = 65536;
  int r = to ? sendto(f->s, b, k, 0, to, tl) : send(f->s, b, k, 0);
  if (r > 0 && f->sh) atomic_fetch_add(&f->sh->sent[f->end], (uint64_t)r);
  if (r >= 0) return r;
  int e = WSAGetLastError();
  if (e == WSAETIMEDOUT) { errno = EAGAIN; return -1; }
  if (e == WSAEWOULDBLOCK) w32_rearm(f, 2);
  if ((f->is_pipe || f->pair) && (e == WSAECONNRESET || e == WSAECONNABORTED)) { errno = EPIPE; return -1; }
  WSASetLastError(e);
  return w32_sockerr();
}

static ssize_t w32_send_f(w32_file *f, const void *b, size_t n, const struct sockaddr *to, socklen_t tl) {
  if (!f->sh) return w32_send_raw(f, b, n, to, tl);
  pthread_mutex_lock(&f->mu); /* (so that `sent` is right when w32_send_fds reads it) */
  ssize_t r = w32_send_raw(f, b, n, to, tl);
  pthread_mutex_unlock(&f->mu);
  return r;
}

/* A console reads and writes UTF-16: what is typed becomes UTF-8 (the rest of a line that did not
   fit is kept for the next read). Ctrl-Z at the start of a line is the end of the input. */
static ssize_t w32_console_read(HANDLE h, void *b, size_t n) {
  static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
  static char *left;
  static size_t left_n, left_at;
  pthread_mutex_lock(&mu);
  ssize_t r = 0;
  if (left_at == left_n) {
    wchar_t w[1024];
    DWORD got = 0;
    if (!ReadConsoleW(h, w, 1023, &got, NULL)) {
      r = w32_err();
    } else if (got > 0 && w[0] != 26) {
      w[got] = 0;
      free(left);
      left = w32_utf8(w);
      left_at = left_n = 0;
      for (size_t i = 0; left && left[i]; i++)
        if (left[i] != '\r') left[left_n++] = left[i];
    }
  }
  if (r == 0 && left_at < left_n) {
    size_t k = left_n - left_at < n ? left_n - left_at : n;
    memcpy(b, left + left_at, k);
    left_at += k;
    r = (ssize_t)k;
  }
  pthread_mutex_unlock(&mu);
  return r;
}

/* read(2), or pread(2) when off >= 0. */
static ssize_t w32_read_at(int fd, void *b, size_t n, int64_t off) {
  w32_file *f = w32_get(fd);
  if (!f) return -1;
  if (n > (1u << 30)) n = 1u << 30;
  ssize_t r = -1;
  DWORD got = 0, cm;
  if (f->kind == K_SOCK) {
    if (off >= 0) errno = ESPIPE;
    else if (f->is_pipe == 2) errno = EBADF;
    else r = w32_recv_f(f, b, n, 0, NULL, NULL);
  } else if (f->kind == K_NPIPE) {
    if (off >= 0) errno = ESPIPE;
    else r = np_call(f, NP_READ, b, n);
  } else if (f->kind == K_DIR) {
    errno = EISDIR;
  } else if (f->kind == K_POLL || (f->fl & O_WRONLY)) {
    errno = f->kind == K_POLL ? EINVAL : EBADF;
  } else if (f->kind == K_FILE) {
    OVERLAPPED o;
    memset(&o, 0, sizeof o);
    LARGE_INTEGER zero, pos;
    zero.QuadPart = 0;
    BOOL ok;
    if (off >= 0) {
      o.Offset = (DWORD)(uint64_t)off;
      o.OffsetHigh = (DWORD)((uint64_t)off >> 32);
      /* the system moves the position on a positional read too: put it back */
      pthread_mutex_lock(&f->mu);
      BOOL had = SetFilePointerEx(f->h, zero, &pos, FILE_CURRENT);
      ok = ReadFile(f->h, b, (DWORD)n, &got, &o);
      DWORD e = GetLastError();
      if (had) SetFilePointerEx(f->h, pos, NULL, FILE_BEGIN);
      pthread_mutex_unlock(&f->mu);
      SetLastError(e);
    } else {
      pthread_mutex_lock(&f->mu);
      ok = ReadFile(f->h, b, (DWORD)n, &got, NULL);
      pthread_mutex_unlock(&f->mu);
    }
    r = ok || GetLastError() == ERROR_HANDLE_EOF ? (ssize_t)got : w32_err();
  } else if (off >= 0) {
    errno = ESPIPE;
  } else if (f->kind == K_CHAR && GetConsoleMode(f->h, &cm)) {
    r = w32_console_read(f->h, b, n);
  } else {
    DWORD avail = 0;
    if (f->kind == K_PIPE && (f->fl & O_NONBLOCK) && PeekNamedPipe(f->h, NULL, 0, NULL, &avail, NULL) && avail == 0) {
      w32_rearm(f, 1);
      errno = EAGAIN;
    } else if (ReadFile(f->h, b, (DWORD)n, &got, NULL)) {
      r = (ssize_t)got;
    } else {
      DWORD e = GetLastError();
      r = e == ERROR_BROKEN_PIPE || e == ERROR_HANDLE_EOF || e == ERROR_PIPE_NOT_CONNECTED ? 0 : e == ERROR_MORE_DATA ? (ssize_t)got : w32_err();
    }
  }
  int e = errno;
  w32_unref(f);
  errno = e;
  return r;
}

static ssize_t w32_write_at(int fd, const void *b, size_t n, int64_t off) {
  w32_file *f = w32_get(fd);
  if (!f) return -1;
  if (n > (1u << 30)) n = 1u << 30;
  ssize_t r = -1;
  DWORD put = 0;
  if (f->kind == K_SOCK) {
    if (off >= 0) errno = ESPIPE;
    else if (f->is_pipe == 1) errno = EBADF;
    else r = w32_send_f(f, b, n, NULL, 0);
  } else if (f->kind == K_NPIPE) {
    if (off >= 0) errno = ESPIPE;
    else r = np_call(f, NP_WRITE, (void *)b, n);
  } else if (f->kind == K_DIR || f->kind == K_POLL || (fd != 1 && fd != 2 && !(f->fl & (O_WRONLY | O_RDWR)))) {
    errno = EBADF;
  } else if (f->kind == K_FILE) {
    BOOL ok;
    pthread_mutex_lock(&f->mu);
    if (off >= 0) {
      OVERLAPPED o;
      memset(&o, 0, sizeof o);
      o.Offset = (DWORD)(uint64_t)off;
      o.OffsetHigh = (DWORD)((uint64_t)off >> 32);
      LARGE_INTEGER zero, pos;
      zero.QuadPart = 0;
      BOOL had = SetFilePointerEx(f->h, zero, &pos, FILE_CURRENT);
      ok = WriteFile(f->h, b, (DWORD)n, &put, &o);
      DWORD e = GetLastError();
      if (had) SetFilePointerEx(f->h, pos, NULL, FILE_BEGIN);
      SetLastError(e);
    } else {
      ok = WriteFile(f->h, b, (DWORD)n, &put, NULL);
    }
    DWORD e = GetLastError();
    pthread_mutex_unlock(&f->mu);
    SetLastError(e);
    r = ok ? (ssize_t)put : w32_err();
  } else if (off >= 0) {
    errno = ESPIPE;
  } else if (f->kind == K_PIPE && (f->fl & O_NONBLOCK) && !f->h2) {
    /* PIPE_NOWAIT: a write that does not fit answers 0 bytes, so smaller ones are tried */
    r = n ? -1 : 0;
    for (size_t k = n > 65536 ? 65536 : n; k > 0; k /= 2) {
      if (!WriteFile(f->h, b, (DWORD)k, &put, NULL)) { r = w32_err(); break; }
      if (put > 0) { r = (ssize_t)put; break; }
      errno = EAGAIN;
    }
    if (r < 0 && errno == EAGAIN) w32_rearm(f, 2);
  } else {
    r = WriteFile(f->h2 ? f->h2 : f->h, b, (DWORD)n, &put, NULL) ? (ssize_t)put : w32_err();
  }
  int e = errno;
  w32_unref(f);
  errno = e;
  return r;
}
static ssize_t w32_read(int fd, void *b, size_t n) { return w32_read_at(fd, b, n, -1); }
static ssize_t w32_write(int fd, const void *b, size_t n) { return w32_write_at(fd, b, n, -1); }

/* The HANDLE of a disk file (EBADF, or `other` for anything else), with the reference in *pf. */
static HANDLE w32_disk(int fd, int other, w32_file **pf) {
  w32_file *f = *pf = w32_get(fd);
  if (!f) return INVALID_HANDLE_VALUE;
  if (f->kind == K_FILE || f->kind == K_DIR) return f->h;
  w32_unref(f);
  *pf = NULL;
  errno = other;
  return INVALID_HANDLE_VALUE;
}

static int64_t w32_lseek(int fd, int64_t off, int whence) {
  w32_file *f;
  HANDLE h = w32_disk(fd, ESPIPE, &f);
  if (!f) return -1;
  LARGE_INTEGER d, r;
  d.QuadPart = off;
  pthread_mutex_lock(&f->mu);
  BOOL ok = SetFilePointerEx(h, d, &r, whence == SEEK_SET ? FILE_BEGIN : whence == SEEK_CUR ? FILE_CURRENT : FILE_END);
  if (!ok) w32_err();
  pthread_mutex_unlock(&f->mu);
  if (!ok && off < 0) errno = EINVAL;
  w32_unref(f);
  return ok ? r.QuadPart : -1;
}

static int w32_ftruncate(int fd, int64_t len) {
  w32_file *f;
  HANDLE h = w32_disk(fd, EINVAL, &f);
  if (!f) return -1;
  int r = 0;
  if (!(f->fl & (O_WRONLY | O_RDWR)) || f->kind == K_DIR) {
    errno = EINVAL;
    r = -1;
  } else {
    FILE_END_OF_FILE_INFO z;
    z.EndOfFile.QuadPart = len;
    if (!SetFileInformationByHandle(h, FileEndOfFileInfo, &z, sizeof z)) r = w32_err();
  }
  w32_unref(f);
  return r;
}

static int w32_fsync(int fd) {
  w32_file *f;
  HANDLE h = w32_disk(fd, EINVAL, &f);
  if (!f) return -1;
  /* a handle without the right to write cannot be flushed; there is nothing of ours to flush then */
  int r = FlushFileBuffers(h) || GetLastError() == ERROR_ACCESS_DENIED ? 0 : w32_err();
  w32_unref(f);
  return r;
}

static void w32_filetime(int64_t t, struct timespec *ts) { /* 100 ns since 1601 */
  t -= INT64_C(116444736000000000);
  int64_t s = t / 10000000, n = t % 10000000;
  if (n < 0) { n += 10000000; s--; }
  ts->tv_sec = (time_t)s;
  ts->tv_nsec = (long)(n * 100);
}

static int w32_runnable(const wchar_t *p) {
  size_t n = p ? wcslen(p) : 0;
  return n > 4 && (!_wcsicmp(p + n - 4, L".exe") || !_wcsicmp(p + n - 4, L".cmd") || !_wcsicmp(p + n - 4, L".bat") || !_wcsicmp(p + n - 4, L".com"));
}

static int w32_stat_h(HANDLE h, struct w32_stat *st, const wchar_t *path) {
  memset(st, 0, sizeof *st);
  FILE_BASIC_INFO b;
  FILE_STANDARD_INFO s;
  if (!GetFileInformationByHandleEx(h, FileBasicInfo, &b, sizeof b) || !GetFileInformationByHandleEx(h, FileStandardInfo, &s, sizeof s)) return w32_err();
  int perm = (b.FileAttributes & FILE_ATTRIBUTE_READONLY) && !s.Directory ? 0444 : 0644;
  if (s.Directory || w32_runnable(path)) perm |= 0111;
  if (w32_is_private(h)) perm &= 0700;
  st->st_mode = (uint32_t)((s.Directory ? S_IFDIR : S_IFREG) | perm);
  st->st_size = s.Directory ? 0 : s.EndOfFile.QuadPart;
  st->st_blocks = (s.AllocationSize.QuadPart + 511) / 512;
  w32_filetime(b.LastWriteTime.QuadPart, &st->st_mtim);
  w32_filetime(b.LastAccessTime.QuadPart, &st->st_atim);
  w32_filetime(b.ChangeTime.QuadPart, &st->st_ctim);
  w32_filetime(b.CreationTime.QuadPart, &st->st_btim);
  st->st_nlink = s.NumberOfLinks;
  BY_HANDLE_FILE_INFORMATION id;
  if (!GetFileInformationByHandle(h, &id)) return w32_err();
  st->st_dev = id.dwVolumeSerialNumber;
  st->st_ino = (uint64_t)id.nFileIndexHigh << 32 | id.nFileIndexLow;
  return 0;
}

static int w32_fstat(int fd, struct w32_stat *st) {
  w32_file *f = w32_get(fd);
  if (!f) return -1;
  int r = 0;
  if (f->kind == K_FILE || f->kind == K_DIR) {
    r = w32_stat_h(f->h, st, NULL);
  } else {
    memset(st, 0, sizeof *st);
    st->st_mode = (uint32_t)((f->kind == K_PIPE || f->is_pipe ? S_IFIFO : f->kind == K_SOCK || f->kind == K_NPIPE ? S_IFSOCK : S_IFCHR) | 0600);
  }
  int e = errno;
  w32_unref(f);
  errno = e;
  return r;
}

/* The names under /dev that are files here (w32_open, w32_path), and /dev itself. */
static int w32_dev(const char *p) {
  if (!p || strncmp(p, "/dev", 4) != 0) return 0;
  if (!p[4]) return S_IFDIR | 0555;
  if (strcmp(p, W32_ROOTS) == 0) return S_IFREG | 0444;
  return !strcmp(p, "/dev/null") || !strcmp(p, "/dev/stdin") || !strcmp(p, "/dev/stdout") || !strcmp(p, "/dev/stderr") ? S_IFCHR | 0666 : 0;
}

static int w32_stat_path(const char *path, struct w32_stat *st, int follow) {
  if (w32_dev(path)) {
    memset(st, 0, sizeof *st);
    st->st_mode = (uint32_t)w32_dev(path);
    return 0;
  }
  if (path && strncmp(path, "/dev/null/", 10) == 0) {
    errno = ENOTDIR;
    return -1;
  }
  wchar_t *w = w32_path(path);
  if (!w) return -1;
  HANDLE h = w32_create(w, FILE_READ_ATTRIBUTES | READ_CONTROL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | (follow ? 0 : FILE_FLAG_OPEN_REPARSE_POINT), NULL);
  if (h == INVALID_HANDLE_VALUE && GetLastError() == ERROR_ACCESS_DENIED)
    h = w32_create(w, FILE_READ_ATTRIBUTES, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | (follow ? 0 : FILE_FLAG_OPEN_REPARSE_POINT), NULL);
  if (h == INVALID_HANDLE_VALUE && GetLastError() == ERROR_CANT_ACCESS_FILE) { /* a reparse point with nothing behind it: a Unix socket's file */
    h = w32_create(w, FILE_READ_ATTRIBUTES, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
  }
  if (h == INVALID_HANDLE_VALUE) {
    w32_err();
    w32_notdir(w);
    free(w);
    return -1;
  }
  int r = 0;
  if (GetFileType(h) == FILE_TYPE_DISK) {
    r = w32_stat_h(h, st, w);
    FILE_ATTRIBUTE_TAG_INFO t;
    if (r == 0 && GetFileInformationByHandleEx(h, FileAttributeTagInfo, &t, sizeof t) && (t.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
      if (t.ReparseTag == IO_REPARSE_TAG_AF_UNIX) st->st_mode = S_IFSOCK | (w32_is_private(h) ? 0600 : 0755);
      else if (!follow && w32_symlink_tag(h)) st->st_mode = S_IFLNK | 0777;
    }
  } else {
    memset(st, 0, sizeof *st);
    st->st_mode = S_IFCHR | 0666;
  }
  int e = errno;
  CloseHandle(h);
  free(w);
  errno = e;
  return r;
}
static int w32_stat(const char *p, struct w32_stat *st) { return w32_stat_path(p, st, 1); }
static int w32_lstat(const char *p, struct w32_stat *st) { return w32_stat_path(p, st, 0); }

/* The bits Windows has something for: the owner's write bit is the read-only attribute, and no bit
   for group and others is an access list of the owner's own. */
static int w32_chmod_h(HANDLE h, int mode) {
  FILE_BASIC_INFO b;
  if (!GetFileInformationByHandleEx(h, FileBasicInfo, &b, sizeof b)) return w32_err();
  int dir = (b.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
  if (!dir) {
    DWORD a = (mode & 0200) ? b.FileAttributes & ~(DWORD)FILE_ATTRIBUTE_READONLY : b.FileAttributes | FILE_ATTRIBUTE_READONLY;
    if (a != b.FileAttributes) {
      memset(&b, 0, sizeof b);
      b.FileAttributes = a ? a : FILE_ATTRIBUTE_NORMAL;
      if (!SetFileInformationByHandle(h, FileBasicInfo, &b, sizeof b)) return w32_err();
    }
  }
  int priv = w32_is_private(h);
  DWORD e = ERROR_SUCCESS;
  if ((mode & 077) == 0 && (!priv || (dir && !w32_inherited(h)))) {
    PSECURITY_DESCRIPTOR sd = w32_private_sd(dir);
    PACL acl = NULL;
    BOOL has = FALSE, dfl = FALSE;
    if (!sd || !GetSecurityDescriptorDacl(sd, &has, &acl, &dfl)) e = ERROR_ACCESS_DENIED;
    else e = SetSecurityInfo(h, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION, NULL, NULL, acl, NULL);
    if (sd) LocalFree(sd);
  } else if ((mode & 077) != 0 && priv) {
    ACL empty;
    InitializeAcl(&empty, sizeof empty, ACL_REVISION);
    e = SetSecurityInfo(h, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION | UNPROTECTED_DACL_SECURITY_INFORMATION, NULL, NULL, &empty, NULL);
  }
  if (e == ERROR_SUCCESS) return 0;
  SetLastError(e);
  return w32_err();
}

#define W32_CHMOD_ACCESS (FILE_READ_ATTRIBUTES | FILE_WRITE_ATTRIBUTES | READ_CONTROL | WRITE_DAC)
static int w32_chmod(const char *path, int mode) {
  wchar_t *w = w32_path(path);
  if (!w) return -1;
  HANDLE h = w32_create(w, W32_CHMOD_ACCESS, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
  /* a socket of the system's cannot be opened as a file, only as the link it is on the disk */
  if (h == INVALID_HANDLE_VALUE) h = w32_create(w, W32_CHMOD_ACCESS, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
  int r;
  if (h == INVALID_HANDLE_VALUE) {
    r = w32_err();
  } else {
    r = w32_chmod_h(h, mode);
    CloseHandle(h);
  }
  free(w);
  return r;
}
static int w32_fchmod(int fd, int mode) {
  w32_file *f;
  HANDLE h = w32_disk(fd, EINVAL, &f);
  if (!f) return -1;
  HANDLE g = ReOpenFile(h, W32_CHMOD_ACCESS, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, FILE_FLAG_BACKUP_SEMANTICS);
  int r;
  if (g == INVALID_HANDLE_VALUE) {
    r = w32_err();
  } else {
    r = w32_chmod_h(g, mode);
    CloseHandle(g);
  }
  int e = errno;
  w32_unref(f);
  errno = e;
  return r;
}

static int w32_mkdir(const char *path, int mode) {
  if (w32_dev(path)) {
    errno = EEXIST;
    return -1;
  }
  wchar_t *w = w32_path(path);
  if (!w) return -1;
  int priv = (mode & 077) == 0; /* only its owner's from the start, or not made at all */
  SECURITY_ATTRIBUTES sa = {sizeof sa, priv ? w32_private_sd(1) : NULL, FALSE};
  if (priv && !sa.lpSecurityDescriptor) {
    free(w);
    errno = EACCES;
    return -1;
  }
  int r = CreateDirectoryW(w, priv ? &sa : NULL) ? 0 : w32_err();
  if (r) w32_notdir(w);
  if (priv) {
    int e = errno;
    LocalFree(sa.lpSecurityDescriptor);
    errno = e;
  }
  free(w);
  return r;
}

/* The name goes at once, whoever has the file open (as unlink). */
static int w32_remove(const char *path) {
  wchar_t *w = w32_path(path);
  if (!w) return -1;
  int r = 0;
  for (int i = 0;; i++) {
    r = 0;
    HANDLE h = CreateFileW(w, DELETE | FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (h == INVALID_HANDLE_VALUE) {
      r = w32_err();
    } else {
      FILE_DISPOSITION_INFO_EX d = {FILE_DISPOSITION_FLAG_DELETE | FILE_DISPOSITION_FLAG_POSIX_SEMANTICS | FILE_DISPOSITION_FLAG_IGNORE_READONLY_ATTRIBUTE};
      if (!SetFileInformationByHandle(h, FileDispositionInfoEx, &d, sizeof d)) {
        DWORD e = GetLastError();
        FILE_DISPOSITION_INFO o = {TRUE};
        if ((e == ERROR_INVALID_PARAMETER || e == ERROR_NOT_SUPPORTED || e == ERROR_INVALID_FUNCTION) && SetFileInformationByHandle(h, FileDispositionInfo, &o, sizeof o)) {
        } else {
          SetLastError(e);
          r = w32_err();
        }
      }
      CloseHandle(h);
    }
    /* a scanner, or a process that is just ending, can hold it for a moment */
    if (r == 0 || errno != EACCES || i == 7) break;
    Sleep(1u << i);
  }
  if (r) {
    int e = errno;
    errno = e;
    w32_notdir(w);
  }
  free(w);
  return r;
}

static int w32_rename(const char *from, const char *to) {
  wchar_t *a = w32_path(from), *b = a ? w32_path(to) : NULL;
  if (!b) {
    free(a);
    return -1;
  }
  int r = 0;
  DWORD fa = GetFileAttributesW(a), ta = GetFileAttributesW(b);
  if (fa != INVALID_FILE_ATTRIBUTES && ta != INVALID_FILE_ATTRIBUTES) {
    int fd = (fa & FILE_ATTRIBUTE_DIRECTORY) != 0, td = (ta & FILE_ATTRIBUTE_DIRECTORY) != 0;
    if (fd != td) {
      errno = td ? EISDIR : ENOTDIR;
      free(a);
      free(b);
      return -1;
    }
    /* a directory takes the place of an empty one */
    if (fd && td && _wcsicmp(a, b) != 0 && !RemoveDirectoryW(b)) {
      w32_err();
      free(a);
      free(b);
      return -1;
    }
  }
  /* the new name must be a full one for the handle's rename */
  wchar_t *full = NULL;
  DWORD m = GetFullPathNameW(b, 0, NULL, NULL);
  if (m) full = malloc((size_t)m * sizeof *full);
  if (full && !GetFullPathNameW(b, m, full, NULL)) {
    free(full);
    full = NULL;
  }
  for (int i = 0;; i++) {
    r = 0;
    BOOL ok = FALSE;
    HANDLE h = full ? CreateFileW(a, DELETE | SYNCHRONIZE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL) : INVALID_HANDLE_VALUE;
    if (h != INVALID_HANDLE_VALUE) {
      size_t nb = wcslen(full) * sizeof(wchar_t), sz = sizeof(FILE_RENAME_INFO) + nb + sizeof(wchar_t);
      FILE_RENAME_INFO *ri = calloc(1, sz);
      if (ri) {
        ri->Flags = FILE_RENAME_FLAG_REPLACE_IF_EXISTS | FILE_RENAME_FLAG_POSIX_SEMANTICS | 0x40 /* ignore the read-only attribute */;
        ri->FileNameLength = (DWORD)nb;
        memcpy(ri->FileName, full, nb);
        ok = SetFileInformationByHandle(h, FileRenameInfoEx, ri, (DWORD)sz);
        free(ri);
      }
      CloseHandle(h);
    }
    if (!ok) ok = MoveFileExW(a, b, MOVEFILE_REPLACE_EXISTING);
    if (!ok) r = w32_err();
    if (r == 0 || errno != EACCES || i == 7) break;
    Sleep(1u << i);
  }
  if (r) w32_notdir(b);
  free(full);
  free(a);
  free(b);
  return r;
}

static int w32_symlink(const char *target, const char *link) {
  wchar_t *t = w32_path(target), *l = t ? w32_path(link) : NULL;
  if (!l) {
    free(t);
    return -1;
  }
  /* a link says whether it leads to a directory: ask the target, seen from the link's directory */
  DWORD flags = 0x2 /* SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE */;
  int abs = t[0] == L'\\' || (t[0] && t[1] == L':');
  wchar_t *q = malloc((wcslen(l) + wcslen(t) + 2) * sizeof *q);
  if (q) {
    wchar_t *s = NULL;
    wcscpy(q, l);
    if (!abs) s = wcsrchr(q, L'\\');
    wcscpy(s ? s + 1 : q, t);
    DWORD a = GetFileAttributesW(q);
    if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY)) flags |= SYMBOLIC_LINK_FLAG_DIRECTORY;
    free(q);
  }
  int r = CreateSymbolicLinkW(l, t, flags) ? 0 : w32_err();
  free(t);
  free(l);
  return r;
}

/* readlink(2) of a symbolic link or a junction. */
static ssize_t w32_readlink(const char *path, char *buf, size_t cap) {
  wchar_t *w = w32_path(path);
  if (!w) return -1;
  HANDLE h = w32_create(w, FILE_READ_ATTRIBUTES, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
  if (h == INVALID_HANDLE_VALUE) {
    w32_err();
    w32_notdir(w);
    free(w);
    return -1;
  }
  free(w);
  /* REPARSE_DATA_BUFFER, which only the driver kit declares: tag, length (u16), reserved; then for both kinds four u16 (offset and
     length of the target, of the printed one), for a link its flags (u32), and the names */
  unsigned char *d = malloc(MAXIMUM_REPARSE_DATA_BUFFER_SIZE);
  DWORD n = 0;
  ssize_t r = -1;
  char *s = NULL;
  if (!d) {
    errno = ENOMEM;
  } else if (!w32_symlink_tag(h) || !DeviceIoControl(h, FSCTL_GET_REPARSE_POINT, NULL, 0, d, MAXIMUM_REPARSE_DATA_BUFFER_SIZE, &n, NULL) || n < 16) {
    errno = EINVAL;
  } else {
    DWORD tag;
    USHORT at[4];
    memcpy(&tag, d, sizeof tag);
    memcpy(at, d + 8, sizeof at);
    size_t names = tag == IO_REPARSE_TAG_SYMLINK ? 20 : 16;
    int i = at[3] ? 2 : 0; /* the printed name, when there is one */
    size_t off = names + at[i], len = at[i + 1];
    wchar_t *t = off + len <= n ? malloc(len + sizeof *t) : NULL;
    if (t) {
      memcpy(t, d + off, len);
      t[len / sizeof *t] = 0;
      s = w32_path_out(wcsncmp(t, L"\\??\\", 4) == 0 ? t + 4 : t);
      free(t);
    } else {
      errno = EINVAL;
    }
  }
  if (s) {
    size_t l = strlen(s);
    r = (ssize_t)(l < cap ? l : cap);
    memcpy(buf, s, (size_t)r);
    free(s);
  }
  free(d);
  CloseHandle(h);
  return r;
}

/* As realpath(path, NULL): the final path of what is there. */
static char *w32_realpath(const char *path, char *unused) {
  (void)unused;
  wchar_t *w = w32_path(path);
  if (!w) return NULL;
  HANDLE h = w32_create(w, FILE_READ_ATTRIBUTES, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
  char *s = NULL;
  if (h == INVALID_HANDLE_VALUE) {
    w32_err();
    w32_notdir(w);
  } else {
    DWORD n = GetFinalPathNameByHandleW(h, NULL, 0, 0);
    wchar_t *b = n ? malloc(((size_t)n + 1) * sizeof *b) : NULL;
    if (b && GetFinalPathNameByHandleW(h, b, n + 1, 0)) s = w32_path_out(b);
    else w32_err();
    free(b);
    CloseHandle(h);
  }
  free(w);
  return s;
}

static char *w32_getcwd(char *buf, size_t cap) {
  wchar_t w[32768];
  DWORD n = GetCurrentDirectoryW(32768, w);
  if (!n || n >= 32768) {
    w32_err();
    return NULL;
  }
  char *s = w32_path_out(w);
  if (!s) return NULL;
  size_t l = strlen(s);
  if (l + 1 > cap) {
    free(s);
    errno = ERANGE;
    return NULL;
  }
  memcpy(buf, s, l + 1);
  free(s);
  return buf;
}

static int w32_touch(const char *path) {
  wchar_t *w = w32_path(path);
  if (!w) return -1;
  HANDLE h = w32_create(w, FILE_WRITE_ATTRIBUTES, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
  int r;
  if (h == INVALID_HANDLE_VALUE) {
    r = w32_err();
  } else {
    FILETIME t;
    GetSystemTimePreciseAsFileTime(&t);
    r = SetFileTime(h, NULL, &t, &t) ? 0 : w32_err();
    CloseHandle(h);
  }
  free(w);
  return r;
}

static int w32_set_times(HANDLE h, const struct timespec ts[2]) {
  FILETIME f[2];
  for (int k = 0; k < 2; k++) {
    int64_t t = (int64_t)ts[k].tv_sec * 10000000 + ts[k].tv_nsec / 100 + INT64_C(116444736000000000);
    if (t <= 0) { errno = EINVAL; return -1; } /* before 1601, and 0 would mean "leave it" */
    f[k].dwLowDateTime = (DWORD)t;
    f[k].dwHighDateTime = (DWORD)(t >> 32);
  }
  return SetFileTime(h, NULL, &f[0], &f[1]) ? 0 : w32_err();
}
static int w32_utimens(const char *path, const struct timespec ts[2], int follow) {
  wchar_t *w = w32_path(path);
  if (!w) return -1;
  HANDLE h = w32_create(w, FILE_WRITE_ATTRIBUTES, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | (follow ? 0 : FILE_FLAG_OPEN_REPARSE_POINT), NULL);
  int r = h == INVALID_HANDLE_VALUE ? w32_err() : w32_set_times(h, ts);
  int e = errno;
  if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
  free(w);
  errno = e;
  return r;
}
static int w32_futimens(int fd, const struct timespec ts[2]) {
  w32_file *f;
  HANDLE h = w32_disk(fd, EINVAL, &f);
  if (!f) return -1;
  HANDLE g = ReOpenFile(h, FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, FILE_FLAG_BACKUP_SEMANTICS);
  int r = g == INVALID_HANDLE_VALUE ? w32_err() : w32_set_times(g, ts);
  int e = errno;
  if (g != INVALID_HANDLE_VALUE) CloseHandle(g);
  w32_unref(f);
  errno = e;
  return r;
}

static int w32_link(const char *from, const char *to) {
  wchar_t *a = w32_path(from), *b = a ? w32_path(to) : NULL;
  int r = -1;
  if (b) r = CreateHardLinkW(b, a, NULL) ? 0 : w32_err();
  int e = errno;
  free(a);
  free(b);
  errno = e;
  return r;
}

static int w32_statvfs(const char *path, struct w32_statvfs *v) {
  wchar_t *w = w32_path(path);
  if (!w) return -1;
  memset(v, 0, sizeof *v);
  wchar_t vol[1024];
  int r = 0;
  DWORD spc = 0, bps = 0, fc = 0, tc = 0;
  ULARGE_INTEGER avail, total, fr;
  if (GetFileAttributesW(w) == INVALID_FILE_ATTRIBUTES || !GetVolumePathNameW(w, vol, 1024) || !GetDiskFreeSpaceExW(vol, &avail, &total, &fr)) {
    r = w32_err();
  } else {
    if (!GetDiskFreeSpaceW(vol, &spc, &bps, &fc, &tc) || !spc || !bps) spc = 8, bps = 512;
    uint64_t c = (uint64_t)spc * bps;
    v->f_frsize = c;
    v->f_blocks = total.QuadPart / c;
    v->f_bfree = fr.QuadPart / c;
    v->f_bavail = avail.QuadPart / c;
    /* NTFS makes file records as it needs them: as many as there is room for */
    v->f_files = total.QuadPart / 1024;
    v->f_ffree = fr.QuadPart / 1024;
    v->f_favail = avail.QuadPart / 1024;
  }
  free(w);
  return r;
}

/* flock: a byte far behind any file's end is locked, so the lock is advisory as flock's is (the
   system's own locks keep others from reading and writing the locked range). */
/* A directory cannot be locked here: a file in the temporary directory, named for the directory's
   volume and number, is locked in its place. */
static HANDLE w32_dirlock(w32_file *f) {
  if (f->dirlock) return f->dirlock;
  BY_HANDLE_FILE_INFORMATION b;
  wchar_t t[MAX_PATH + 2], p[MAX_PATH + 64];
  DWORD n = GetTempPathW(MAX_PATH + 1, t);
  if (!n || n > MAX_PATH + 1 || !GetFileInformationByHandle(f->h, &b)) return NULL;
  swprintf(p, MAX_PATH + 64, L"%lseider-dirlock-%lx-%lx%08lx", t, b.dwVolumeSerialNumber, b.nFileIndexHigh, b.nFileIndexLow);
  HANDLE h = w32_create(p, GENERIC_READ | GENERIC_WRITE, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
  if (h == INVALID_HANDLE_VALUE) return NULL;
  return f->dirlock = h;
}

static int w32_flock(int fd, int op) {
  w32_file *f;
  HANDLE h = w32_disk(fd, EBADF, &f);
  if (!f) return -1;
  int want = op & (LOCK_SH | LOCK_EX), r = 0;
  OVERLAPPED o;
  memset(&o, 0, sizeof o);
  o.Offset = 0xfffffffe;
  o.OffsetHigh = 0x7fffffff;
  if (f->kind == K_DIR && !(h = w32_dirlock(f))) {
    r = w32_err();
  } else if (f->lock != want) {
    if (f->lock) {
      UnlockFileEx(h, 0, 1, 0, &o);
      f->lock = 0;
    }
    if (want) {
      if (LockFileEx(h, (want == LOCK_EX ? LOCKFILE_EXCLUSIVE_LOCK : 0) | ((op & LOCK_NB) ? LOCKFILE_FAIL_IMMEDIATELY : 0), 0, 1, 0, &o)) f->lock = want;
      else r = GetLastError() == ERROR_IO_PENDING ? (errno = EWOULDBLOCK, -1) : w32_err();
    }
  }
  int e = errno;
  w32_unref(f);
  errno = e;
  return r;
}

static int w32_fcntl(int fd, int cmd, ...) {
  int v = 0;
  if (cmd == F_SETFD || cmd == F_SETFL || cmd == F_DUPFD_CLOEXEC) {
    va_list ap;
    va_start(ap, cmd);
    v = va_arg(ap, int);
    va_end(ap);
  }
  if (cmd == F_DUPFD_CLOEXEC) return w32_dup(fd, v);
  w32_file *f = w32_get(fd);
  if (!f) return -1;
  int r = 0;
  if (cmd == F_GETFL) {
    r = f->fl;
  } else if (cmd == F_GETFD) {
    r = FD_CLOEXEC;
  } else if (cmd == F_SETFL && ((v ^ f->fl) & O_NONBLOCK)) {
    int on = (v & O_NONBLOCK) != 0;
    if (f->kind == K_SOCK) {
      u_long m = (u_long)on;
      if (ioctlsocket(f->s, (long)FIONBIO, &m) != 0) r = w32_sockerr();
    } else if (f->kind == K_PIPE && !f->h2 && (f->fl & (O_WRONLY | O_RDWR))) {
      DWORD m = PIPE_READMODE_BYTE | (on ? PIPE_NOWAIT : PIPE_WAIT);
      SetNamedPipeHandleState(f->h, &m, NULL, NULL); /* (the read end asks first: w32_read_at) */
    }
    if (r == 0) f->fl = on ? f->fl | O_NONBLOCK : f->fl & ~O_NONBLOCK;
  }
  int e = errno;
  w32_unref(f);
  errno = e;
  return r;
}

// ---- directories

struct w32_dirent {
  char *d_name;
};
typedef struct {
  HANDLE h;
  WIN32_FIND_DATAW d;
  int first;
  struct w32_dirent e;
} w32_dir;

static w32_dir *w32_opendir(const char *path) {
  wchar_t *w = w32_path(path);
  if (!w) return NULL;
  DWORD a = GetFileAttributesW(w);
  w32_dir *d = NULL;
  if (a == INVALID_FILE_ATTRIBUTES) {
    w32_err();
    w32_notdir(w);
  } else if (!(a & FILE_ATTRIBUTE_DIRECTORY)) {
    errno = ENOTDIR;
  } else {
    size_t n = wcslen(w);
    wchar_t *p = malloc((n + 3) * sizeof *p);
    d = calloc(1, sizeof *d);
    if (!p || !d) {
      free(d);
      d = NULL;
      errno = ENOMEM;
    } else {
      wcscpy(p, w);
      wcscat(p, w[n - 1] == L'\\' ? L"*" : L"\\*");
      d->first = 1;
      d->h = FindFirstFileExW(p, FindExInfoBasic, &d->d, FindExSearchNameMatch, NULL, FIND_FIRST_EX_LARGE_FETCH);
      if (d->h == INVALID_HANDLE_VALUE && GetLastError() != ERROR_FILE_NOT_FOUND) {
        w32_err();
        free(d);
        d = NULL;
      }
    }
    free(p);
  }
  free(w);
  return d;
}

static struct w32_dirent *w32_readdir(w32_dir *d) {
  if (d->h == INVALID_HANDLE_VALUE) return NULL;
  if (!d->first && !FindNextFileW(d->h, &d->d)) return NULL;
  d->first = 0;
  free(d->e.d_name);
  d->e.d_name = w32_utf8(d->d.cFileName);
  return d->e.d_name ? &d->e : NULL;
}

static int w32_closedir(w32_dir *d) {
  if (d->h != INVALID_HANDLE_VALUE) FindClose(d->h);
  free(d->e.d_name);
  free(d);
  return 0;
}

// ---- the environment and the arguments

/* getenv, UTF-8, into a buffer of the thread's. HOME and TMPDIR, which Windows has under other
   names, are answered from USERPROFILE and the system's temporary directory when they are not set. */
static char *w32_env_raw(const wchar_t *name) {
  SetLastError(0);
  DWORD n = GetEnvironmentVariableW(name, NULL, 0);
  if (!n) return GetLastError() == ERROR_ENVVAR_NOT_FOUND ? NULL : strdup("");
  wchar_t *w = malloc((size_t)n * sizeof *w);
  if (!w) return NULL;
  w[0] = 0;
  GetEnvironmentVariableW(name, w, n);
  char *s = w32_utf8(w);
  free(w);
  return s;
}
static pthread_key_t w32_env_key;
static pthread_once_t w32_env_once = PTHREAD_ONCE_INIT;
static void w32_env_make(void) { pthread_key_create(&w32_env_key, free); }
static char *w32_getenv(const char *name) {
  if (!name || !*name) return NULL;
  wchar_t *w = w32_wide(name);
  if (!w) return NULL;
  char *v = w32_env_raw(w);
  free(w);
  if (!v && strcmp(name, "HOME") == 0) {
    v = w32_env_raw(L"USERPROFILE");
    if (v) w32_slashes(v);
  }
  if (!v && strcmp(name, "TMPDIR") == 0) {
    wchar_t t[MAX_PATH + 2], l[1024];
    DWORD n = GetTempPathW(MAX_PATH + 1, t);
    if (n && n <= MAX_PATH + 1) {
      if (GetLongPathNameW(t, l, 1024) - 1 >= 1023) wcscpy(l, t);
      v = w32_path_out(l);
      size_t k = v ? strlen(v) : 0;
      if (k > 3 && v[k - 1] == '/') v[k - 1] = 0;
    }
  }
  pthread_once(&w32_env_once, w32_env_make);
  free(pthread_getspecific(w32_env_key));
  pthread_setspecific(w32_env_key, v);
  return v;
}

// ---- time

static int64_t w32_mono(void) {
  static atomic_int_least64_t freq;
  LARGE_INTEGER c;
  int64_t f = atomic_load_explicit(&freq, memory_order_relaxed);
  if (!f) {
    LARGE_INTEGER q;
    QueryPerformanceFrequency(&q);
    f = q.QuadPart;
    atomic_store_explicit(&freq, f, memory_order_relaxed);
  }
  QueryPerformanceCounter(&c);
  return c.QuadPart / f * 1000000000 + c.QuadPart % f * 1000000000 / f;
}

static int w32_clock_gettime(clockid_t id, struct timespec *t) {
  if (id == CLOCK_MONOTONIC) {
    int64_t n = w32_mono();
    t->tv_sec = (time_t)(n / 1000000000);
    t->tv_nsec = (long)(n % 1000000000);
    return 0;
  }
  FILETIME ft;
  GetSystemTimePreciseAsFileTime(&ft);
  w32_filetime((int64_t)((uint64_t)ft.dwHighDateTime << 32 | ft.dwLowDateTime), t);
  return 0;
}

/* Sleeps on a high-resolution timer: Sleep has the resolution of the system's tick (15.6 ms). */
static pthread_key_t w32_timer_key;
static pthread_once_t w32_timer_once = PTHREAD_ONCE_INIT;
static void w32_timer_close(void *h) { CloseHandle((HANDLE)h); }
static void w32_timer_make(void) { pthread_key_create(&w32_timer_key, w32_timer_close); }
static HANDLE w32_timer(void) {
  pthread_once(&w32_timer_once, w32_timer_make);
  HANDLE t = pthread_getspecific(w32_timer_key);
  if (!t) {
    t = CreateWaitableTimerExW(NULL, NULL, 0x2 /* CREATE_WAITABLE_TIMER_HIGH_RESOLUTION */, TIMER_ALL_ACCESS);
    if (!t) t = CreateWaitableTimerExW(NULL, NULL, 0, TIMER_ALL_ACCESS);
    if (t) pthread_setspecific(w32_timer_key, t);
  }
  return t;
}
static void w32_sleep(int64_t ns) {
  if (ns <= 0) return;
  HANDLE t = w32_timer();
  int64_t end = ns > INT64_MAX - w32_mono() ? INT64_MAX : w32_mono() + ns;
  for (int64_t left = ns; left > 0; left = end - w32_mono()) {
    LARGE_INTEGER d;
    d.QuadPart = -((left < 3600000000000 ? left : 3600000000000) + 99) / 100;
    if (t && SetWaitableTimer(t, &d, 0, NULL, NULL, FALSE)) WaitForSingleObject(t, INFINITE);
    else Sleep((DWORD)((left < 1000000000 ? left : 1000000000) / 1000000 + 1));
  }
}
static pthread_key_t w32_event_key;
static pthread_once_t w32_event_once = PTHREAD_ONCE_INIT;
static void w32_event_make(void) { pthread_key_create(&w32_event_key, w32_timer_close); }
/* This thread's own event (auto-reset). */
static HANDLE w32_thread_event(void) {
  pthread_once(&w32_event_once, w32_event_make);
  HANDLE e = pthread_getspecific(w32_event_key);
  if (!e) {
    e = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (e) pthread_setspecific(w32_event_key, e);
    else w32_err();
  }
  return e;
}
/* Waits for ev until `end` on the monotonic clock (-1: forever); 0 when the time is up. */
static int w32_wait_event(HANDLE ev, int64_t end) {
  if (end < 0) return WaitForSingleObject(ev, INFINITE) == WAIT_OBJECT_0;
  int64_t left = end - w32_mono();
  if (left <= 0) return WaitForSingleObject(ev, 0) == WAIT_OBJECT_0;
  HANDLE h[2] = {ev, w32_timer()};
  LARGE_INTEGER d;
  if (left > 3600000000000) left = 3600000000000;
  d.QuadPart = -(left + 99) / 100;
  if (h[1] && SetWaitableTimer(h[1], &d, 0, NULL, NULL, FALSE)) WaitForMultipleObjects(2, h, FALSE, INFINITE);
  else WaitForSingleObject(ev, (DWORD)(left / 1000000 + 1));
  return w32_mono() < end;
}
static int w32_nanosleep(const struct timespec *t, struct timespec *rem) {
  (void)rem;
  w32_sleep((int64_t)t->tv_sec * 1000000000 + t->tv_nsec);
  return 0;
}

// ---- sockets

/* A SOCKET as a descriptor. It is not inherited by child processes. */
static int w32_sock_fd(SOCKET s, int family, int stype, int fl) {
  SetHandleInformation((HANDLE)s, HANDLE_FLAG_INHERIT, 0);
  w32_file *f = w32_new(K_SOCK, INVALID_HANDLE_VALUE, s, O_RDWR | fl);
  if (!f) {
    closesocket(s);
    errno = ENOMEM;
    return -1;
  }
  f->family = family;
  f->stype = stype;
  if (stype == SOCK_DGRAM) { /* an unreachable peer is not an error of the next receive */
    BOOL off = FALSE;
    DWORD n;
    WSAIoctl(s, _WSAIOW(IOC_VENDOR, 12) /* SIO_UDP_CONNRESET */, &off, sizeof off, NULL, 0, &n, NULL, NULL);
  }
  if (fl & O_NONBLOCK) {
    u_long m = 1;
    ioctlsocket(s, (long)FIONBIO, &m);
  }
  return w32_put(f, 0);
}

static int w32_socket(int dom, int type, int proto) {
  pthread_once(&w32_once, w32_init);
  if (dom == AF_W32_NPIPE) return np_socket(type);
  if (dom == AF_UNIX && type != SOCK_STREAM) {
    errno = EPROTONOSUPPORT;
    return -1;
  }
  /* without the overlapped flag, so that a child can use it as its standard input or output */
  SOCKET s = WSASocketW(dom, type, proto, NULL, 0, W32_SOCK_FLAGS);
  if (s == INVALID_SOCKET) return w32_sockerr();
  return w32_sock_fd(s, dom, type, 0);
}

/* A socket descriptor's file with a reference, or NULL (EBADF, ENOTSOCK). */
static w32_file *w32_sock(int fd) {
  w32_file *f = w32_get(fd);
  if (f && f->kind != K_SOCK) {
    w32_unref(f);
    errno = ENOTSOCK;
    return NULL;
  }
  return f;
}
/* For a named pipe, the call is op's. */
#define W32_NP(fd, op, b, n) \
  do { \
    w32_file *g_ = w32_get(fd); \
    int np_ = g_ && g_->kind == K_NPIPE; \
    ssize_t r_ = np_ ? np_call(g_, op, b, n) : 0; \
    int e_ = errno; \
    w32_unref(g_); \
    errno = e_; \
    if (np_) return (int)r_; \
  } while (0)
#define W32_SOCK_RET(f, r) \
  do { \
    int r_ = (r), e_ = errno; \
    w32_unref(f); \
    errno = e_; \
    return r_; \
  } while (0)

/* Unix paths: the system wants `\`, and `/` comes back to Eider. */
static void w32_sun(struct sockaddr_storage *ss, char a, char b) {
  if (ss->ss_family != AF_UNIX) return;
  char *p = ((struct sockaddr_un *)ss)->sun_path;
  for (size_t i = 0; i < sizeof ((struct sockaddr_un *)0)->sun_path && p[i]; i++)
    if (p[i] == a) p[i] = b;
}

static int w32_bind(int fd, const struct sockaddr *a, socklen_t n) {
  W32_NP(fd, NP_BIND, (void *)a, 0);
  w32_file *f = w32_sock(fd);
  if (!f) return -1;
  struct sockaddr_storage ss;
  memset(&ss, 0, sizeof ss);
  memcpy(&ss, a, (size_t)n < sizeof ss ? (size_t)n : sizeof ss);
  w32_sun(&ss, '/', '\\');
  /* SO_REUSEADDR here lets another program take the port over; what POSIX programs want of it
     (bind while old connections linger) is what the system does without it. */
  if (a->sa_family != AF_UNIX && !(f->reuse && f->stype == SOCK_DGRAM)) {
    BOOL one = TRUE;
    setsockopt(f->s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char *)&one, sizeof one);
  }
  int r = bind(f->s, (struct sockaddr *)&ss, n) == 0 ? 0 : w32_sockerr();
  if (r && errno == EACCES && a->sa_family != AF_UNIX) errno = EADDRINUSE; /* held exclusively */
  W32_SOCK_RET(f, r);
}
static int w32_listen(int fd, int backlog) {
  W32_NP(fd, NP_LISTEN, NULL, 0);
  w32_file *f = w32_sock(fd);
  if (!f) return -1;
  int r = listen(f->s, backlog) == 0 ? 0 : w32_sockerr();
  if (r == 0) f->listening = 1;
  W32_SOCK_RET(f, r);
}
/* A connection that waits on the non-blocking listener l, or INVALID_SOCKET (WSAEWOULDBLOCK when none does). `accept` of a
   non-blocking socket looks whether one waits and then takes the next one, so it blocks when another process takes that one
   in between (#394). Here the system is asked for one, and when it has none at once the request is taken back: it has
   then either not happened or brought a connection, and none is lost. */
static SOCKET w32_accept_now(SOCKET l, struct sockaddr *a, socklen_t *n) {
  struct sockaddr_storage ss;
  int len = sizeof ss;
  GUID id = WSAID_ACCEPTEX;
  LPFN_ACCEPTEX accept_ex = NULL;
  DWORD k = 0, fl = 0;
  if (getsockname(l, (struct sockaddr *)&ss, &len) != 0) return INVALID_SOCKET;
  if (WSAIoctl(l, SIO_GET_EXTENSION_FUNCTION_POINTER, &id, sizeof id, &accept_ex, sizeof accept_ex, &k, NULL, NULL) != 0) return INVALID_SOCKET;
  SOCKET c = WSASocketW(ss.ss_family, SOCK_STREAM, 0, NULL, 0, W32_SOCK_FLAGS);
  if (c == INVALID_SOCKET) return c;
  char addrs[2 * (sizeof ss + 16)];
  OVERLAPPED o;
  memset(&o, 0, sizeof o);
  o.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
  int e = o.hEvent ? 0 : WSAENOBUFS;
  if (!e && !accept_ex(l, c, addrs, 0, sizeof ss + 16, sizeof ss + 16, &k, &o)) {
    e = WSAGetLastError();
    if (e == WSA_IO_PENDING) {
      CancelIoEx((HANDLE)l, &o);
      e = WSAGetOverlappedResult(l, &o, &k, TRUE, &fl) ? 0 : WSAGetLastError();
    }
  }
  if (o.hEvent) CloseHandle(o.hEvent);
  if (!e && setsockopt(c, SOL_SOCKET, SO_UPDATE_ACCEPT_CONTEXT, (const char *)&l, sizeof l) != 0) e = WSAGetLastError();
  if (!e && getpeername(c, a, n) != 0) e = WSAEWOULDBLOCK; /* it is gone again */
  if (!e) return c;
  closesocket(c);
  WSASetLastError(e == WSA_OPERATION_ABORTED ? WSAEWOULDBLOCK : e);
  return INVALID_SOCKET;
}
static int w32_accept(int fd, struct sockaddr *a, socklen_t *n) {
  W32_NP(fd, NP_ACCEPT, NULL, 0); /* (the client has no name: an unknown family in *a) */
  w32_file *f = w32_sock(fd);
  if (!f) return -1;
  SOCKET c = (f->fl & O_NONBLOCK) && atomic_load(&f->shared) && f->family != AF_UNIX ? w32_accept_now(f->s, a, n) : accept(f->s, a, n);
  int r;
  if (c == INVALID_SOCKET) {
    if (WSAGetLastError() == WSAEWOULDBLOCK) w32_rearm(f, 1);
    r = w32_sockerr();
  } else {
    u_long m = 0; /* (it has the listener's mode) */
    ioctlsocket(c, (long)FIONBIO, &m);
    w32_sun((struct sockaddr_storage *)a, '\\', '/');
    r = w32_sock_fd(c, f->family, f->stype, 0);
  }
  W32_SOCK_RET(f, r);
}
static int w32_loopback(const struct sockaddr *a) {
  if (a->sa_family == AF_INET) return (ntohl(((const struct sockaddr_in *)a)->sin_addr.s_addr) >> 24) == 127;
  if (a->sa_family == AF_INET6) return IN6_IS_ADDR_LOOPBACK(&((const struct sockaddr_in6 *)a)->sin6_addr);
  return 0;
}
static int w32_connect(int fd, const struct sockaddr *a, socklen_t n) {
  W32_NP(fd, NP_CONNECT, (void *)a, 0);
  w32_file *f = w32_sock(fd);
  if (!f) return -1;
  struct sockaddr_storage ss;
  memset(&ss, 0, sizeof ss);
  memcpy(&ss, a, (size_t)n < sizeof ss ? (size_t)n : sizeof ss);
  w32_sun(&ss, '/', '\\');
  if (f->stype == SOCK_STREAM && w32_loopback(a)) {
    /* a refused connection to this machine is refused at once, not after three tries (2 s) */
    TCP_INITIAL_RTO_PARAMETERS p = {TCP_INITIAL_RTO_UNSPECIFIED_RTT, TCP_INITIAL_RTO_NO_SYN_RETRANSMISSIONS};
    DWORD k;
    WSAIoctl(f->s, SIO_TCP_INITIAL_RTO, &p, sizeof p, NULL, 0, &k, NULL, NULL);
  }
  int r = 0;
  if (connect(f->s, (struct sockaddr *)&ss, n) != 0) {
    int e = WSAGetLastError();
    if (e == WSAEWOULDBLOCK) {
      f->connecting = 1;
      errno = EINPROGRESS;
      r = -1;
    } else {
      WSASetLastError(e);
      r = w32_sockerr();
      if (a->sa_family == AF_UNIX && errno == EINVAL) errno = ENOENT;
    }
  }
  W32_SOCK_RET(f, r);
}
static int w32_shutdown(int fd, int how) {
  w32_file *f = w32_sock(fd);
  if (!f) {
    w32_file *g = w32_get(fd);
    if (g && g->kind == K_NPIPE) errno = EOPNOTSUPP; /* it has no end of one direction alone */
    w32_unref(g);
    return -1;
  }
  int r = shutdown(f->s, how) == 0 ? 0 : w32_sockerr();
  W32_SOCK_RET(f, r);
}
static int w32_name(int fd, struct sockaddr *a, socklen_t *n, int peer) {
  W32_NP(fd, NP_NAME, a, 0);
  w32_file *f = w32_sock(fd);
  if (!f) return -1;
  int r = 0;
  if (f->pair) { /* a pair has no names */
    a->sa_family = AF_UNIX;
    *n = (socklen_t)offsetof(struct sockaddr_un, sun_path);
  } else if ((peer ? getpeername(f->s, a, n) : getsockname(f->s, a, n)) != 0) {
    r = 0;
    if (!peer && WSAGetLastError() == WSAEINVAL) { /* not bound yet: the wildcard address */
      a->sa_family = (ADDRESS_FAMILY)f->family;
      *n = f->family == AF_INET ? (socklen_t)sizeof(struct sockaddr_in) : f->family == AF_INET6 ? (socklen_t)sizeof(struct sockaddr_in6) : (socklen_t)offsetof(struct sockaddr_un, sun_path);
    } else {
      r = w32_sockerr();
    }
  } else {
    w32_sun((struct sockaddr_storage *)a, '\\', '/');
  }
  W32_SOCK_RET(f, r);
}
static int w32_getsockname(int fd, struct sockaddr *a, socklen_t *n) { return w32_name(fd, a, n, 0); }
static int w32_getpeername(int fd, struct sockaddr *a, socklen_t *n) { return w32_name(fd, a, n, 1); }

static int w32_setsockopt(int fd, int level, int name, const void *v, socklen_t n) {
  w32_file *f = w32_sock(fd);
  if (!f) return -1;
  int r = 0;
  if (level == SOL_SOCKET && (name == SO_RCVTIMEO || name == SO_SNDTIMEO)) {
    const struct timeval *tv = v;
    int64_t ms = (int64_t)tv->tv_sec * 1000 + (tv->tv_usec + 999) / 1000;
    DWORD d = ms > INT_MAX ? INT_MAX : (DWORD)ms;
    if (setsockopt(f->s, level, name, (const char *)&d, sizeof d) != 0) r = w32_sockerr();
  } else {
    if (level == SOL_SOCKET && name == SO_REUSEADDR) f->reuse = *(const int *)v != 0;
    if (level == SOL_SOCKET && name == SO_REUSEADDR && f->stype != SOCK_DGRAM) { /* w32_bind */
    } else if (setsockopt(f->s, level, name, v, n) != 0) {
      r = w32_sockerr();
    }
  }
  W32_SOCK_RET(f, r);
}
static int w32_getsockopt(int fd, int level, int name, void *v, socklen_t *n) {
  if (level == SOL_SOCKET && name == SO_ERROR) {
    w32_file *g = w32_get(fd);
    if (g && g->kind == K_NPIPE) {
      *(int *)v = (int)np_call(g, NP_ERROR, NULL, 0);
      w32_unref(g);
      return 0;
    }
    w32_unref(g);
  }
  w32_file *f = w32_sock(fd);
  if (!f) return -1;
  int r = 0;
  if (level == SOL_SOCKET && (name == SO_RCVTIMEO || name == SO_SNDTIMEO)) {
    DWORD d = 0;
    int l = sizeof d;
    struct timeval *tv = v;
    if (getsockopt(f->s, level, name, (char *)&d, &l) != 0) r = w32_sockerr();
    tv->tv_sec = (long)(d / 1000);
    tv->tv_usec = (long)(d % 1000) * 1000;
  } else if (level == SOL_SOCKET && name == SO_REUSEADDR) {
    *(int *)v = f->reuse;
  } else {
    memset(v, 0, (size_t)*n); /* (a boolean comes back as one byte or four) */
    if (getsockopt(f->s, level, name, v, n) != 0) r = w32_sockerr();
    else if (level == SOL_SOCKET && name == SO_ERROR) {
      int e = *(int *)v;
      *(int *)v = e ? w32_errno_of((DWORD)e) : 0;
    }
  }
  W32_SOCK_RET(f, r);
}

static ssize_t w32_send(int fd, const void *b, size_t n, int flags) {
  (void)flags;
  W32_NP(fd, NP_WRITE, (void *)b, n);
  w32_file *f = w32_sock(fd);
  if (!f) return -1;
  int r = (int)w32_send_f(f, b, n, NULL, 0);
  W32_SOCK_RET(f, r);
}
static ssize_t w32_sendto(int fd, const void *b, size_t n, int flags, const struct sockaddr *a, socklen_t al) {
  (void)flags;
  w32_file *f = w32_sock(fd);
  if (!f) return -1;
  int r = (int)w32_send_f(f, b, n, a, al);
  W32_SOCK_RET(f, r);
}
static ssize_t w32_recv(int fd, void *b, size_t n, int flags) {
  W32_NP(fd, flags & MSG_PEEK ? NP_PEEK : NP_READ, b, n);
  w32_file *f = w32_sock(fd);
  if (!f) return -1;
  int r = (int)w32_recv_f(f, b, n, flags, NULL, NULL);
  W32_SOCK_RET(f, r);
}
static ssize_t w32_recvfrom(int fd, void *b, size_t n, int flags, struct sockaddr *a, socklen_t *al) {
  w32_file *f = w32_sock(fd);
  if (!f) return -1;
  int r = (int)w32_recv_f(f, b, n, flags, a, al);
  W32_SOCK_RET(f, r);
}

/* sendmsg with SCM_RIGHTS, over a pair of ours: copies of the handles go into the process that has the other end, or stay here until it
   fetches them, and the shared memory says which byte they belong to. nfds descriptors in `list`, a u32 each. */
static ssize_t w32_send_fds(int fd, const unsigned char *list, int nfds, const void *b, size_t n) {
  w32_file *f = w32_sock(fd);
  if (!f) return -1;
  int r = -1, to = 1 - f->end;
  if (!f->sh || nfds > W32_LIST_MAX) {
    errno = EOPNOTSUPP;
    W32_SOCK_RET(f, r);
  }
  pthread_mutex_lock(&f->mu);
  w32_list *l = NULL;
  for (;;) {
    w32_lock_shared(f);
    for (int i = 0; i < W32_LISTS && !l; i++)
      if (!f->sh->l[i].n) l = &f->sh->l[i];
    if (l) break;
    w32_unlock_shared(f); /* no room: as with bytes, wait for the other side */
    WSAPOLLFD p = {f->s, POLLWRNORM, 0};
    if (WSAPoll(&p, 1, 0) > 0 && (p.revents & (POLLHUP | POLLERR))) {
      errno = EPIPE;
      goto out;
    }
    if (f->fl & O_NONBLOCK) {
      w32_rearm(f, 2);
      errno = EAGAIN;
      goto out;
    }
    Sleep(1);
  }
  HANDLE p = w32_who_open(f->sh->holder[to]);
  int k = 0;
  for (int again = 0; again < 2; again++) {
    if (!p) p = GetCurrentProcess();
    for (k = 0; k < nfds; k++) {
      uint32_t one;
      memcpy(&one, list + 4 * k, 4);
      if (w32_pack((int)one, p, FALSE, &l->g[k]) != 0) break;
    }
    if (k == nfds || p == GetCurrentProcess() || errno == EBADF || errno == EINVAL) break;
    int e = errno; /* that process ended just now, or is not ours to change */
    w32_given_close(p, l->g, k);
    w32_who_close(p);
    p = NULL;
    k = 0;
    errno = e;
  }
  if (k < nfds) {
    int e = errno;
    w32_given_close(p, l->g, k);
    w32_unlock_shared(f);
    w32_who_close(p);
    errno = e;
    goto out;
  }
  l->at = atomic_load(&f->sh->sent[f->end]);
  l->to = to;
  l->owner = w32_who_is(p);
  l->n = nfds;
  atomic_fetch_add(&f->sh->waiting[to], 1);
  w32_unlock_shared(f);
  w32_who_close(p);
  r = (int)w32_send_raw(f, b, n, NULL, 0);
  if (r <= 0) { /* no byte to go with */
    int e = errno;
    w32_lock_shared(f);
    w32_list_drop(f, l);
    w32_unlock_shared(f);
    errno = e;
  }
out:;
  int e = errno;
  pthread_mutex_unlock(&f->mu);
  errno = e;
  W32_SOCK_RET(f, r);
}

/* recvmsg: up to n bytes, and the descriptors that came with them in fds (room for W32_LIST_MAX), *count how many. At most one list
   at a time. Two threads that receive from one end at once get bytes and files in no particular order. */
static ssize_t w32_recv_fds(int fd, void *b, size_t n, int *fds, int *count) {
  *count = 0;
  w32_file *f = w32_sock(fd);
  if (!f) return -1;
  int r;
  if (!f->sh) {
    r = (int)w32_recv_f(f, b, n, 0, NULL, NULL);
    W32_SOCK_RET(f, r);
  }
  for (;;) {
    char c;
    r = (int)w32_recv_f(f, &c, 1, MSG_PEEK, NULL, NULL); /* waits, without the lock */
    if (r <= 0) W32_SOCK_RET(f, r);
    w32_lock_shared(f);
    WSAPOLLFD p = {f->s, POLLRDNORM, 0};
    if (WSAPoll(&p, 1, 0) > 0) break;
    w32_unlock_shared(f); /* another thread was faster */
  }
  uint64_t got = atomic_load(&f->sh->got[f->end]);
  w32_list *one = NULL, *two = NULL; /* the next lists that wait for this end */
  for (int i = 0; i < W32_LISTS; i++) {
    w32_list *l = &f->sh->l[i];
    if (!l->n || l->to != f->end || l->at < got) continue;
    if (!one || l->at < one->at) two = one, one = l;
    else if (!two || l->at < two->at) two = l;
  }
  if (two && two->at - got < n) n = (size_t)(two->at - got);
  int k = recv(f->s, b, n > INT_MAX ? INT_MAX : (int)n, 0);
  if (k < 0) {
    w32_sockerr();
    int e = errno;
    w32_unlock_shared(f);
    errno = e;
    r = -1;
    W32_SOCK_RET(f, r);
  }
  r = k;
  got = atomic_fetch_add(&f->sh->got[f->end], (uint64_t)k) + (uint64_t)k;
  w32_list *mine = NULL;
  int came = one && one->at < got;
  if (came) {
    mine = malloc(sizeof *mine);
    if (mine) {
      *mine = *one;
      mine->n = w32_list_n(mine);
      one->n = 0;
      atomic_fetch_sub(&f->sh->waiting[f->end], 1);
    } else {
      w32_list_drop(f, one);
    }
  }
  w32_unlock_shared(f);
  if (came && !mine) {
    errno = ENOMEM;
    r = -1;
  }
  if (mine) {
    HANDLE p = w32_who_open(mine->owner);
    int bad = !p;
    for (int i = 0; i < mine->n; i++) {
      w32_given g = mine->g[i];
      if (p && p != GetCurrentProcess()) { /* they waited in the sender, or in a process that had this end before */
        uint64_t *h[3] = {&g.h, &g.map, &g.smu};
        int miss = 0;
        for (int j = 0; j < 3; j++) {
          HANDLE d = NULL;
          if (*h[j] && !DuplicateHandle(p, (HANDLE)(uintptr_t)*h[j], GetCurrentProcess(), &d, 0, FALSE, DUPLICATE_SAME_ACCESS | DUPLICATE_CLOSE_SOURCE)) miss = 1;
          *h[j] = (uint64_t)(uintptr_t)d;
        }
        if (miss) {
          w32_given_close(GetCurrentProcess(), &g, 1);
          bad = 1;
          continue;
        }
      }
      if (!p) continue;
      w32_file *x = bad ? NULL : w32_unpack(&g, 1);
      if (bad) w32_given_close(GetCurrentProcess(), &g, 1);
      int d = x ? w32_put(x, 0) : -1;
      if (d < 0) bad = 1;
      else fds[(*count)++] = d;
    }
    w32_who_close(p);
    free(mine);
    if (bad) { /* not all of them: none */
      for (int i = 0; i < *count; i++) w32_close(fds[i]);
      *count = 0;
      errno = EMFILE;
      r = -1;
    }
  }
  W32_SOCK_RET(f, r);
}

/* Two connected stream sockets on the loopback address. The listener lives for one connection,
   and that the connection is ours is checked by its port. */
static int w32_tcp_pair(SOCKET p[2]) {
  SOCKET l = WSASocketW(AF_INET, SOCK_STREAM, 0, NULL, 0, W32_SOCK_FLAGS), a = INVALID_SOCKET, b = INVALID_SOCKET;
  struct sockaddr_in s, me, peer;
  int n = sizeof s, ok = 0;
  memset(&s, 0, sizeof s);
  s.sin_family = AF_INET;
  s.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (l != INVALID_SOCKET && bind(l, (struct sockaddr *)&s, sizeof s) == 0 && getsockname(l, (struct sockaddr *)&s, &n) == 0 && listen(l, 1) == 0) {
    a = WSASocketW(AF_INET, SOCK_STREAM, 0, NULL, 0, W32_SOCK_FLAGS);
    if (a != INVALID_SOCKET && connect(a, (struct sockaddr *)&s, sizeof s) == 0) {
      n = sizeof me;
      if (getsockname(a, (struct sockaddr *)&me, &n) == 0) {
        for (int i = 0; i < 16 && !ok; i++) {
          n = sizeof peer;
          b = accept(l, (struct sockaddr *)&peer, &n);
          if (b == INVALID_SOCKET) break;
          ok = peer.sin_port == me.sin_port && peer.sin_addr.s_addr == me.sin_addr.s_addr;
          if (!ok) closesocket(b);
        }
      }
    }
  }
  if (!ok) {
    int e = WSAGetLastError();
    if (a != INVALID_SOCKET) closesocket(a);
    if (l != INVALID_SOCKET) closesocket(l);
    WSASetLastError(e ? e : WSAECONNABORTED);
    return w32_sockerr();
  }
  closesocket(l);
  BOOL one = TRUE;
  setsockopt(a, IPPROTO_TCP, TCP_NODELAY, (const char *)&one, sizeof one);
  setsockopt(b, IPPROTO_TCP, TCP_NODELAY, (const char *)&one, sizeof one);
  p[0] = a;
  p[1] = b;
  return 0;
}

/* The same over a Unix socket in the temporary directory, whose file is gone again at once: no
   port is used up. -1 where the system refuses (the caller takes the loopback address). */
static int w32_unix_pair(SOCKET p[2]) {
  static atomic_uint seq;
  static atomic_int bad;
  if (atomic_load(&bad)) return -1;
  struct sockaddr_un s;
  memset(&s, 0, sizeof s);
  s.sun_family = AF_UNIX;
  wchar_t t[MAX_PATH + 2], path[MAX_PATH + 40];
  DWORD k = GetTempPathW(MAX_PATH + 1, t);
  if (!k || k > MAX_PATH + 1) return -1;
  unsigned r = 0;
  BCryptGenRandom(NULL, (PUCHAR)&r, sizeof r, BCRYPT_USE_SYSTEM_PREFERRED_RNG);
  swprintf(path, MAX_PATH + 40, L"%lsei%lx-%x-%x.sock", t, GetCurrentProcessId(), atomic_fetch_add(&seq, 1), r);
  if (!WideCharToMultiByte(CP_UTF8, 0, path, -1, s.sun_path, sizeof s.sun_path, NULL, NULL)) {
    atomic_store(&bad, 1);
    return -1;
  }
  SOCKET l = WSASocketW(AF_UNIX, SOCK_STREAM, 0, NULL, 0, W32_SOCK_FLAGS), a = INVALID_SOCKET, b = INVALID_SOCKET;
  if (l != INVALID_SOCKET && bind(l, (struct sockaddr *)&s, sizeof s) == 0) {
    if (listen(l, 1) == 0) {
      a = WSASocketW(AF_UNIX, SOCK_STREAM, 0, NULL, 0, W32_SOCK_FLAGS);
      if (a != INVALID_SOCKET && connect(a, (struct sockaddr *)&s, sizeof s) == 0) b = accept(l, NULL, NULL);
    }
    DeleteFileW(path);
  }
  if (l != INVALID_SOCKET) closesocket(l);
  if (b == INVALID_SOCKET) {
    if (a != INVALID_SOCKET) closesocket(a);
    atomic_store(&bad, 1);
    return -1;
  }
  int size = 65536;
  for (int i = 0; i < 2; i++) {
    setsockopt(i ? b : a, SOL_SOCKET, SO_SNDBUF, (const char *)&size, sizeof size);
    setsockopt(i ? b : a, SOL_SOCKET, SO_RCVBUF, (const char *)&size, sizeof size);
  }
  p[0] = a;
  p[1] = b;
  return 0;
}

static int w32_udp_pair(SOCKET p[2]) {
  struct sockaddr_in s[2];
  p[0] = p[1] = INVALID_SOCKET;
  int ok = 1;
  for (int i = 0; i < 2 && ok; i++) {
    int n = sizeof s[i];
    memset(&s[i], 0, sizeof s[i]);
    s[i].sin_family = AF_INET;
    s[i].sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    p[i] = WSASocketW(AF_INET, SOCK_DGRAM, 0, NULL, 0, W32_SOCK_FLAGS);
    ok = p[i] != INVALID_SOCKET && bind(p[i], (struct sockaddr *)&s[i], sizeof s[i]) == 0 && getsockname(p[i], (struct sockaddr *)&s[i], &n) == 0;
  }
  ok = ok && connect(p[0], (struct sockaddr *)&s[1], sizeof s[1]) == 0 && connect(p[1], (struct sockaddr *)&s[0], sizeof s[0]) == 0;
  if (ok) return 0;
  int e = WSAGetLastError();
  for (int i = 0; i < 2; i++)
    if (p[i] != INVALID_SOCKET) closesocket(p[i]);
  WSASetLastError(e);
  return w32_sockerr();
}

static int w32_pair(int type, int fds[2], int pipe_ends) {
  SOCKET p[2];
  pthread_once(&w32_once, w32_init);
  if (type == SOCK_DGRAM ? w32_udp_pair(p) != 0 : w32_unix_pair(p) != 0 && w32_tcp_pair(p) != 0) return -1;
  fds[0] = w32_sock_fd(p[0], AF_UNIX, type, 0);
  if (fds[0] < 0) {
    closesocket(p[1]);
    return -1;
  }
  fds[1] = w32_sock_fd(p[1], AF_UNIX, type, 0);
  if (fds[1] < 0) {
    int e = errno;
    w32_close(fds[0]);
    errno = e;
    return -1;
  }
  for (int i = 0; i < 2; i++) {
    w32_file *f = w32_get(fds[i]);
    f->pair = 1;
    if (pipe_ends) {
      f->is_pipe = i + 1;
      f->fl = (f->fl & ~O_RDWR) | (i ? O_WRONLY : O_RDONLY);
    }
    w32_unref(f);
  }
  if (type == SOCK_STREAM && !pipe_ends) { /* files can go over it */
    w32_file *a = w32_get(fds[0]), *b = w32_get(fds[1]);
    int r = a && b ? w32_share(a, b) : -1, e = errno;
    w32_unref(a);
    w32_unref(b);
    if (r != 0) {
      w32_close(fds[0]);
      w32_close(fds[1]);
      errno = e;
      return -1;
    }
  }
  return 0;
}

/* A pipe is a pair of sockets, each used one way: the system can wait for a socket, and not for a
   pipe, together with other descriptors. */
static int w32_pipe(int fds[2]) { return w32_pair(SOCK_STREAM, fds, 1); }

static int w32_getaddrinfo(const char *host, const char *serv, const struct addrinfo *h, struct addrinfo **res) {
  pthread_once(&w32_once, w32_init);
  if (!host && !serv) return EAI_NONAME;
  return getaddrinfo(host, serv, h, res);
}
static const char *w32_gai_strerror(int e) {
  switch (e) {
  case EAI_NONAME: return "Name or service not known";
  case EAI_AGAIN: return "Temporary failure in name resolution";
  case EAI_FAIL: return "Non-recoverable failure in name resolution";
  case EAI_FAMILY: return "ai_family not supported";
  case EAI_SOCKTYPE: return "ai_socktype not supported";
  case EAI_SERVICE: return "Servname not supported for ai_socktype";
  case EAI_MEMORY: return "Memory allocation failure";
  case EAI_BADFLAGS: return "Bad value for ai_flags";
  case EAI_OVERFLOW: return "Argument buffer overflow";
  default: return "Unknown error";
  }
}

// ---- readiness

/* What a pipe, a console or a file has now: POLL* flags. */
typedef struct {
  union { LONG st; PVOID p; } u;
  ULONG_PTR info;
} w32_iosb;
typedef struct {
  ULONG type, config, max, cur, in_quota, read_avail, out_quota, write_quota, state, end;
} w32_pipe_local;
typedef LONG(NTAPI *w32_ntq)(HANDLE, w32_iosb *, void *, ULONG, int);
static w32_ntq w32_ntq_fn;
static pthread_once_t w32_ntq_once = PTHREAD_ONCE_INIT;
static void w32_ntq_make(void) {
  w32_ntq_fn = (w32_ntq)(void *)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationFile");
}

static short w32_ready(w32_file *f, short ev, int64_t waited) {
  short r = 0;
  if (f->kind == K_NPIPE) return np_ready(f->np, ev);
  if (f->kind == K_PIPE) {
    if (ev & POLLIN) {
      DWORD avail = 0;
      if (!PeekNamedPipe(f->h, NULL, 0, NULL, &avail, NULL)) {
        DWORD e = GetLastError();
        r |= e == ERROR_BROKEN_PIPE || e == ERROR_PIPE_NOT_CONNECTED ? POLLHUP : POLLIN;
      } else if (avail) {
        r |= POLLIN;
      }
    }
    if ((ev & POLLOUT) && f->h2) {
      r |= POLLOUT;
    } else if (ev & POLLOUT) {
      pthread_once(&w32_ntq_once, w32_ntq_make);
      w32_iosb io;
      w32_pipe_local pl;
      memset(&pl, 0, sizeof pl);
      if (!w32_ntq_fn || w32_ntq_fn(f->h, &io, &pl, sizeof pl, 24 /* FilePipeLocalInformation */) < 0) r |= POLLOUT;
      else if (pl.state != 3 /* connected */) r |= POLLERR;
      /* a reader that waits takes its size off the room that is reported, so no room for a while
         does not mean that a write would wait */
      else if (pl.write_quota > 0 || waited > 10000000) r |= POLLOUT;
    }
    return r;
  }
  if (f->kind == K_CHAR) {
    DWORD m;
    if ((ev & POLLIN) && GetConsoleMode(f->h, &m)) {
      INPUT_RECORD ir[32];
      DWORD n = 0;
      if (PeekConsoleInputW(f->h, ir, 32, &n))
        for (DWORD i = 0; i < n; i++)
          if (ir[i].EventType == KEY_EVENT && ir[i].Event.KeyEvent.bKeyDown && ir[i].Event.KeyEvent.uChar.UnicodeChar == L'\r') r |= POLLIN;
      if (n == 32) r |= POLLIN;
      return (short)(r | (ev & POLLOUT));
    }
  }
  return (short)(ev & (POLLIN | POLLOUT)); /* a file, the null device: always */
}

/* What WSAPoll answers for a socket, as poll(2) would. */
static short w32_sock_events(w32_file *f, short ev, short re) {
  short r = 0;
  if (re & POLLNVAL) return POLLNVAL;
  if (re & (POLLRDNORM | POLLRDBAND)) r |= POLLIN;
  if (re & POLLWRNORM) r |= POLLOUT;
  if (re & POLLERR) r |= POLLERR;
  if (re & POLLHUP) {
    r |= POLLHUP;
    if (!f->is_pipe) r |= ev & POLLIN; /* the end of the stream can be read */
  }
  if (f->is_pipe == 2 && (r & POLLHUP)) r = (short)((r & ~POLLHUP) | POLLERR); /* nobody reads any more */
  if (f->is_pipe == 1) r &= (short)~POLLERR;
  if (f->connecting && (r & (POLLERR | POLLHUP))) r |= ev & POLLOUT; /* the connection failed: SO_ERROR says how */
  if (r) f->connecting = 0;
  return r;
}

static int w32_wsa_ms(int64_t ns) { /* rounded up, so that a wait never ends early */
  if (ns < 0) return -1;
  int64_t ms = ns / 1000000 + (ns % 1000000 != 0);
  return ms > 3600000 ? 3600000 : (int)ms;
}

/* poll(2) with the timeout in nanoseconds (< 0 forever). Sockets are waited for by the system; for
   pipes and consoles it is asked again and again, at most 100 times a second once it lasts. A poller
   is woken for a named pipe. */
static int w32_poll_files(w32_file **fs, struct w32_pollfd *p, nfds_t n, int64_t ns, int poller) {
  WSAPOLLFD sm[16], *ws = n <= 16 ? sm : malloc(n * sizeof *ws);
  if (!ws) { errno = ENOMEM; return -1; }
  int64_t start = w32_mono(), end = ns < 0 ? INT64_MAX : ns > INT64_MAX - start ? INT64_MAX : start + ns;
  int count = 0;
  for (int round = 0;; round++) {
    int64_t now = w32_mono();
    int soft = 0, nsock = 0;
    count = 0;
    for (nfds_t i = 0; i < n; i++) {
      p[i].revents = 0;
      if (p[i].fd < 0) continue;
      if (!fs[i]) p[i].revents = POLLNVAL;
      else if (fs[i]->kind == K_SOCK) {
        ws[nsock].fd = fs[i]->s;
        ws[nsock].events = (short)(((p[i].events & POLLIN) ? POLLRDNORM : 0) | ((p[i].events & POLLOUT) ? POLLWRNORM : 0));
        ws[nsock].revents = 0;
        nsock++;
      } else {
        p[i].revents = w32_ready(fs[i], p[i].events, now - start);
        soft += !(poller && fs[i]->kind == K_NPIPE);
      }
      if (p[i].revents) count++;
    }
    int64_t left = count ? 0 : ns < 0 ? -1 : end > now ? end - now : 0;
    /* WSAPoll has the resolution of the system's tick (15.6 ms): the last stretch of a time-out is
       waited for in short sleeps */
    int fine = nsock && !soft && left > 0 && left <= 20000000;
    if (nsock && !soft && left > 20000000) left -= 17000000;
    if (soft && left != 0) {
      int64_t step = round < 4 ? 50000 : round < 200 ? 500000 : 10000000;
      if (left < 0 || left > step) left = step;
      if (nsock == 0 || left < 1000000) { /* (WSAPoll waits a tick at least) */
        if (round >= 1) w32_sleep(left);
        else SwitchToThread();
        left = 0;
      }
    }
    if (nsock) {
      if (WSAPoll(ws, (ULONG)nsock, fine ? 0 : w32_wsa_ms(left)) == SOCKET_ERROR) {
        count = w32_sockerr();
        break;
      }
      int k = 0;
      for (nfds_t i = 0; i < n; i++) {
        if (p[i].fd < 0 || !fs[i] || fs[i]->kind != K_SOCK) continue;
        p[i].revents = w32_sock_events(fs[i], p[i].events, ws[k++].revents);
        if (p[i].revents) count++;
      }
    } else if (!soft && left != 0) {
      w32_sleep(left < 0 ? 3600000000000 : left);
    }
    if (count || (ns >= 0 && w32_mono() >= end)) break;
    if (fine) w32_sleep(left < 500000 ? left : 500000);
  }
  if (ws != sm) free(ws);
  return count;
}

static int w32_poll_ns(struct w32_pollfd *p, nfds_t n, int64_t ns) {
  w32_file *sm[16], **fs = n <= 16 ? sm : malloc(n * sizeof *fs);
  if (!fs) { errno = ENOMEM; return -1; }
  for (nfds_t i = 0; i < n; i++) fs[i] = p[i].fd < 0 ? NULL : w32_get(p[i].fd);
  int r = w32_poll_files(fs, p, n, ns, 0);
  int e = errno;
  for (nfds_t i = 0; i < n; i++) w32_unref(fs[i]);
  if (fs != sm) free(fs);
  errno = e;
  return r;
}
static int w32_poll(struct w32_pollfd *p, nfds_t n, int ms) { return w32_poll_ns(p, n, ms < 0 ? -1 : (int64_t)ms * 1000000); }

/* A poller (epoll's place): the registrations, waited for with w32_poll_files. An edge-triggered
   one reports a direction once and then again after an operation on the descriptor had to wait
   (w32_rearm), which is the point up to which a program has to go anyway. */
typedef struct {
  w32_file *f; /* without a reference: w32_forget comes before the file goes */
  int fd, interest, off; /* off: directions not asked for now (edge, one-shot) */
  uint64_t token;
} w32_reg;
struct w32_poller {
  w32_reg *r;
  size_t n, cap, next;
  int waiting, wake[2];
  struct w32_poller *link;
};
static pthread_mutex_t w32_pl_mu = PTHREAD_MUTEX_INITIALIZER; /* every poller */
static struct w32_poller *w32_pollers;

static void w32_poke(struct w32_poller *p) {
  if (p->waiting) (void)!w32_write(p->wake[1], "x", 1);
}

static int w32_poll_new(void) {
  struct w32_poller *p = calloc(1, sizeof *p);
  if (!p || w32_pipe(p->wake) != 0) {
    if (!p) errno = ENOMEM;
    free(p);
    return -1;
  }
  w32_fcntl(p->wake[0], F_SETFL, O_NONBLOCK);
  w32_fcntl(p->wake[1], F_SETFL, O_WRONLY | O_NONBLOCK);
  w32_file *f = w32_new(K_POLL, INVALID_HANDLE_VALUE, INVALID_SOCKET, O_RDWR);
  if (!f) {
    w32_close(p->wake[0]);
    w32_close(p->wake[1]);
    free(p);
    return -1;
  }
  f->poll = p;
  pthread_mutex_lock(&w32_pl_mu);
  p->link = w32_pollers;
  w32_pollers = p;
  pthread_mutex_unlock(&w32_pl_mu);
  return w32_put(f, 0);
}

static void w32_poll_free(struct w32_poller *p) {
  pthread_mutex_lock(&w32_pl_mu);
  for (struct w32_poller **q = &w32_pollers; *q; q = &(*q)->link)
    if (*q == p) {
      *q = p->link;
      break;
    }
  for (size_t i = 0; i < p->n; i++) atomic_fetch_sub(&p->r[i].f->watched, 1);
  pthread_mutex_unlock(&w32_pl_mu);
  w32_close(p->wake[0]);
  w32_close(p->wake[1]);
  free(p->r);
  free(p);
}

/* The last descriptor of f is closed: its registrations end. */
static void w32_forget(w32_file *f) {
  pthread_mutex_lock(&w32_pl_mu);
  for (struct w32_poller *p = w32_pollers; p; p = p->link)
    for (size_t i = 0; i < p->n;) {
      if (p->r[i].f != f) {
        i++;
        continue;
      }
      p->r[i] = p->r[--p->n];
      atomic_fetch_sub(&f->watched, 1);
      w32_poke(p);
    }
  pthread_mutex_unlock(&w32_pl_mu);
}

static void w32_rearm(w32_file *f, int dir) {
  if (!atomic_load(&f->watched)) return;
  int e = errno;
  pthread_mutex_lock(&w32_pl_mu);
  for (struct w32_poller *p = w32_pollers; p; p = p->link)
    for (size_t i = 0; i < p->n; i++)
      if (p->r[i].f == f && (p->r[i].interest & 4) && !(p->r[i].interest & 8) && (p->r[i].off & dir)) {
        p->r[i].off &= ~dir;
        w32_poke(p);
      }
  pthread_mutex_unlock(&w32_pl_mu);
  errno = e;
}

/* op 0 add, 1 modify, 2 remove. */
static int w32_poll_ctl(int pfd, int op, int fd, int interest, uint64_t token) {
  w32_file *pf = w32_get(pfd);
  if (!pf) return -1;
  w32_file *f = w32_get(fd);
  int r = -1;
  if (!f) {
    errno = EBADF;
  } else if (pf->kind != K_POLL || f == pf) {
    errno = EINVAL;
  } else if (f->kind == K_FILE || f->kind == K_DIR || f->kind == K_POLL) {
    errno = EPERM; /* as epoll answers for a file */
  } else {
    struct w32_poller *p = pf->poll;
    pthread_mutex_lock(&w32_pl_mu);
    size_t i = 0;
    while (i < p->n && !(p->r[i].f == f && p->r[i].fd == fd)) i++;
    if (op == 0 ? i < p->n : i == p->n) {
      errno = op == 0 ? EEXIST : ENOENT;
    } else if (op == 2) {
      p->r[i] = p->r[--p->n];
      atomic_fetch_sub(&f->watched, 1);
      r = 0;
    } else {
      if (i == p->cap) {
        size_t c = p->cap ? p->cap * 2 : 16;
        w32_reg *q = realloc(p->r, c * sizeof *q);
        if (q) {
          p->r = q;
          p->cap = c;
        }
      }
      if (i == p->cap) {
        errno = ENOMEM;
      } else {
        if (op == 0) {
          p->n++;
          atomic_fetch_add(&f->watched, 1);
        }
        p->r[i] = (w32_reg){f, fd, interest, 0, token};
        r = 0;
      }
    }
    if (r == 0) w32_poke(p);
    pthread_mutex_unlock(&w32_pl_mu);
  }
  int e = errno;
  w32_unref(f);
  w32_unref(pf);
  errno = e;
  return r;
}

typedef struct {
  uint64_t token;
  uint32_t flags;
} w32_event;

/* At most max events into ev: ABI.md's flags. */
static int w32_poll_wait(int pfd, w32_event *ev, int max, int64_t ns) {
  w32_file *pf = w32_get(pfd);
  if (!pf) return -1;
  if (pf->kind != K_POLL) {
    w32_unref(pf);
    errno = EINVAL;
    return -1;
  }
  struct w32_poller *p = pf->poll;
  int64_t start = w32_mono(), end = ns < 0 ? INT64_MAX : ns > INT64_MAX - start ? INT64_MAX : start + ns;
  int got = 0, e = 0;
  do {
    pthread_mutex_lock(&w32_pl_mu);
    size_t n = p->n, k = 0;
    struct w32_pollfd *q = malloc((n + 1) * sizeof *q);
    w32_file **fs = malloc((n + 1) * sizeof *fs);
    if (!q || !fs) {
      pthread_mutex_unlock(&w32_pl_mu);
      free(q);
      free(fs);
      e = ENOMEM;
      break;
    }
    q[0].fd = p->wake[0];
    q[0].events = POLLIN;
    fs[0] = w32_get(p->wake[0]);
    for (size_t i = 0; i < n; i++) {
      int want = p->r[i].interest & 3 & ~p->r[i].off;
      /* an edge-triggered one hears once that the peer closed, whatever it has read by then (bit 16
         of off: it has heard) */
      if (!want && ((p->r[i].interest & 13) != 5 || (p->r[i].off & 16) || p->r[i].f->kind != K_SOCK)) continue;
      k++;
      q[k].fd = p->r[i].fd;
      q[k].events = (short)(((want & 1) ? POLLIN : 0) | ((want & 2) ? POLLOUT : 0));
      fs[k] = p->r[i].f;
      atomic_fetch_add(&fs[k]->refs, 1);
    }
    p->waiting++;
    pthread_mutex_unlock(&w32_pl_mu);
    int64_t left = ns < 0 ? -1 : end - w32_mono();
    int r = w32_poll_files(fs, q, (nfds_t)(k + 1), ns >= 0 && left < 0 ? 0 : left, 1);
    if (r < 0) e = errno;
    pthread_mutex_lock(&w32_pl_mu);
    p->waiting--;
    if (r > 0 && q[0].revents) {
      char sink[64];
      while (w32_read(p->wake[0], sink, sizeof sink) > 0) {}
    }
    /* begin after the last one reported, so that many busy ones cannot hide the others */
    size_t at = k ? p->next % k : 0;
    for (size_t j = 0; r > 0 && j < k && got < max; j++) {
      size_t x = (at + j) % k + 1;
      short re = q[x].revents;
      if (!re) continue;
      size_t i = 0;
      while (i < p->n && !(p->r[i].f == fs[x] && p->r[i].fd == q[x].fd)) i++;
      if (i == p->n) continue; /* removed meanwhile */
      w32_reg *g = &p->r[i];
      int want = g->interest & 3 & ~g->off, hup = 0;
      uint32_t fl = 0;
      if (re & POLLIN) fl |= 1;
      if (re & POLLOUT) fl |= 2;
      if (re & POLLERR) fl |= 4;
      if (re & POLLHUP) fl |= 8;
      if ((re & (POLLIN | POLLHUP)) && fs[x]->kind == K_SOCK && fs[x]->stype == SOCK_STREAM && !fs[x]->is_pipe && !fs[x]->listening) {
        char c;
        u_long av = 0;
        if (ioctlsocket(fs[x]->s, FIONREAD, &av) == 0 && av == 0 && recv(fs[x]->s, &c, 1, MSG_PEEK) == 0) fl |= 16 | (uint32_t)(g->interest & 1);
      }
      if ((re & POLLHUP) && fs[x]->kind == K_SOCK && fs[x]->stype == SOCK_STREAM && !fs[x]->is_pipe && !fs[x]->listening) {
        fl |= 16 | (uint32_t)(g->interest & 1);
        want |= g->interest & 1;
      }
      fl &= (uint32_t)(want | 4 | 8 | 16);
      if (!fl) continue;
      if (fl & (8 | 16)) hup = 16;
      if (g->interest & 8) g->off = 3;
      else if (g->interest & 4) g->off |= (int)((fl & 3) | ((fl & (4 | 8)) ? 3 : 0)) | hup;
      ev[got].token = g->token;
      ev[got].flags = fl;
      got++;
      p->next = x;
    }
    pthread_mutex_unlock(&w32_pl_mu);
    for (size_t i = 0; i <= k; i++) w32_unref(fs[i]);
    free(q);
    free(fs);
  } while (!got && !e && (ns < 0 || w32_mono() < end));
  w32_unref(pf);
  if (e) {
    errno = e;
    return -1;
  }
  return got;
}

// ---- signals
//
// Windows has none between processes, so the numbers of ABI.md "Signals" are kept here: Ctrl-C is
// INT, Ctrl-Break TERM, a closed console HUP, the end of a child CHLD. A program that watches or
// ignores a signal listens on a pipe named for its process id, where ec_kill of another Eider
// program (of the same user) leaves the number; a process that does not listen is ended.

#define SIGHUP 1
#define SIGQUIT 3
#define SIGKILL 9
#define SIGUSR1 10
#define SIGUSR2 12
#define SIGPIPE 13
#define SIGALRM 14
#define SIGCHLD 17
#define SIGCONT 18
#define SIGSTOP 19
#define SIGTSTP 20
#define SIGWINCH 28
#define W32_SIGS 32
#define W32_SIG_EXIT 0xE1DE0000u /* the exit code of a process a signal ended, plus its number */

static pthread_mutex_t w32_sig_mu = PTHREAD_MUTEX_INITIALIZER;
static int w32_sig_how[W32_SIGS]; /* 0 default, 1 ignore, 2 the signal pipe */
static int w32_sig_held[W32_SIGS], w32_sig_came[W32_SIGS];
static void (*w32_sig_put)(int); /* leaves the number in the signal pipe */

/* One signal to this process; 0 when nothing here takes it and its default is to end the process. */
static int w32_raise(int sig) {
  int put = 0, taken = 1;
  pthread_mutex_lock(&w32_sig_mu);
  if (w32_sig_held[sig]) w32_sig_came[sig] = 1;
  else if (w32_sig_how[sig] == 2) put = 1;
  else if (w32_sig_how[sig] == 0) taken = sig == SIGCHLD || sig == SIGCONT || sig == SIGWINCH;
  pthread_mutex_unlock(&w32_sig_mu);
  if (put) w32_sig_put(sig);
  return taken;
}
void ec_term_restore(void);
static _Noreturn void w32_die(int sig) {
  ec_term_restore();
  TerminateProcess(GetCurrentProcess(), W32_SIG_EXIT | (unsigned)sig);
  for (;;) Sleep(INFINITE);
}

static BOOL WINAPI w32_console(DWORD t) {
  int sig = t == CTRL_C_EVENT ? SIGINT : t == CTRL_BREAK_EVENT ? SIGTERM : SIGHUP;
  int how;
  pthread_mutex_lock(&w32_sig_mu);
  how = w32_sig_how[sig] || w32_sig_held[sig];
  pthread_mutex_unlock(&w32_sig_mu);
  if (!how) {
    ec_term_restore();
    return FALSE; /* the default handler ends the process */
  }
  w32_raise(sig);
  if (sig == SIGHUP) Sleep(INFINITE); /* the system ends us when this returns, or some seconds from now */
  return TRUE;
}

static void w32_sig_name(wchar_t *b, size_t n, DWORD pid) { swprintf(b, n, L"\\\\.\\pipe\\eider-signal-%lu", pid); }

static DWORD WINAPI w32_sig_server(void *p) {
  HANDLE h = p;
  for (;;) {
    if (ConnectNamedPipe(h, NULL) || GetLastError() == ERROR_PIPE_CONNECTED) {
      unsigned char s = 0;
      DWORD n = 0;
      if (ReadFile(h, &s, 1, &n, NULL) && n == 1 && s > 0 && s < W32_SIGS) {
        int ok = w32_raise(s);
        WriteFile(h, "k", 1, &n, NULL);
        FlushFileBuffers(h);
        if (!ok) w32_die(s);
      }
      DisconnectNamedPipe(h);
    } else {
      Sleep(10);
    }
  }
  return 0;
}

static pthread_once_t w32_sig_once = PTHREAD_ONCE_INIT;
static void w32_sig_start(void) {
  SetConsoleCtrlHandler(NULL, FALSE); /* a process group's leader starts with Ctrl-C ignored */
  SetConsoleCtrlHandler(w32_console, TRUE);
  wchar_t name[64];
  w32_sig_name(name, 64, GetCurrentProcessId());
  SECURITY_ATTRIBUTES sa = {sizeof sa, w32_private_sd(0), FALSE};
  HANDLE h = CreateNamedPipeW(name, PIPE_ACCESS_DUPLEX | FILE_FLAG_FIRST_PIPE_INSTANCE, PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 64, 64, 0,
                              sa.lpSecurityDescriptor ? &sa : NULL);
  if (sa.lpSecurityDescriptor) LocalFree(sa.lpSecurityDescriptor);
  if (h == INVALID_HANDLE_VALUE) return;
  HANDLE t = CreateThread(NULL, 65536, w32_sig_server, h, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
  if (t) CloseHandle(t);
}

static int w32_signal(int sig, int how) {
  if (sig <= 0 || sig >= W32_SIGS || sig == SIGKILL || sig == SIGSTOP) {
    errno = EINVAL;
    return -1;
  }
  pthread_mutex_lock(&w32_sig_mu);
  w32_sig_how[sig] = how;
  pthread_mutex_unlock(&w32_sig_mu);
  if (how) pthread_once(&w32_sig_once, w32_sig_start);
  return 0;
}

static void w32_sigmask(int sig, int block) {
  int came = 0;
  if (sig == SIGKILL || sig == SIGSTOP) return;
  pthread_mutex_lock(&w32_sig_mu);
  w32_sig_held[sig] = block;
  if (!block) {
    came = w32_sig_came[sig];
    w32_sig_came[sig] = 0;
  }
  pthread_mutex_unlock(&w32_sig_mu);
  if (block) pthread_once(&w32_sig_once, w32_sig_start);
  if (came && !w32_raise(sig)) w32_die(sig);
}

// ---- child processes

typedef struct w32_child {
  struct w32_child *next;
  DWORD pid;
  int pgid;
  HANDLE h, job, wait; /* job: the process group, for a child that leads one */
  int done, status, msys;
  w32_pty *pty; /* its terminal, if we made it */
} w32_child;
static pthread_mutex_t w32_ch_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t w32_ch_cv = PTHREAD_COND_INITIALIZER;
static w32_child *w32_children;

/* The groups whose leader was waited for: as with a group elsewhere, what the leader left running is still reached by its number.
   One is dropped once nothing is left in it. (w32_ch_mu) */
typedef struct w32_group {
  struct w32_group *next;
  DWORD pid;
  HANDLE job;
} w32_group;
static w32_group *w32_groups;
static int w32_job_empty(HANDLE job) {
  JOBOBJECT_BASIC_ACCOUNTING_INFORMATION a;
  return QueryInformationJobObject(job, JobObjectBasicAccountingInformation, &a, sizeof a, NULL) && a.ActiveProcesses == 0;
}
/* Drops the empty groups, and the one numbered pid: the system has given that number to another process. */
static void w32_groups_drop(DWORD pid) {
  for (w32_group **q = &w32_groups; *q;) {
    w32_group *g = *q;
    if (g->pid != pid && !w32_job_empty(g->job)) {
      q = &g->next;
      continue;
    }
    *q = g->next;
    CloseHandle(g->job);
    free(g);
  }
}
/* Keeps the job of a leader that was waited for. */
static void w32_group_keep(DWORD pid, HANDLE job) {
  w32_groups_drop(pid);
  w32_group *g = w32_job_empty(job) ? NULL : malloc(sizeof *g);
  if (!g) {
    CloseHandle(job);
    return;
  }
  g->pid = pid;
  g->job = job;
  g->next = w32_groups;
  w32_groups = g;
}

/* A process's exit code as waitpid's status. */
static int w32_status(DWORD c) {
  if ((c & 0xffffff00u) == W32_SIG_EXIT && (c & 0xff) != 0 && (c & 0xff) < W32_SIGS) return (int)(c & 0xff);
  switch (c) {
  case 0xC000013Au: return SIGINT;     /* ended by Ctrl-C */
  case 0xC0000005u: case 0xC00000FDu: return SIGSEGV;
  case 0xC000001Du: return SIGILL;
  case 0xC0000094u: case 0xC0000095u: return SIGFPE;
  case 0xC0000409u: return 6;          /* abort, a failed check of the C runtime */
  }
  int x = (int)(c & 0xff);
  if (x == 0 && c != 0) x = 255; /* never a success that was none */
  return x << 8;
}

static void CALLBACK w32_child_end(void *p, BOOLEAN timeout) {
  (void)timeout;
  w32_child *c = p;
  DWORD code = 0;
  GetExitCodeProcess(c->h, &code);
  if (c->pty) w32_pty_leave(c->pty);
  c->pty = NULL;
  pthread_mutex_lock(&w32_ch_mu);
  /* an MSYS2 or Cygwin program that a signal ended leaves its number in the second byte */
  if (c->msys && code >= 0x100 && code < (W32_SIGS << 8) && (code & 0xff) == 0) c->status = (int)(code >> 8);
  else c->status = w32_status(code);
  c->done = 1;
  pthread_cond_broadcast(&w32_ch_cv);
  pthread_mutex_unlock(&w32_ch_mu);
  w32_raise(SIGCHLD);
}

/* waitpid(2) over the children the core started. */
static int64_t w32_waitpid(int64_t pid, int *st, int opt) {
  pthread_mutex_lock(&w32_ch_mu);
  for (;;) {
    int any = 0;
    for (w32_child **q = &w32_children; *q; q = &(*q)->next) {
      w32_child *c = *q;
      if (!(pid == -1 || (pid > 0 ? c->pid == (DWORD)pid : pid == 0 ? c->pgid == 0 : c->pgid == (int)-pid))) continue;
      any = 1;
      if (!c->done) continue;
      *q = c->next;
      if (c->job) w32_group_keep(c->pid, c->job);
      pthread_mutex_unlock(&w32_ch_mu);
      UnregisterWaitEx(c->wait, INVALID_HANDLE_VALUE);
      CloseHandle(c->h);
      int64_t r = (int64_t)c->pid;
      *st = c->status;
      free(c);
      return r;
    }
    if (!any || (opt & WNOHANG)) {
      pthread_mutex_unlock(&w32_ch_mu);
      if (any) return 0;
      errno = ECHILD;
      return -1;
    }
    pthread_cond_wait(&w32_ch_cv, &w32_ch_mu);
  }
}

static int w32_kill_one(DWORD pid, int sig) {
  if (pid == GetCurrentProcessId()) {
    if (sig && !w32_raise(sig)) {
      fflush(stdout);
      w32_die(sig);
    }
    return 0;
  }
  HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE | (sig ? PROCESS_TERMINATE : 0), FALSE, pid);
  if (!h) {
    if (GetLastError() == ERROR_INVALID_PARAMETER) errno = ESRCH;
    else errno = EPERM;
    return -1;
  }
  int r = 0;
  if (WaitForSingleObject(h, 0) == WAIT_OBJECT_0) { /* it has ended: a child nobody has waited for still counts */
    int ours = 0;
    pthread_mutex_lock(&w32_ch_mu);
    for (w32_child *c = w32_children; c; c = c->next) ours |= c->pid == pid;
    pthread_mutex_unlock(&w32_ch_mu);
    if (!ours) {
      errno = ESRCH;
      r = -1;
    }
  } else if (sig) {
    wchar_t name[64];
    unsigned char s = (unsigned char)sig, k;
    DWORD n;
    w32_sig_name(name, 64, pid);
    if (sig == SIGKILL || !CallNamedPipeW(name, &s, 1, &k, 1, &n, 1000)) {
      if (sig == SIGSTOP || sig == SIGTSTP) {
        errno = ENOSYS;
        r = -1;
      } else if (sig != SIGCHLD && sig != SIGCONT && sig != SIGWINCH && !TerminateProcess(h, W32_SIG_EXIT | (unsigned)sig) && WaitForSingleObject(h, 0) != WAIT_OBJECT_0) {
        r = w32_err();
      }
    }
  }
  CloseHandle(h);
  return r;
}

/* kill(2); -pid is the group (a job) of a child that was started as its leader. */
static int w32_kill(int64_t pid, int sig) {
  if (pid > 0) return w32_kill_one((DWORD)pid, sig);
  if (pid == 0 || pid == -1) {
    errno = EPERM;
    return -1;
  }
  HANDLE job = NULL, found = NULL;
  pthread_mutex_lock(&w32_ch_mu);
  w32_groups_drop(0);
  for (w32_group *g = w32_groups; g; g = g->next)
    if (g->pid == (DWORD)-pid) found = g->job;
  for (w32_child *c = w32_children; c; c = c->next)
    if (c->pid == (DWORD)-pid && c->job) found = c->job;
  if (found) DuplicateHandle(GetCurrentProcess(), found, GetCurrentProcess(), &job, 0, FALSE, DUPLICATE_SAME_ACCESS);
  pthread_mutex_unlock(&w32_ch_mu);
  if (!job) {
    errno = ESRCH;
    return -1;
  }
  int r = 0, some = 0;
  union { JOBOBJECT_BASIC_PROCESS_ID_LIST l; unsigned char b[sizeof(JOBOBJECT_BASIC_PROCESS_ID_LIST) + 1024 * sizeof(ULONG_PTR)]; } u;
  memset(&u, 0, sizeof u.l);
  if (sig == SIGKILL) {
    if (!TerminateJobObject(job, W32_SIG_EXIT | SIGKILL)) r = w32_err();
  } else if (QueryInformationJobObject(job, JobObjectBasicProcessIdList, &u, sizeof u, NULL) || GetLastError() == ERROR_MORE_DATA) {
    for (DWORD i = 0; i < u.l.NumberOfProcessIdsInList; i++)
      if (w32_kill_one((DWORD)u.l.ProcessIdList[i], sig) == 0) some = 1;
    if (!some) {
      errno = ESRCH;
      r = -1;
    }
  } else {
    r = w32_err();
  }
  int e = errno;
  CloseHandle(job);
  errno = e;
  return r;
}

/* A growing wide string. */
typedef struct {
  wchar_t *p;
  size_t n, cap;
  int bad;
} w32_ws;
static void w32_ws_c(w32_ws *s, wchar_t c) {
  if (s->n + 1 >= s->cap) {
    size_t cap = s->cap ? s->cap * 2 : 256;
    wchar_t *q = realloc(s->p, cap * sizeof *q);
    if (!q) {
      s->bad = 1;
      return;
    }
    s->p = q;
    s->cap = cap;
  }
  s->p[s->n++] = c;
  s->p[s->n] = 0;
}
static void w32_ws_s(w32_ws *s, const wchar_t *t) {
  for (; *t; t++) w32_ws_c(s, *t);
}

/* One argument as CommandLineToArgvW and the C runtimes read it back. */
static void w32_quote(w32_ws *s, const wchar_t *a) {
  if (s->n) w32_ws_c(s, L' ');
  if (*a && !wcspbrk(a, L" \t\n\v\"")) {
    w32_ws_s(s, a);
    return;
  }
  w32_ws_c(s, L'"');
  for (;; a++) {
    size_t bs = 0;
    while (*a == L'\\') a++, bs++;
    if (!*a) bs *= 2;
    else if (*a == L'"') bs = bs * 2 + 1;
    while (bs--) w32_ws_c(s, L'\\');
    if (!*a) break;
    w32_ws_c(s, *a);
  }
  w32_ws_c(s, L'"');
}

static int w32_is_file(const wchar_t *p) {
  DWORD a = GetFileAttributesW(p);
  return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

/* `base` as it is when it can be started, else with each extension of a program. malloc'd, or NULL. */
static wchar_t *w32_with_ext(const wchar_t *base) {
  static const wchar_t *const ext[] = {L".exe", L".com", L".bat", L".cmd"};
  size_t n = wcslen(base);
  wchar_t *p = malloc((n + 5) * sizeof *p);
  if (!p) return NULL;
  for (size_t i = 0; i < 4; i++) {
    wcscpy(p, base);
    wcscat(p, ext[i]);
    if (w32_is_file(p)) return p;
  }
  wcscpy(p, base);
  if (w32_is_file(p)) return p;
  free(p);
  return NULL;
}

/* The program `name` means: a path when it has a separator (from `cwd`), else the first on `path`
   (`;` between directories). */
static wchar_t *w32_find(const wchar_t *name, const wchar_t *cwd, const wchar_t *path) {
  w32_ws b = {0};
  wchar_t *r = NULL;
  if (wcspbrk(name, L"/\\:")) {
    if (cwd && name[0] != L'/' && name[0] != L'\\' && !(name[0] && name[1] == L':')) {
      w32_ws_s(&b, cwd);
      w32_ws_c(&b, L'\\');
    }
    w32_ws_s(&b, name);
    for (size_t i = 0; i < b.n; i++)
      if (b.p[i] == L'/') b.p[i] = L'\\';
    r = b.p ? w32_with_ext(b.p) : NULL;
    if (!r && b.p && GetFileAttributesW(b.p) != INVALID_FILE_ATTRIBUTES) errno = EACCES; /* a directory */
    else if (!r) errno = ENOENT;
    free(b.p);
    return r;
  }
  for (const wchar_t *p = path ? path : L""; *p && !r;) {
    size_t n = wcscspn(p, L";");
    const wchar_t *d = p;
    size_t dn = n;
    if (dn >= 2 && d[0] == L'"' && d[dn - 1] == L'"') d++, dn -= 2;
    if (dn) {
      b.n = 0;
      for (size_t i = 0; i < dn; i++) w32_ws_c(&b, d[i] == L'/' ? L'\\' : d[i]);
      w32_ws_c(&b, L'\\');
      w32_ws_s(&b, name);
      if (!b.bad) r = w32_with_ext(b.p);
    }
    p += n;
    if (*p) p++;
  }
  free(b.p);
  if (!r) errno = ENOENT;
  return r;
}

/* The interpreter of a script (`#!/bin/sh -e`): its name without the directories, which are another
   system's, and its argument. 0 for a file that is no script. */
static int w32_shebang(const wchar_t *file, wchar_t interp[128], wchar_t arg[128]) {
  HANDLE h = CreateFileW(file, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
  if (h == INVALID_HANDLE_VALUE) return 0;
  char b[256];
  DWORD n = 0;
  BOOL ok = ReadFile(h, b, sizeof b - 1, &n, NULL);
  CloseHandle(h);
  interp[0] = arg[0] = 0;
  if (!ok || n < 3 || b[0] != '#' || b[1] != '!') return 0;
  b[n] = 0;
  b[strcspn(b, "\r\n")] = 0;
  char *p = b + 2, *a;
  for (int k = 0; k < 2; k++) {
    p += strspn(p, " \t");
    a = p + strcspn(p, " \t");
    if (*a) *a++ = 0;
    char *s = strrchr(p, '/');
    if (s) p = s + 1;
    if (strcmp(p, "env") != 0) break;
    p = a; /* `/usr/bin/env name`: the next word */
  }
  a += strspn(a, " \t");
  if (!*p || !MultiByteToWideChar(CP_UTF8, 0, p, -1, interp, 128) || !MultiByteToWideChar(CP_UTF8, 0, a, -1, arg, 128)) return 0;
  return 1;
}

/* The environment block of a child: ours (unless `clear`) with the entries of `ent` added or
   replacing the same name (names have no case here), sorted as the system wants it. */
static int w32_env_cmp(const void *a, const void *b) {
  const wchar_t *x = *(wchar_t *const *)a, *y = *(wchar_t *const *)b;
  size_t nx = wcscspn(x + 1, L"=") + 1, ny = wcscspn(y + 1, L"=") + 1;
  int c = CompareStringOrdinal(x, (int)nx, y, (int)ny, TRUE);
  return c - CSTR_EQUAL;
}
static wchar_t *w32_env_block(int clear, int n, const char **ent) {
  wchar_t *own = GetEnvironmentStringsW();
  size_t cnt = 0, cap = (size_t)n + 8;
  for (wchar_t *p = own; p && *p; p += wcslen(p) + 1) cap++;
  wchar_t **v = calloc(cap, sizeof *v);
  w32_ws out = {0};
  if (!v) {
    if (own) FreeEnvironmentStringsW(own);
    return NULL;
  }
  for (int i = 0; i < n; i++) {
    wchar_t *w = w32_wide(ent[i]);
    if (!w) continue;
    size_t at = cnt;
    for (size_t j = 0; j < cnt; j++)
      if (w32_env_cmp(&v[j], &w) == 0) at = j;
    if (at < cnt) free(v[at]);
    else cnt++;
    v[at] = w;
  }
  size_t given = cnt;
  for (wchar_t *p = own; p && *p; p += wcslen(p) + 1) {
    /* a cleared environment still needs these: no program finds its libraries without them */
    if (clear && _wcsnicmp(p, L"SystemRoot=", 11) != 0 && _wcsnicmp(p, L"SystemDrive=", 12) != 0) continue;
    int hidden = 0;
    for (size_t j = 0; j < given && !hidden; j++) hidden = w32_env_cmp(&v[j], &p) == 0;
    if (!hidden && (v[cnt] = _wcsdup(p))) cnt++;
  }
  if (own) FreeEnvironmentStringsW(own);
  qsort(v, cnt, sizeof *v, w32_env_cmp);
  for (size_t j = 0; j < cnt; j++) {
    w32_ws_s(&out, v[j]);
    w32_ws_c(&out, 0);
    free(v[j]);
  }
  free(v);
  if (!cnt) w32_ws_c(&out, 0);
  w32_ws_c(&out, 0);
  if (out.bad) {
    free(out.p);
    out.p = NULL;
  }
  return out.p;
}

/* Whether `file` is a program of MSYS2 or Cygwin (Git for Windows' sh and its tools). */
static int w32_is_msys(const wchar_t *file) {
  static const wchar_t *const dll[] = {L"msys-2.0.dll", L"cygwin1.dll"};
  const wchar_t *s = wcsrchr(file, L'\\');
  size_t n = s ? (size_t)(s - file) + 1 : 0;
  wchar_t *p = malloc((n + 16) * sizeof *p);
  int r = 0;
  for (int i = 0; p && i < 2 && !r; i++) {
    wmemcpy(p, file, n);
    wcscpy(p + n, dll[i]);
    r = w32_is_file(p);
  }
  free(p);
  return r;
}

/* An inheritable duplicate of what descriptor fd is, or NULL. `msys`: for a program that takes a
   handle which may only append for one it cannot write to; it gets the file's end as `>>` of
   cmd.exe gives it (two such writers can overwrite each other). */
static HANDLE w32_child_handle(int fd, int msys) {
  w32_file *f = w32_get(fd);
  if (!f) return NULL;
  HANDLE h = f->kind == K_SOCK ? (HANDLE)f->s : f->h, d = NULL;
  if (msys && f->kind == K_FILE && (f->fl & O_APPEND)) {
    LARGE_INTEGER z;
    z.QuadPart = 0;
    d = ReOpenFile(h, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, 0);
    if (d != INVALID_HANDLE_VALUE) {
      SetFilePointerEx(d, z, NULL, FILE_END);
      SetHandleInformation(d, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
      w32_unref(f);
      return d;
    }
    d = NULL;
  }
  if (f->kind == K_POLL || !DuplicateHandle(GetCurrentProcess(), h, GetCurrentProcess(), &d, 0, TRUE, DUPLICATE_SAME_ACCESS)) {
    w32_err();
    d = NULL;
  }
  int e = errno;
  w32_unref(f);
  errno = e;
  return d;
}

/* Our descriptors as further ones of a child: `fds` has the child's number and ours, by turns. hs (room for 3 * n / 2) gets the handles to
   inherit, *count how many. The result is the list for STARTUPINFO.lpReserved2 and its *size, or NULL. Microsoft's C library reads it, so that
   a program in C has the files too; what only we know follows after its end. */
static unsigned char *w32_give(const uint32_t *fds, int n, HANDLE *hs, int *count, size_t *size) {
  int32_t top = 0;
  for (int k = 0; k < n; k += 2)
    if ((int32_t)fds[k] >= top) top = (int32_t)fds[k] + 1;
  size_t used = sizeof top + (size_t)top * (1 + sizeof(HANDLE));
  *size = used + sizeof w32_given_mark + (size_t)(n / 2) * sizeof(w32_given);
  unsigned char *b = *size <= 65535 ? calloc(1, *size) : NULL;
  if (!b) {
    errno = ENOMEM;
    return NULL;
  }
  memcpy(b, &top, sizeof top);
  memset(b + sizeof top + top, 0xff, (size_t)top * sizeof(HANDLE)); /* INVALID_HANDLE_VALUE */
  unsigned char *more = b + used;
  memcpy(more, w32_given_mark, sizeof w32_given_mark);
  more += sizeof w32_given_mark;
  for (int k = 0; k < n; k += 2) {
    size_t to = fds[k]; /* (each number once: ec_spawn_ex looked) */
    w32_given g;
    if (w32_pack((int)fds[k + 1], GetCurrentProcess(), TRUE, &g) != 0) {
      int e = errno;
      free(b);
      errno = e;
      return NULL;
    }
    g.fd = (int32_t)to;
    HANDLE h[3] = {(HANDLE)(uintptr_t)g.h, (HANDLE)(uintptr_t)g.map, (HANDLE)(uintptr_t)g.smu};
    for (int i = 0; i < 3; i++)
      if (h[i]) hs[(*count)++] = h[i];
    DWORD type = GetFileType(h[0]);
    b[sizeof top + to] = (unsigned char)(W32_CRT_OPEN | (type == FILE_TYPE_PIPE ? W32_CRT_PIPE : type == FILE_TYPE_CHAR ? W32_CRT_DEV : 0) | (g.fl & O_APPEND ? W32_CRT_APPEND : 0));
    memcpy(b + sizeof top + (size_t)top + to * sizeof h[0], &h[0], sizeof h[0]);
    memcpy(more, &g, sizeof g);
    more += sizeof g;
  }
  return b;
}

/* A pipe for a child's stream: a real one, which every program can use. fds[0] reads, fds[1] writes. */
static int w32_real_pipe(int fds[2]) {
  HANDLE r, w;
  if (!CreatePipe(&r, &w, NULL, 65536)) return w32_err();
  w32_file *a = w32_new(K_PIPE, r, INVALID_SOCKET, O_RDONLY), *b = w32_new(K_PIPE, w, INVALID_SOCKET, O_WRONLY);
  if (!a) CloseHandle(r);
  if (!b) CloseHandle(w);
  fds[0] = a ? w32_put(a, 0) : -1;
  fds[1] = b ? w32_put(b, 0) : -1;
  if (fds[0] >= 0 && fds[1] >= 0) return 0;
  int e = errno;
  if (fds[0] >= 0) w32_close(fds[0]);
  if (fds[1] >= 0) w32_close(fds[1]);
  errno = e ? e : EMFILE;
  return -1;
}

/* A pseudo-console of that size: fds[0] is our end, which reads its screen and types, fds[1] the programs'. */
static int w32_pty_open(int rows, int cols, int fds[2]) {
  HANDLE ir, iw, sr, sw;
  w32_pty *p = calloc(1, sizeof *p);
  if (!p) { errno = ENOMEM; return -1; }
  if (!CreatePipe(&ir, &iw, NULL, 65536)) { free(p); return w32_err(); }
  if (!CreatePipe(&sr, &sw, NULL, 65536)) {
    w32_err();
    CloseHandle(ir);
    CloseHandle(iw);
    free(p);
    return -1;
  }
  InitializeSRWLock(&p->mu);
  p->size.X = (SHORT)cols;
  p->size.Y = (SHORT)rows;
  HRESULT hr = CreatePseudoConsole(p->size, ir, sw, 0, &p->pc);
  CloseHandle(ir);
  CloseHandle(sw);
  if (FAILED(hr)) {
    CloseHandle(iw);
    CloseHandle(sr);
    free(p);
    errno = EIO;
    return -1;
  }
  atomic_init(&p->refs, 1);
  w32_pty_use(p);
  w32_file *a = w32_new(K_PIPE, sr, INVALID_SOCKET, O_RDWR), *b = w32_new(K_PTY, NULL, INVALID_SOCKET, O_RDWR);
  if (a) {
    a->h2 = iw;
    a->pty = p;
  } else {
    CloseHandle(iw);
    CloseHandle(sr);
    w32_pty_unref(p);
  }
  if (b) b->pty = p;
  else w32_pty_leave(p);
  fds[0] = a ? w32_put(a, 0) : -1;
  fds[1] = b ? w32_put(b, 0) : -1;
  if (fds[0] >= 0 && fds[1] >= 0) return 0;
  int e = errno;
  if (fds[0] >= 0) w32_close(fds[0]);
  if (fds[1] >= 0) w32_close(fds[1]);
  errno = e ? e : EMFILE;
  return -1;
}

/* Starts argv with `fd` as its three streams (-1: none), or on the terminal fd[0]. group: it leads a process group (a job),
   detached: also without our console (a new session). The pid, or -1 with errno; *step is 20 when the
   directory was the trouble, else 23 (ABI.md ec_spawn_ex). */
static int64_t w32_spawn(const char *prog, int argc, char **argv, const char *cwd, wchar_t *env, const int fd[3], const uint32_t *fds, int nfds, int group, int detached, int terminal, int unquoted, int *step) {
  static SRWLOCK one = SRWLOCK_INIT;
  int64_t pid = -1;
  wchar_t *wcwd = NULL, *file = NULL, *path = NULL;
  wchar_t interp[128], iarg[128];
  w32_ws cl = {0};
  HANDLE hs[3] = {NULL, NULL, NULL}, *uniq = calloc((size_t)(3 + nfds / 2 * 3), sizeof *uniq);
  unsigned char *given = NULL;
  int nu = 0, ngiven = 0;
  LPPROC_THREAD_ATTRIBUTE_LIST al = NULL;
  int script = 0, e = 0;
  w32_pty *pty = NULL;
  *step = 23;
  if (!uniq) {
    errno = ENOMEM;
    return -1;
  }
  if (terminal) {
    w32_file *f = w32_get(fd[0]);
    if (f && f->kind == K_PTY) w32_pty_use(pty = f->pty);
    else if (f) errno = ENOTTY;
    e = errno;
    w32_unref(f);
    errno = e;
    if (!pty) {
      *step = 28;
      goto out;
    }
  }
  if (cwd) {
    wcwd = w32_path(cwd);
    DWORD a = wcwd ? GetFileAttributesW(wcwd) : INVALID_FILE_ATTRIBUTES;
    if (a == INVALID_FILE_ATTRIBUTES || !(a & FILE_ATTRIBUTE_DIRECTORY)) {
      if (wcwd && a == INVALID_FILE_ATTRIBUTES) w32_err();
      else if (wcwd) errno = ENOTDIR;
      *step = 20;
      goto out;
    }
  }
  /* PATH of the child's environment */
  if (env) {
    for (wchar_t *p = env; *p; p += wcslen(p) + 1)
      if (_wcsnicmp(p, L"PATH=", 5) == 0) path = _wcsdup(p + 5);
  }
  if (!path) { /* ours, also when the child has none: there is no directory every system has programs in */
    DWORD n = GetEnvironmentVariableW(L"PATH", NULL, 0);
    path = n ? malloc((size_t)n * sizeof *path) : NULL;
    if (path) GetEnvironmentVariableW(L"PATH", path, n);
  }
  wchar_t *name = w32_wide(prog);
  if (!name) goto out;
  if (!*name) errno = ENOENT;
  else file = w32_find(name, wcwd, path);
  if (!file && *name && errno == ENOENT && env) {
    /* the child's PATH may be in the form of a Unix system ("/usr/bin:/bin"): then ours, as
       CreateProcess itself does */
    DWORD n = GetEnvironmentVariableW(L"PATH", NULL, 0);
    wchar_t *own = n ? malloc((size_t)n * sizeof *own) : NULL;
    if (own) {
      GetEnvironmentVariableW(L"PATH", own, n);
      file = w32_find(name, wcwd, own);
      free(own);
    } else errno = ENOENT;
  }
  free(name);
  if (!file) goto out;
  if (!w32_runnable(file)) {
    script = w32_shebang(file, interp, iarg);
    if (script) {
      wchar_t *in = w32_find(interp, NULL, path);
      if (!in) goto out;
      w32_quote(&cl, in);
      if (iarg[0]) w32_quote(&cl, iarg);
      w32_quote(&cl, file);
      free(file);
      file = in;
    }
  }
  for (int i = script ? 1 : 0; i < argc; i++) {
    wchar_t *a = w32_wide(argv[i]);
    if (!a) goto out;
    size_t fl = wcslen(file);
    if (unquoted && i > 0) { /* the caller wrote it for this program */
      w32_ws_c(&cl, L' ');
      w32_ws_s(&cl, a);
      free(a);
      continue;
    }
    if (i > 0 && fl > 4 && (!_wcsicmp(file + fl - 4, L".bat") || !_wcsicmp(file + fl - 4, L".cmd")) && wcspbrk(a, L"\"%!^&|<>()\r\n")) {
      /* cmd.exe would read these as its own syntax, and no quoting is safe */
      free(a);
      errno = EINVAL;
      goto out;
    }
    w32_quote(&cl, a);
    free(a);
  }
  if (cl.bad || !cl.p) {
    errno = ENOMEM;
    goto out;
  }
  STARTUPINFOEXW si;
  memset(&si, 0, sizeof si);
  si.StartupInfo.cb = sizeof si;
  si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
  int msys = w32_is_msys(file);
  for (int k = 0; k < 3; k++) {
    if (fd[k] < 0 || pty) continue; /* (with a terminal: no handles, so that ours are not taken) */
    hs[k] = w32_child_handle(fd[k], msys);
    if (hs[k]) uniq[nu++] = hs[k];
    else if (errno != EBADF) {
      *step = 22;
      goto out;
    }
  }
  if (nfds) { /* after the streams in `uniq` */
    size_t size = 0;
    if (msys) errno = ENOSYS; /* these programs have a table of their own, and would not see them */
    else given = w32_give(fds, nfds, uniq + nu, &ngiven, &size);
    if (!given) {
      *step = 27;
      goto out;
    }
    si.StartupInfo.lpReserved2 = given;
    si.StartupInfo.cbReserved2 = (WORD)size;
  }
  si.StartupInfo.hStdInput = hs[0];
  si.StartupInfo.hStdOutput = hs[1];
  si.StartupInfo.hStdError = hs[2];
  DWORD fl = CREATE_UNICODE_ENVIRONMENT | EXTENDED_STARTUPINFO_PRESENT;
  if (pty) fl |= CREATE_SUSPENDED; /* (the leader of a new group would not get Ctrl-C) */
  else if (group || detached) fl |= CREATE_NEW_PROCESS_GROUP | CREATE_SUSPENDED;
  if (detached && !pty) fl |= CREATE_NO_WINDOW;
  SIZE_T sz = 0;
  InitializeProcThreadAttributeList(NULL, 1, 0, &sz);
  al = malloc(sz);
  if (!al || !InitializeProcThreadAttributeList(al, 1, 0, &sz)) {
    free(al);
    al = NULL;
    errno = ENOMEM;
    goto out;
  }
  /* only these handles, whatever else is inheritable in this process */
  if (nu + ngiven && !UpdateProcThreadAttribute(al, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, uniq, (SIZE_T)(nu + ngiven) * sizeof *uniq, NULL, NULL)) {
    w32_err();
    goto out;
  }
  if (pty && !UpdateProcThreadAttribute(al, 0, PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE, pty->pc, sizeof pty->pc, NULL, NULL)) {
    w32_err();
    goto out;
  }
  si.lpAttributeList = al;
  PROCESS_INFORMATION pi;
  w32_child *c = calloc(1, sizeof *c);
  if (!c) {
    errno = ENOMEM;
    goto out;
  }
  fflush(stdout);
  BOOL ok;
  DWORD ce;
  /* a program that another process replaces or a scanner reads at this moment can't be opened for an instant (as in w32_rename) */
  for (int i = 0;; i++) {
    AcquireSRWLockExclusive(&one);
    ok = CreateProcessW(file, cl.p, NULL, NULL, nu + ngiven > 0, fl, env, wcwd, &si.StartupInfo, &pi);
    ce = GetLastError();
    ReleaseSRWLockExclusive(&one);
    if (ok || i == 7 || (ce != ERROR_SHARING_VIOLATION && ce != ERROR_ACCESS_DENIED && ce != ERROR_USER_MAPPED_FILE)) break;
    Sleep(1u << i);
  }
  if (!ok) {
    free(c);
    SetLastError(ce);
    w32_err();
    if (cl.n > 32000 && errno != ENOENT) errno = E2BIG;
    goto out;
  }
  c->pid = pi.dwProcessId;
  c->msys = msys;
  c->h = pi.hProcess;
  for (int k = 1; k < nfds; k += 2) { /* files for that end of a pair go to the child from now on */
    w32_file *f = w32_get((int)fds[k]);
    if (f && f->sh) {
      w32_lock_shared(f);
      f->sh->holder[f->end] = w32_who_is(pi.hProcess);
      w32_unlock_shared(f);
    }
    w32_unref(f);
  }
  c->pty = pty;
  pty = NULL;
  if (fl & CREATE_SUSPENDED) {
    c->pgid = (int)c->pid;
    c->job = CreateJobObjectW(NULL, NULL);
    if (c->job && !AssignProcessToJobObject(c->job, c->h)) {
      CloseHandle(c->job);
      c->job = NULL;
    }
    ResumeThread(pi.hThread);
  }
  CloseHandle(pi.hThread);
  pid = (int64_t)c->pid;
  pthread_mutex_lock(&w32_ch_mu);
  w32_groups_drop(c->pid);
  c->next = w32_children;
  w32_children = c;
  if (!RegisterWaitForSingleObject(&c->wait, c->h, w32_child_end, c, INFINITE, WT_EXECUTEONLYONCE | WT_EXECUTELONGFUNCTION)) {
    /* no thread to watch it: it is waited for here (never seen; the pool makes its threads early) */
    c->wait = NULL;
    pthread_mutex_unlock(&w32_ch_mu);
    WaitForSingleObject(c->h, INFINITE);
    w32_child_end(c, FALSE);
  } else {
    pthread_mutex_unlock(&w32_ch_mu);
  }
out:
  e = errno;
  if (pty) w32_pty_leave(pty);
  for (int k = 0; k < 3; k++)
    if (hs[k]) CloseHandle(hs[k]);
  for (int k = 0; k < ngiven; k++) CloseHandle(uniq[nu + k]);
  free(uniq);
  free(given);
  if (al) {
    DeleteProcThreadAttributeList(al);
    free(al);
  }
  free(cl.p);
  free(path);
  free(file);
  free(wcwd);
  errno = e;
  return pid;
}

static int64_t w32_getpgid(int64_t pid) {
  if (pid == 0 || pid == (int64_t)GetCurrentProcessId()) return (int64_t)GetCurrentProcessId();
  int64_t r = -1;
  pthread_mutex_lock(&w32_ch_mu);
  for (w32_child *c = w32_children; c; c = c->next)
    if (c->pid == (DWORD)pid) r = c->pgid ? c->pgid : (int64_t)GetCurrentProcessId();
  pthread_mutex_unlock(&w32_ch_mu);
  if (r < 0) errno = ESRCH;
  return r;
}

// ---- the end: Windows resets a connection whose socket the process has not closed, and the peer loses what it did not read yet

/* The last of the `atexit` functions: closes the sockets, as the end of a process does elsewhere. The table stays locked, so that no thread
   that still runs finds a descriptor missing. One in use by such a thread is closed when that is done with it, or by the system. */
static void w32_end(void) {
  fflush(stdout); /* what was printed comes before the end of a connection, as elsewhere */
  AcquireSRWLockExclusive(&w32_tab_mu);
  for (int i = 0; w32_tab && i < W32_FDS; i++) {
    w32_file *f = w32_tab[i];
    if (f && f->kind == K_SOCK && atomic_fetch_sub(&f->refs, 1) == 1) closesocket(f->s);
  }
}

// ---- start: bytes stay bytes, and a console shows UTF-8

static UINT w32_cp;
static void w32_cp_back(void) { SetConsoleOutputCP(w32_cp); }
__attribute__((constructor)) static void w32_start(void) {
  atexit(w32_end); /* (the first one registered runs last) */
  _setmode(0, _O_BINARY);
  _setmode(1, _O_BINARY);
  _setmode(2, _O_BINARY);
  setvbuf(stderr, NULL, _IONBF, 0);
  DWORD m;
  if (GetConsoleMode(GetStdHandle(STD_OUTPUT_HANDLE), &m) || GetConsoleMode(GetStdHandle(STD_ERROR_HANDLE), &m)) {
    w32_cp = GetConsoleOutputCP();
    if (w32_cp && w32_cp != CP_UTF8 && SetConsoleOutputCP(CP_UTF8)) atexit(w32_cp_back);
  }
}

// ---- the POSIX names, from here on

#define open w32_open
#define close w32_close
#define read w32_read
#define write w32_write
#define pread(fd, b, n, off) w32_read_at(fd, b, n, (int64_t)(off))
#define pwrite(fd, b, n, off) w32_write_at(fd, b, n, (int64_t)(off))
#define lseek w32_lseek
#define ftruncate w32_ftruncate
#define fsync w32_fsync
#define fdatasync w32_fsync
#undef stat
#undef fstat
#undef lstat
#define stat w32_stat
#define fstat w32_fstat
#define lstat w32_lstat
#define statvfs w32_statvfs
#define chmod w32_chmod
#define fchmod w32_fchmod
#define mkdir w32_mkdir
#define remove w32_remove
#define rename w32_rename
#define symlink w32_symlink
#define readlink w32_readlink
#define realpath w32_realpath
#define getcwd w32_getcwd
#define flock w32_flock
#define fcntl w32_fcntl
#define DIR w32_dir
#define dirent w32_dirent
#define opendir w32_opendir
#define readdir w32_readdir
#define closedir w32_closedir
#define getenv w32_getenv
#define strerror w32_strerror
#define clock_gettime w32_clock_gettime
#define nanosleep w32_nanosleep
#define pollfd w32_pollfd
#define poll w32_poll
#define socket w32_socket
#define bind w32_bind
#define listen w32_listen
#define accept w32_accept
#define connect w32_connect
#define shutdown w32_shutdown
#define send w32_send
#define sendto w32_sendto
#define recv w32_recv
#define recvfrom w32_recvfrom
#define getsockname w32_getsockname
#define getpeername w32_getpeername
#define setsockopt w32_setsockopt
#define getsockopt w32_getsockopt
#define getaddrinfo w32_getaddrinfo
#undef gai_strerror
#define gai_strerror w32_gai_strerror
#define waitpid w32_waitpid
#define kill w32_kill
#define getpgid w32_getpgid
#define getpid() ((int64_t)GetCurrentProcessId())
#undef SO_REUSEPORT
