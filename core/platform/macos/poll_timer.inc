/* Waiting with an exact time-out (part of eider_core.c). */

/* macOS has no ppoll, and it lets the time-outs of poll and nanosleep slip to save power: a sleep of
   20 ms was seen to take 100 (#310). So a one-shot timer of a kqueue, marked critical, is polled next
   to the descriptors (none for a sleep); poll's own time-out is only there in case the timer never
   comes. Without a descriptor for the queue the milliseconds are rounded up. */
static int poll_timer(struct pollfd *p, nfds_t n, int64_t ns) {
  struct pollfd q[3];
  struct kevent t;
  int kq = n <= 2 ? kqueue() : -1;
  if (kq < 0) return poll_ms_up(p, n, ns);
  EV_SET(&t, 1, EVFILT_TIMER, EV_ADD | EV_ONESHOT, NOTE_NSECONDS | NOTE_CRITICAL, (intptr_t)ns, NULL);
  if (kevent(kq, &t, 1, NULL, 0, NULL) != 0) {
    close(kq);
    return poll_ms_up(p, n, ns);
  }
  for (nfds_t i = 0; i < n; i++) q[i] = p[i];
  q[n].fd = kq;
  q[n].events = POLLIN;
  q[n].revents = 0;
  int r = poll_ms_up(q, n + 1, ns + 1000000), e = errno;
  if (r > 0 && q[n].revents) r--;
  for (nfds_t i = 0; i < n; i++) p[i].revents = q[i].revents;
  close(kq);
  errno = e;
  return r;
}
#define EC_TIMER_NS 100000000
