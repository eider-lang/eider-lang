/* The timer that asks for samples (part of eider_prof.c). */

/* One timer_create: a timer for this thread on its CPU clock (or the monotonic clock for wall
   time) that sends SIGPROF to this thread only. */
static void prof_timer_create(prof_thr *t) {
  struct sigevent ev;
  memset(&ev, 0, sizeof ev);
  ev.sigev_notify = SIGEV_THREAD_ID;
  ev.sigev_signo = SIGPROF;
#if defined(sigev_notify_thread_id)
  ev.sigev_notify_thread_id = (pid_t)syscall(SYS_gettid);
#else
  ev._sigev_un._tid = (pid_t)syscall(SYS_gettid); /* glibc spells the member only this way */
#endif
  t->timed = timer_create(prof_wall ? CLOCK_MONOTONIC : CLOCK_THREAD_CPUTIME_ID, &ev, &t->timer) == 0;
}
/* One timer_settime: on at the profiling rate, or off. */
static void prof_timer_set(prof_thr *t, bool on) {
  if (!t->timed) return;
  struct itimerspec it;
  memset(&it, 0, sizeof it);
  if (on) {
    it.it_interval.tv_nsec = prof_period_ns();
    it.it_value.tv_nsec = prof_period_ns();
  }
  timer_settime(t->timer, 0, &it, NULL);
}
static void prof_timer_delete(prof_thr *t) {
  if (t->timed) timer_delete(t->timer);
  t->timed = false;
}
