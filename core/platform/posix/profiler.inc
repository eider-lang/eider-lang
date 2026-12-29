/* Taking the samples (part of eider_prof.c). */

static void prof_on_sigprof(int sig) {
  (void)sig;
  int e = errno;
#ifdef PROF_KEY
  prof_thr *t = pthread_getspecific(prof_key);
#else
  prof_thr *t = prof_me;
#endif
  if (t && t->ring && atomic_load_explicit(&prof_running, memory_order_relaxed)) {
    unsigned tail = atomic_load_explicit(&t->tail, memory_order_relaxed);
    unsigned head = atomic_load_explicit(&t->head, memory_order_acquire);
    if (tail - head >= PROF_RING) {
      atomic_fetch_add_explicit(&t->dropped, 1, memory_order_relaxed);
    } else {
      prof_sample *s = &t->ring[tail % PROF_RING];
      uint32_t trunc;
      uint32_t n = prof_capture(s->f, &trunc);
      s->n = n | (trunc ? 0x80000000u : 0);
      s->label = prof_label;
      atomic_store_explicit(&t->tail, tail + 1, memory_order_release);
    }
  }
  errno = e;
}
