/* Terminals (part of eider_core.c; ABI.md "Terminals"). */

/* The size of the terminal `fd` in characters: rows * 65536 + columns. */
EC_FN(int64_t, ec_term_size, (int32_t fd)) {
  struct winsize w;
  return ioctl(fd, TIOCGWINSZ, &w) < 0 ? fail() : (int64_t)w.ws_row << 16 | w.ws_col;
}

/* Sets it: the programs in the terminal's foreground get SIGWINCH when it is another. */
EC_FN(int64_t, ec_term_resize, (int32_t fd, int32_t rows, int32_t cols)) {
  if (rows < 1 || rows > 65535 || cols < 1 || cols > 65535) return -EINVAL;
  struct winsize w = {(unsigned short)rows, (unsigned short)cols, 0, 0};
  return ioctl(fd, TIOCSWINSZ, &w) < 0 ? fail() : 0;
}

/* A new pseudo-terminal of that size: out = our end, then the end for the program (u32 each; close-on-exec). */
EC_FN(int64_t, ec_pty_open, (int32_t rows, int32_t cols)) {
  out_len = 0;
  if (rows < 1 || rows > 65535 || cols < 1 || cols > 65535) return -EINVAL;
  char name[128];
#if defined(__APPLE__)
  /* (it takes no O_CLOEXEC: a program that another thread starts right now can inherit it) */
  int ours = posix_openpt(O_RDWR | O_NOCTTY), theirs = -1;
#else
  int ours = posix_openpt(O_RDWR | O_NOCTTY | O_CLOEXEC), theirs = -1;
#endif
  int64_t r = 0;
  if (ours < 0) return fail();
  if (fcntl(ours, F_SETFD, FD_CLOEXEC) < 0 || grantpt(ours) < 0 || unlockpt(ours) < 0) r = fail();
#if defined(__linux__)
  if (!r && (errno = ptsname_r(ours, name, sizeof name)) != 0) r = fail();
#elif defined(__APPLE__)
  if (!r && ioctl(ours, TIOCPTYGNAME, name) < 0) r = fail();
#else
  const char *n = r ? NULL : ptsname(ours);
  if (!r && (!n || strlen(n) >= sizeof name)) r = -ENOTTY;
  if (!r) strcpy(name, n);
#endif
  if (!r && (theirs = open(name, O_RDWR | O_NOCTTY | O_CLOEXEC)) < 0) r = fail();
  if (!r) r = ec_term_resize(theirs, rows, cols);
  if (r) {
    close_fd(&theirs);
    close_fd(&ours);
    return r;
  }
  out_u32((uint32_t)ours);
  out_u32((uint32_t)theirs);
  return 0;
}

/* Key-by-key input, and the terminal put back however the program ends.

   One terminal at a time. Its settings before are kept here, where a signal handler finds them: `term.on` is set after the
   rest is filled in, and what a handler does is only calls that are allowed in one. */

#define TERM_UNDO 256
static struct {
  atomic_int on;     /* 1: key by key now, 2: put back for a stop (Ctrl-Z), to be set again */
  int fd;            /* our own descriptor of the terminal */
  int out;           /* one that can be written, for `undo`; -1: none */
  pid_t pid;         /* a forked child leaves the terminal alone */
  struct termios was, keys;
  unsigned char undo[TERM_UNDO]; /* written before the settings are put back */
  size_t nundo;
  int64_t id, ids;   /* who has it, also while it is paused (0: nobody), and how many there were */
} term = {.fd = -1, .out = -1};
static pthread_mutex_t term_mu = PTHREAD_MUTEX_INITIALIZER;
static atomic_int term_guarded;          /* the handlers below are installed */
static int size_pipe[2] = {-1, -1};      /* readable when a window changed its size */

/* The settings: 0, or -1 and errno. A program in the background is stopped there (SIGTTOU) until it has the terminal again; but not when
   it ends. */
static int term_set(const struct termios *t, int ends) {
  sigset_t s, old;
  int r;
  sigemptyset(&s);
  if (ends) sigaddset(&s, SIGTTOU);
  pthread_sigmask(SIG_BLOCK, &s, &old);
  while ((r = tcsetattr(term.fd, TCSANOW, t)) < 0 && errno == EINTR) {}
  int e = errno;
  pthread_sigmask(SIG_SETMASK, &old, NULL);
  errno = e;
  return r;
}

static void term_undo(int next) {
  int one = 1;
  if (atomic_load(&term.on) != 1 || term.pid != getpid()) return;
  if (!atomic_compare_exchange_strong(&term.on, &one, next)) return;
  /* in the background the terminal is another program's, a shell's mostly, with that one's settings */
  pid_t front = tcgetpgrp(term.fd);
  if (front > 0 && front != getpgid(0)) return;
  if (term.out >= 0 && term.nundo) (void)!write(term.out, term.undo, term.nundo);
  term_set(&term.was, 1);
}

/* The terminal as it was before ec_term_raw; nothing when it is. Async-signal-safe. */
EC_FN(void, ec_term_restore, (void)) {
  int e = errno;
  term_undo(0);
  errno = e;
}

/* Key by key again after a stop. */
static void term_again(void) {
  int two = 2;
  if (atomic_load(&term.on) != 2 || term.pid != getpid()) return;
  if (atomic_compare_exchange_strong(&term.on, &two, 1)) term_set(&term.keys, 0);
}

static void size_changed(void) {
  int e = errno;
  if (size_pipe[1] >= 0) (void)!write(size_pipe[1], "", 1); /* full: it is readable already */
  errno = e;
}

static void term_handler(int n, void (*f)(int)) {
  struct sigaction sa;
  memset(&sa, 0, sizeof sa);
  sa.sa_handler = f;
  sa.sa_flags = SA_RESTART | SA_ONSTACK;
  sigemptyset(&sa.sa_mask);
  sigaction(n, &sa, NULL);
}

/* A signal whose default ends or stops the program: the terminal first, then what the signal does. */
static void term_on_signal(int n) {
  int e = errno;
  if (n == SIGWINCH) size_changed();
  else if (n == SIGCONT) term_again();
  else {
    sigset_t s, old;
    term_undo(n == SIGTSTP ? 2 : 0);
    term_handler(n, SIG_DFL);
    raise(n);
    if (n == SIGTSTP) {
      /* it stops here, and goes on here */
      sigemptyset(&s);
      sigaddset(&s, n);
      pthread_sigmask(SIG_UNBLOCK, &s, &old);
      pthread_sigmask(SIG_SETMASK, &old, NULL);
      term_handler(n, term_on_signal);
      term_again();
    }
  }
  errno = e;
}

static const int term_signals[] = {SIGHUP, SIGINT, SIGQUIT, SIGTERM, SIGABRT, SIGALRM, SIGUSR1, SIGUSR2,
                                   SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGTRAP, SIGPIPE, SIGXCPU, SIGXFSZ,
                                   SIGSYS, SIGVTALRM, SIGPROF, SIGTSTP, SIGCONT, SIGWINCH,
#if defined(__linux__)
                                   SIGIO, SIGPWR, SIGSTKFLT, /* (elsewhere they do nothing by default, or don't exist) */
#endif
};

/* What ec_signal_set puts in place of the default action. */
static void (*term_default(int n))(int) {
  if (atomic_load(&term_guarded))
    for (size_t i = 0; i < sizeof term_signals / sizeof term_signals[0]; i++)
      if (term_signals[i] == n) return term_on_signal;
  return SIG_DFL;
}

static void term_at_exit(void) {
  if (atomic_load(&term.on) != 1) return;
  fflush(stdout);
  ec_term_restore();
}

/* Only signals that have their default action: one that is watched, ignored or a sanitizer's stays so. (Its flags say nothing: macOS
   gives some for a default action too.) */
static int64_t term_guard(void) {
  struct sigaction cur;
  if (atomic_load(&term_guarded)) return 0;
  if (cloexec_pipe(size_pipe) != 0) return fail();
  if (set_cloexec_nonblock(size_pipe[0], 1) != 0 || set_cloexec_nonblock(size_pipe[1], 1) != 0) {
    int64_t e = fail();
    close_fd(&size_pipe[0]);
    close_fd(&size_pipe[1]);
    return e;
  }
  atexit(term_at_exit);
  for (size_t i = 0; i < sizeof term_signals / sizeof term_signals[0]; i++)
    if (sigaction(term_signals[i], NULL, &cur) == 0 && cur.sa_handler == SIG_DFL)
      term_handler(term_signals[i], term_on_signal);
  atomic_store(&term_guarded, 1);
  return 0;
}

static int term_writable(int fd) {
  int f = isatty(fd) ? fcntl(fd, F_GETFL) : -1;
  return f >= 0 && (f & O_ACCMODE) != O_RDONLY;
}

/* Whether two descriptors are the same terminal. */
static int term_same(int a, int b) {
  struct stat x, y;
  return fstat(a, &x) == 0 && fstat(b, &y) == 0 && S_ISCHR(y.st_mode) && x.st_dev == y.st_dev && x.st_ino == y.st_ino && x.st_rdev == y.st_rdev;
}

/* The terminal `fd` gives each key at once and shows none; in = what to write to it before it is put back (at most 256 bytes).
   id: 0, or what an earlier call gave, to begin again after ec_term_pause. Returns the id (1 and up). out = the descriptor to read
   the keys from, then one that is readable when the size changed (u32 each; both stay ours). -EBUSY: someone has a terminal in this mode, or paused. */
EC_FN(int64_t, ec_term_raw, (int32_t fd, int64_t id)) {
  size_t n = in_len;
  int64_t r = 0;
  in_len = 0;
  out_len = 0;
  if (n > TERM_UNDO || id < 0) return -EINVAL;
  pthread_mutex_lock(&term_mu);
  if (term.id && term.pid == getpid() && (id != term.id || atomic_load(&term.on))) {
    r = -EBUSY;
  } else {
    struct termios t;
    int own = term.fd;
    if (tcgetattr(fd, &t) < 0) r = fail();
    /* the number stays the same for who has it in a poller */
    else if ((own < 0 || !term_same(fd, own)) && (own = fcntl(fd, F_DUPFD_CLOEXEC, 3)) < 0) r = fail();
    if (!r) r = term_guard();
    if (r) {
      if (own != term.fd) close_fd(&own);
    } else {
      atomic_store(&term.on, 0);
      if (own != term.fd) close_fd(&term.fd);
      term.fd = own;
      term.pid = getpid();
      term.was = term.keys = t;
      /* each byte as it comes, Ctrl-C and Ctrl-Z too; what is written stays as it was: \n begins a new line */
      term.keys.c_iflag &= ~(tcflag_t)(IGNBRK | BRKINT | PARMRK | ISTRIP | INLCR | IGNCR | ICRNL | IXON);
      term.keys.c_lflag &= ~(tcflag_t)(ECHO | ECHONL | ICANON | ISIG | IEXTEN);
      term.keys.c_cflag = (term.keys.c_cflag & ~(tcflag_t)(CSIZE | PARENB)) | CS8;
      term.keys.c_cc[VMIN] = 1;
      term.keys.c_cc[VTIME] = 0;
      term.out = term_writable(own) ? own : term_writable(1) ? 1 : term_writable(2) ? 2 : -1;
      if (n) memcpy(term.undo, in_p, n);
      term.nundo = n;
      term.id = id ? id : ++term.ids;
      atomic_store(&term.on, 1);
      if (term_set(&term.keys, 0) < 0) {
        r = fail();
        atomic_store(&term.on, 0);
        term.id = id; /* (one that was paused stays so) */
      } else {
        out_u32((uint32_t)own);
        out_u32((uint32_t)size_pipe[0]);
        r = term.id;
      }
    }
  }
  pthread_mutex_unlock(&term_mu);
  return r;
}

/* What was typed, as ec_read_fd, or -EAGAIN when nothing is there: of several that saw the terminal readable, one gets it, and the
   others don't wait in the read. (Without O_NONBLOCK, which every program on the terminal would see.) */
EC_FN(int64_t, ec_term_read, (int32_t fd, int64_t max)) {
  struct pollfd p = {fd, POLLIN, 0};
  int64_t r;
  int n;
  pthread_mutex_lock(&term_mu);
  while ((n = poll(&p, 1, 0)) < 0 && errno == EINTR) {}
  if (n > 0) {
    r = ec_read_fd(fd, max);
  } else {
    r = n < 0 ? fail() : -EAGAIN;
    out_len = 0;
  }
  pthread_mutex_unlock(&term_mu);
  return r;
}

/* The terminal as it was, if `id` is who has it: `id` keeps it, and ec_term_raw begins again. */
EC_FN(void, ec_term_pause, (int64_t id)) {
  pthread_mutex_lock(&term_mu);
  if (term.id == id && atomic_load(&term.on)) {
    fflush(stdout);
    ec_term_restore();
    atomic_store(&term.on, 0);
  }
  pthread_mutex_unlock(&term_mu);
}

/* The same, and `id` has it no more. */
EC_FN(void, ec_term_end, (int64_t id)) {
  ec_term_pause(id);
  pthread_mutex_lock(&term_mu);
  if (term.id == id) term.id = 0;
  pthread_mutex_unlock(&term_mu);
}

/* What Ctrl-Z does elsewhere: the terminal as it was, and the program stops until it is continued. Only this process: to signal the
   others of its group takes more than `io`. It stops also when the program watches or ignores SIGTSTP. */
EC_FN(int64_t, ec_term_suspend, (void)) {
  struct sigaction was;
  if (sigaction(SIGTSTP, NULL, &was) < 0) return fail();
  if (was.sa_handler != term_on_signal) term_handler(SIGTSTP, term_on_signal);
  int64_t r = raise(SIGTSTP) != 0 ? fail() : 0;
  if (was.sa_handler != term_on_signal) sigaction(SIGTSTP, &was, NULL);
  return r;
}
