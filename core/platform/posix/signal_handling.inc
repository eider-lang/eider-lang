/* The signal handler, SIGPIPE, and the signals of a child between fork and exec (part of eider_core.c). */

static void on_signal(int n) {
#if defined(EC_HOLDS)
  if (n > 0 && n < 64) {
    /* first noted, then asked whether it is held: so ec_signal_mask misses none that comes meanwhile */
    atomic_store(&sig_came[n], 1);
    if (atomic_load(&sig_held[n]) || !atomic_exchange(&sig_came[n], 0)) return;
  }
#endif
  put_signal(n);
#if defined(SIGWINCH)
  if (n == SIGWINCH) size_changed();
#endif
  if (n == SIGCONT) term_again();
}

/* SIGPIPE is ignored from the first socket, pipe or piped spawn on (ABI.md "SIGPIPE"). */
static pthread_once_t sigpipe_once = PTHREAD_ONCE_INIT;
static void ignore_sigpipe(void) {
  struct sigaction sa;
  memset(&sa, 0, sizeof sa);
  sa.sa_handler = SIG_IGN;
  sigemptyset(&sa.sa_mask);
  sigaction(SIGPIPE, &sa, NULL);
}
static void ignore_sigpipe_once(void) { pthread_once(&sigpipe_once, ignore_sigpipe); }

/* Around fork: every signal blocked in the forking thread, so no handler of ours runs in the
   child before it has reset them. */
static void block_signals(sigset_t *old) {
  sigset_t all;
  sigfillset(&all);
  pthread_sigmask(SIG_SETMASK, &all, old);
}

static void restore_signals(const sigset_t *old) { pthread_sigmask(SIG_SETMASK, old, NULL); }

/* In a forked child, before exec (async-signal-safe calls only): signals the core delivers
   to the signal pipe, and SIGPIPE, go back to their defaults, and the mask is emptied, so the
   new program starts as it would from a shell. With `all`, signals that are ignored too: for a program on
   a terminal of its own, whose Ctrl-C must work however we were started (a shell ignores it for `tool &`). */
static void child_reset_signals(int all) {
  struct sigaction dfl, cur;
  memset(&dfl, 0, sizeof dfl);
  dfl.sa_handler = SIG_DFL;
  sigemptyset(&dfl.sa_mask);
  for (int n = 1; n < NSIG; n++) { /* (any other handler goes with exec) */
    if (n == SIGKILL || n == SIGSTOP) continue;
    if (sigaction(n, NULL, &cur) == 0 && ((all && cur.sa_handler == SIG_IGN) || cur.sa_handler == on_signal || cur.sa_handler == term_on_signal || n == SIGPIPE))
      sigaction(n, &dfl, NULL);
  }
  sigset_t none;
  sigemptyset(&none);
  sigprocmask(SIG_SETMASK, &none, NULL);
}
