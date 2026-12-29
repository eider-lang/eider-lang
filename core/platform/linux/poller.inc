/* Readiness: a new poller, what it watches, and what is ready (part of eider_core.c; the contract is there and in core/ABI.md). */

EC_FN(int64_t, ec_poll_new, (void)) {
  int fd = epoll_create1(EPOLL_CLOEXEC);
  return fd < 0 ? fail() : fd;
}

EC_FN(int64_t, ec_poll_ctl, (int32_t pfd, int32_t op, int32_t fd, int32_t interest, int64_t token)) {
  if (op < 0 || op > 2 || interest < 0 || interest > 15) return -EINVAL;
  struct epoll_event ev;
  memset(&ev, 0, sizeof ev);
  if (interest & 1) ev.events |= EPOLLIN | EPOLLRDHUP;
  if (interest & 2) ev.events |= EPOLLOUT;
  if (interest & 4) ev.events |= EPOLLET;
  if (interest & 8) ev.events |= EPOLLONESHOT;
  ev.data.u64 = (uint64_t)token;
  int o = op == 0 ? EPOLL_CTL_ADD : op == 1 ? EPOLL_CTL_MOD : EPOLL_CTL_DEL;
  return epoll_ctl(pfd, o, fd, &ev) == 0 ? 0 : fail();
}

/* epoll_wait with the timeout in nanoseconds (< 0 forever): epoll_pwait2 where the kernel has it
   (Linux 5.11; called by number, so the C library need not know it), else, and where a seccomp
   filter refuses it, epoll_wait with the milliseconds rounded up. */
static int ep_wait_ns(int ep, struct epoll_event *ev, int m, int64_t ns) {
  if (ns <= 0) return epoll_wait(ep, ev, m, ns < 0 ? -1 : 0);
#if defined(SYS_epoll_pwait2)
  static atomic_int no_pwait2;
  if (!atomic_load_explicit(&no_pwait2, memory_order_relaxed)) {
    struct {
      int64_t sec, nsec; /* the kernel's timespec: two 64-bit fields on every architecture */
    } ts = {ns / 1000000000, ns % 1000000000};
    long n = syscall(SYS_epoll_pwait2, ep, ev, m, &ts, NULL, (size_t)8);
    if (n >= 0 || (errno != ENOSYS && errno != EPERM)) return (int)n;
    atomic_store_explicit(&no_pwait2, 1, memory_order_relaxed);
  }
#endif
  int64_t ms = ns / 1000000 + (ns % 1000000 != 0);
  return epoll_wait(ep, ev, m, ms > INT_MAX ? INT_MAX : (int)ms);
}

__attribute__((noinline)) static int64_t poll_collect(int32_t pfd, int m, int64_t t) {
  out_len = 0; /* a task that parked is on another thread now: this is that thread's buffer */
  struct epoll_event *ev = malloc((size_t)m * sizeof *ev);
  if (!ev) return -ENOMEM;
  int n = ep_wait_ns(pfd, ev, m, t);
  if (n < 0 && errno == EINTR) n = epoll_wait(pfd, ev, m, 0); /* collect, don't wait again */
  if (n < 0) {
    int64_t r = errno == EINTR ? 0 : fail();
    free(ev);
    return r;
  }
  for (int i = 0; i < n; i++) {
    uint32_t e = ev[i].events, f = 0;
    if (e & EPOLLIN) f |= 1;
    if (e & EPOLLOUT) f |= 2;
    if (e & EPOLLERR) f |= 4;
    if (e & EPOLLHUP) f |= 8;
    if (e & EPOLLRDHUP) f |= 16;
    event_put(ev[i].data.u64, f);
  }
  free(ev);
  return n;
}
