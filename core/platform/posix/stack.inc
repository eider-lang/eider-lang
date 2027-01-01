/* The guarded stacks of the runtime's threads, and the report of an overflow (part of eider_rt.c, which explains them). */

static _Thread_local uintptr_t guard_lo, guard_hi; /* this thread's guard, [lo, hi) */
static struct sigaction old_segv, old_bus;
static pthread_once_t fault_once = PTHREAD_ONCE_INIT;

static void fault_write(const char *s) {
  size_t n = strlen(s);
  while (n > 0) {
    ssize_t w = write(2, s, n);
    if (w <= 0) return;
    s += w;
    n -= (size_t)w;
  }
}

static void on_fault(int sig, siginfo_t *si, void *ctx) {
  uintptr_t a = (uintptr_t)si->si_addr;
  if (guard_hi != 0 && a >= guard_lo && a < guard_hi) {
    const char *file = atomic_load(&trap_file);
    /* Like any trap, flush what `print` buffered, but only if no other thread is inside
       stdio (trylock: never wait in a signal handler). Not async-signal-safe in general;
       the process is ending, and the worst case (this thread overflowed inside stdio, which
       owns the lock) is a second fault, which ends it with SIGSEGV as before. */
    if (ftrylockfile(stdout) == 0) fflush(stdout);
    if (ec_term_restore) ec_term_restore();
    fault_write("eider: runtime error: stack overflow (");
    fault_write(file ? file : "");
    fault_write(")\n");
    _exit(101);
  }
  struct sigaction *old = sig == SIGBUS ? &old_bus : &old_segv;
  if ((old->sa_flags & SA_SIGINFO) && old->sa_sigaction) {
    old->sa_sigaction(sig, si, ctx);
    return;
  }
  if (!(old->sa_flags & SA_SIGINFO) && old->sa_handler != SIG_DFL && old->sa_handler != SIG_IGN) {
    old->sa_handler(sig);
    return;
  }
  if (ec_term_restore) ec_term_restore();
  /* the default action: returning repeats the faulting access, which now ends the process */
  struct sigaction dfl;
  memset(&dfl, 0, sizeof dfl);
  dfl.sa_handler = SIG_DFL;
  sigemptyset(&dfl.sa_mask);
  sigaction(sig, &dfl, NULL);
}

/* One sigaction: on_fault for sig, on the alternate stack, keeping the old handler. */
static void fault_handler_set(int sig, struct sigaction *old) {
  struct sigaction sa;
  memset(&sa, 0, sizeof sa);
  sa.sa_sigaction = on_fault;
  sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
  sigemptyset(&sa.sa_mask);
  if (sigaction(sig, &sa, old) != 0) memset(old, 0, sizeof *old); /* old: the default */
}

static void fault_handlers_install(void) {
  fault_handler_set(SIGSEGV, &old_segv);
  fault_handler_set(SIGBUS, &old_bus);
}

static size_t page_size(void) {
  long p = sysconf(_SC_PAGESIZE);
  return p > 0 ? (size_t)p : 4096;
}

/* n rounded up to a multiple of the page size p. */
static size_t page_round(size_t n, size_t p) { return (n + p - 1) / p * p; }

/* One mmap: n bytes of private, zeroed, readable and writable memory, or NULL. */
static unsigned char *map_anon(size_t n) {
#ifdef MAP_NORESERVE
  /* (a stack: only what is touched counts, as for the stacks of tasks) */
  void *m = mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
#else
  void *m = mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
#endif
  return m == MAP_FAILED ? NULL : (unsigned char *)m;
}

#if !defined(__APPLE__) /* (the guard is the system's there) */
/* One mprotect: no access at all to [p, p + n). */
static bool map_protect_none(unsigned char *p, size_t n) { return mprotect(p, n, PROT_NONE) == 0; }
#endif

static void map_release(unsigned char *p, size_t n) {
  if (p) munmap(p, n);
}

/* One sigaltstack: [p, p + n) is this thread's alternate signal stack; old: what it had. */
static void altstack_set(unsigned char *p, size_t n, stack_t *old) {
  stack_t ss;
  memset(&ss, 0, sizeof ss);
  memset(old, 0, sizeof *old);
  old->ss_flags = SS_DISABLE;
  ss.ss_sp = p;
  ss.ss_size = n;
  sigaltstack(&ss, old);
}

/* ... and back to what the thread had before (none, or a sanitizer's). A sanitizer unmaps the stack
   it finds here when the thread ends, so ours, a part of the thread's mapping, may not stay: the
   mapping is released as a whole after the join, and by then the hole could be another thread's
   memory. Darwin refuses a size of 0 even to turn the stack off. */
static void altstack_restore(const stack_t *old, size_t n) {
  stack_t ss = *old;
  if (ss.ss_flags & SS_DISABLE) {
    ss.ss_sp = NULL;
    ss.ss_size = n;
    ss.ss_flags = SS_DISABLE;
  }
  sigaltstack(&ss, NULL);
}

/* The sizes of the three parts of a thread's mapping. */
static void stack_parts(size_t *alt, size_t *guard, size_t *stack) {
  size_t p = page_size();
  size_t a = EI_THREAD_ALTSTACK;
#if defined(SIGSTKSZ)
  if (a < (size_t)SIGSTKSZ) a = (size_t)SIGSTKSZ;
#endif
  *alt = page_round(a, p);
  *guard = page_round(EI_THREAD_GUARD, p);
  *stack = page_round(EI_THREAD_STACK, p);
}

/* What a runtime thread runs: its alternate stack and guard, then t->run(t->arg). */
static void *thread_main(void *p) {
  ei_thread *t = p;
  size_t alt, guard, stack;
  stack_parts(&alt, &guard, &stack);
  stack_t before;
  altstack_set(t->map, alt, &before);
#if defined(__APPLE__)
  guard_hi = (uintptr_t)pthread_get_stackaddr_np(pthread_self()) - pthread_get_stacksize_np(pthread_self());
  guard_lo = guard_hi - guard;
#else
  guard_lo = (uintptr_t)(t->map + alt);
  guard_hi = guard_lo + guard;
#endif
#ifdef EI_RT_PROFILE
  prof_thread_begin();
#endif
  if (t->until) ei_until_set(t->until); /* (0: a thread of the runtime's own) */
  void *r = t->run(t->arg);
#ifdef EI_RT_PROFILE
  prof_thread_end();
#endif
  guard_lo = guard_hi = 0;
  altstack_restore(&before, alt);
  return r;
}

/* Starts t on a mapping of its own with a stack of `want` bytes (rounded up to whole pages);
   false if the system refused (then nothing is left, and errno says why). */
static bool thread_start_sized(ei_thread *t, size_t want) {
  size_t alt, guard, stack;
  stack_parts(&alt, &guard, &stack);
  stack = page_round(want, page_size());
#if defined(__APPLE__)
  /* The guard and the stack are the system's here, and only the alternate stack is ours: Darwin's
     pthread_join can return while the thread is still in the last lines of its exit, on its stack,
     unless the system frees that stack (the kernel does, when the thread is gone). */
  size_t len = alt;
#else
  size_t len = alt + guard + stack;
#endif
  unsigned char *m = map_anon(len);
  if (!m) return false;
  pthread_attr_t a;
#if defined(__APPLE__)
  int err = 0;
#else
  int err = map_protect_none(m + alt, guard) ? 0 : errno;
#endif
  if (!err) err = pthread_attr_init(&a);
  if (!err) {
    t->map = m;
    t->map_len = len;
#if defined(__APPLE__)
    err = pthread_attr_setstacksize(&a, stack);
    if (!err) err = pthread_attr_setguardsize(&a, guard);
#else
    err = pthread_attr_setstack(&a, m + alt + guard, stack);
#endif
    if (!err) err = pthread_create(&t->th, &a, thread_main, t);
    pthread_attr_destroy(&a);
  }
  if (err) {
    map_release(m, len);
    t->map = NULL;
    t->map_len = 0;
    errno = err;
  }
  return err == 0;
}

/* ... with the stack every spawned thread has. */
static bool thread_start_guarded(ei_thread *t) { return thread_start_sized(t, EI_THREAD_STACK); }
