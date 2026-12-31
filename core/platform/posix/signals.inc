/* ec_signal_set and ec_signal_mask (part of eider_core.c; ABI.md "Signals"). */

/* how: 0 default action, 1 ignore, 2 deliver to the signal pipe (SA_RESTART). */
EC_FN(int64_t, ec_signal_set, (int32_t sig, int32_t how)) {
  int n = sig_native(sig);
  if (n <= 0 || how < 0 || how > 2) return -EINVAL;
  struct sigaction sa;
  memset(&sa, 0, sizeof sa);
  sigemptyset(&sa.sa_mask);
  if (how == 2) {
    int64_t p = ec_signal_fd();
    if (p < 0) return p;
    sa.sa_handler = on_signal;
    sa.sa_flags = SA_RESTART | (n == SIGCHLD ? SA_NOCLDSTOP : 0);
  } else {
    sa.sa_handler = how == 0 ? term_default(n) : SIG_IGN;
    if (sa.sa_handler == term_on_signal) sa.sa_flags = SA_RESTART | SA_ONSTACK; /* as term_handler */
  }
#if defined(EC_HOLDS)
  int again = 0;
  if (n < 64) {
    if (how != 2 && atomic_load(&sig_held[n])) {
      /* still blocked, now by the thread's mask, as where nothing is held here */
      sigset_t s;
      sigemptyset(&s);
      sigaddset(&s, n);
      pthread_sigmask(SIG_BLOCK, &s, NULL);
      atomic_store(&sig_held[n], 0);
      if (atomic_exchange(&sig_came[n], 0) && how == 0) again = 1;
    }
    atomic_store(&sig_watched[n], how == 2);
  }
#endif
  int r = sigaction(n, &sa, NULL);
#if defined(EC_HOLDS)
  if (r == 0 && again) pthread_kill(pthread_self(), n); /* one that came meanwhile: pending until unblocked */
#endif
  return r == 0 ? 0 : fail();
}

/* Block (block != 0) or unblock sig in the calling thread's mask. */
EC_FN(int64_t, ec_signal_mask, (int32_t sig, int32_t block)) {
  int n = sig_native(sig);
  if (n <= 0) return -EINVAL;
#if defined(EC_HOLDS)
  if (n < 64 && atomic_load(&sig_watched[n])) {
    atomic_store(&sig_held[n], block != 0);
    if (block) return 0;
    if (atomic_exchange(&sig_came[n], 0)) put_signal(n);
  }
#endif
  sigset_t s;
  sigemptyset(&s);
  sigaddset(&s, n);
  int e = pthread_sigmask(block ? SIG_BLOCK : SIG_UNBLOCK, &s, NULL);
  return e ? -(int64_t)e : 0;
}
