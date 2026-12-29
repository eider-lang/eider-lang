/* Readiness: a new poller, what it watches, and what is ready (part of eider_core.c; the contract is there and in core/ABI.md). */

/* (macOS has kqueue too, and takes this file) */
#if defined(__NetBSD__) && defined(__NetBSD_Version__) && __NetBSD_Version__ < 1000000000
#define EC_UDATA(t) ((intptr_t)(t))
#else
#define EC_UDATA(t) ((void *)(uintptr_t)(t))
#endif
#if defined(EV_DISPATCH)
#define EC_EV_ONESHOT EV_DISPATCH /* like EPOLLONESHOT: disabled, not deleted, after one event */
#else
#define EC_EV_ONESHOT EV_ONESHOT
#endif

EC_FN(int64_t, ec_poll_new, (void)) {
  int fd = kqueue();
  if (fd < 0) return fail();
  if (fcntl(fd, F_SETFD, FD_CLOEXEC) != 0) {
    int64_t r = fail();
    close(fd);
    return r;
  }
  return fd;
}

EC_FN(int64_t, ec_poll_ctl, (int32_t pfd, int32_t op, int32_t fd, int32_t interest, int64_t token)) {
  if (op < 0 || op > 2 || interest < 0 || interest > 15) return -EINVAL;
  /* one filter per direction: added when wanted, deleted (if present) otherwise. Modifying deletes
     first: EV_DISPATCH and EV_CLEAR are taken from the first EV_ADD only, on macOS at least. */
  struct kevent ch[4], res[4];
  int nc = 0;
  unsigned short add = (unsigned short)(EV_ADD | EV_ENABLE | EV_RECEIPT | (interest & 4 ? EV_CLEAR : 0) |
                                        (interest & 8 ? EC_EV_ONESHOT : 0));
  const short filt[2] = {EVFILT_READ, EVFILT_WRITE};
  for (int i = 0; i < 2; i++) {
    int want = op != 2 && (interest & (1 << i));
    if (!want || op == 1) {
      EV_SET(&ch[nc], (uintptr_t)fd, filt[i], (unsigned short)(EV_DELETE | EV_RECEIPT), 0, 0, EC_UDATA(token));
      nc++;
    }
    if (want) {
      EV_SET(&ch[nc], (uintptr_t)fd, filt[i], add, 0, 0, EC_UDATA(token));
      nc++;
    }
  }
  int n = kevent(pfd, ch, nc, res, nc, NULL);
  if (n < 0) return fail();
  for (int i = 0; i < n; i++) {
    if (!(res[i].flags & EV_ERROR) || res[i].data == 0) continue;
    /* one receipt for each change, in order */
    if ((ch[i].flags & EV_DELETE) && res[i].data == ENOENT) continue; /* a filter that wasn't there */
    return -(int64_t)res[i].data;
  }
  return 0;
}

__attribute__((noinline)) static int64_t poll_collect(int32_t pfd, int m, int64_t t) {
  out_len = 0; /* a task that parked is on another thread now: this is that thread's buffer */
  struct kevent *ev = malloc((size_t)m * sizeof *ev);
  if (!ev) return -ENOMEM;
  if (t > EC_WAIT_CHUNK_NS) t = EC_WAIT_CHUNK_NS; /* a wait may end with no events */
  struct timespec ts = {(time_t)(t < 0 ? 0 : t / 1000000000), (long)(t < 0 ? 0 : t % 1000000000)};
  int n = kevent(pfd, NULL, 0, ev, m, t < 0 ? NULL : &ts);
  if (n < 0 && errno == EINTR) {
    struct timespec zero = {0, 0};
    n = kevent(pfd, NULL, 0, ev, m, &zero); /* collect, don't wait again */
  }
  if (n < 0) {
    int64_t r = errno == EINTR ? 0 : fail();
    free(ev);
    return r;
  }
  for (int i = 0; i < n; i++) {
    uint32_t f = 0;
    int eof = (ev[i].flags & EV_EOF) != 0;
    if (ev[i].filter == EVFILT_READ) f |= eof ? 1u | 16u : 1u;
    if (ev[i].filter == EVFILT_WRITE) f |= eof ? 2u | 8u : 2u;
    if (eof && ev[i].fflags != 0) f |= 4u; /* fflags: the socket error */
    if (ev[i].flags & EV_ERROR) f |= 4u;
    event_put((uint64_t)(uintptr_t)ev[i].udata, f);
  }
  free(ev);
  return n;
}
