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

/* In a child before exec (async-signal-safe calls only): SIGPIPE and every signal with a handler go back to their defaults, and only then
   the mask is emptied. So the new program starts as it would from a shell, and no handler runs in a child that shares our memory. With `all`, signals that are ignored too: for a program on
   a terminal of its own, whose Ctrl-C must work however we were started (a shell ignores it for `tool &`). */
static void child_reset_signals(int all) {
  struct sigaction dfl, cur;
  memset(&dfl, 0, sizeof dfl);
  dfl.sa_handler = SIG_DFL;
  sigemptyset(&dfl.sa_mask);
  for (int n = 1; n < NSIG; n++) {
    if (n == SIGKILL || n == SIGSTOP) continue;
    if (sigaction(n, NULL, &cur) == 0 && cur.sa_handler != SIG_DFL && (cur.sa_handler != SIG_IGN || all || n == SIGPIPE)) sigaction(n, &dfl, NULL);
  }
  sigset_t none;
  sigemptyset(&none);
  sigprocmask(SIG_SETMASK, &none, NULL);
}
