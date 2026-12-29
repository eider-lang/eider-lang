/* The timer that asks for samples (part of eider_prof.c). */

/* Elsewhere one process-wide interval timer (ITIMER_PROF: CPU time), whose SIGPROF lands on a
   running thread. */
static void prof_itimer_set(bool on) {
  struct itimerval it;
  memset(&it, 0, sizeof it);
  if (on) {
    it.it_interval.tv_usec = (suseconds_t)(prof_period_ns() / 1000);
    it.it_value.tv_usec = (suseconds_t)(prof_period_ns() / 1000);
  }
  setitimer(ITIMER_PROF, &it, NULL);
}
