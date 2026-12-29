/* Readiness: a new poller, what it watches, and what is ready (part of eider_core.c; the contract is there and in core/ABI.md). */

EC_FN(int64_t, ec_poll_new, (void)) {
  int fd = w32_poll_new();
  return fd < 0 ? fail() : fd;
}

EC_FN(int64_t, ec_poll_ctl, (int32_t pfd, int32_t op, int32_t fd, int32_t interest, int64_t token)) {
  if (op < 0 || op > 2 || interest < 0 || interest > 15) return -EINVAL;
  return w32_poll_ctl(pfd, op, fd, interest, (uint64_t)token) == 0 ? 0 : fail();
}

__attribute__((noinline)) static int64_t poll_collect(int32_t pfd, int m, int64_t t) {
  out_len = 0; /* a task that parked is on another thread now: this is that thread's buffer */
  w32_event *ev = malloc((size_t)m * sizeof *ev);
  if (!ev) return -ENOMEM;
  int n = w32_poll_wait(pfd, ev, m, t);
  int64_t r = n < 0 ? fail() : n;
  for (int i = 0; i < n; i++) event_put(ev[i].token, ev[i].flags);
  free(ev);
  return r;
}
