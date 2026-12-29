/* Taking the samples (part of eider_prof.c). */

/* Windows has no SIGPROF: a thread of the profiler's own stops each of the others for a moment at the
   profiling rate and copies its shadow stack. A thread that used no CPU time since is not sampled
   (unless the clock is the wall's): one sample stands for a period of its CPU cycles. Between
   SuspendThread and ResumeThread nothing may be called that takes a lock the stopped thread could
   hold: the capture only copies memory. */
static HANDLE prof_sampler_th;
static atomic_bool prof_sampler_stop;
static long prof_period_ns(void);

static void prof_sample_one(prof_thr *t) {
  unsigned tail = atomic_load_explicit(&t->tail, memory_order_relaxed);
  unsigned head = atomic_load_explicit(&t->head, memory_order_acquire);
  if (tail - head >= PROF_RING) {
    atomic_fetch_add_explicit(&t->dropped, 1, memory_order_relaxed);
    return;
  }
  prof_sample *s = &t->ring[tail % PROF_RING];
  uint32_t trunc = 0, n = 0, label = 0;
  CONTEXT c;
  c.ContextFlags = CONTEXT_CONTROL;
  if (SuspendThread(t->th) == (DWORD)-1) return;
  bool stopped = GetThreadContext(t->th, &c) != 0; /* SuspendThread alone does not wait until it is */
  if (stopped) {
    ei_prof_frame *st = *t->cur;
    n = prof_capture_of(s->f, &trunc, *t->depth, st ? st : t->own);
    label = *t->label;
  }
  ResumeThread(t->th);
  if (!stopped) return;
  s->n = n | (trunc ? 0x80000000u : 0);
  s->label = label;
  atomic_store_explicit(&t->tail, tail + 1, memory_order_release);
}

static DWORD WINAPI prof_sampler(void *u) {
  (void)u;
  HANDLE tm = CreateWaitableTimerExW(NULL, NULL, 2 /* CREATE_WAITABLE_TIMER_HIGH_RESOLUTION */, TIMER_ALL_ACCESS);
  uint64_t tsc0 = __builtin_ia32_rdtsc(), ns0 = prof_now();
  while (!atomic_load(&prof_sampler_stop)) {
    LARGE_INTEGER due;
    due.QuadPart = -(prof_period_ns() / 100);
    if (tm && SetWaitableTimer(tm, &due, 0, NULL, NULL, FALSE)) WaitForSingleObject(tm, INFINITE);
    else Sleep((DWORD)(prof_period_ns() / 1000000 + 1));
    uint64_t dn = prof_now() - ns0, dt = __builtin_ia32_rdtsc() - tsc0;
    uint64_t period = dn ? (uint64_t)((double)dt / (double)dn * (double)prof_period_ns()) : 0;
    pthread_mutex_lock(&prof_reg_mu);
    for (prof_thr *t = prof_threads; t; t = t->next) {
      if (atomic_load(&t->done) || !t->ring || !t->th) continue;
      ULONG64 cy = 0;
      QueryThreadCycleTime(t->th, &cy);
      t->owed += cy - t->cycles;
      t->cycles = cy;
      if (!atomic_load(&prof_running)) t->owed = 0;
      else if (prof_wall) prof_sample_one(t);
      else if (period && t->owed >= period) {
        t->owed -= period;
        if (t->owed > 4 * period) t->owed = 4 * period; /* the sampler itself got no turn for long */
        prof_sample_one(t);
      }
    }
    pthread_mutex_unlock(&prof_reg_mu);
  }
  if (tm) CloseHandle(tm);
  return 0;
}
