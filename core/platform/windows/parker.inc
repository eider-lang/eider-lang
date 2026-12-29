/* How a thread that waits for a parker alone waits (part of eider_core.c). */

/* A thread that waits for a parker alone waits on an event of its own, together with a timer of high
   resolution (a condition variable's time-out has the 15 ms of the system's tick). The event outlives
   every wait, so a late SetEvent only makes one more round of a loop that looks at `woken`. */
#define PK_COND 1
typedef struct {
  HANDLE ev;
  atomic_int woken;
} pk_cond;

static void pk_wake_cond(void *w) {
  pk_cond *k = w;
  HANDLE ev = k->ev;
  atomic_store(&k->woken, 1);
  SetEvent(ev);
}

static int64_t pk_wait_cond(int64_t h, int64_t timeout_ns) {
  pk_cond k;
  k.ev = w32_thread_event();
  if (!k.ev) return fail();
  atomic_init(&k.woken, 0);
  int64_t got = ec_pk_attach(h, &k, pk_wake_cond);
  if (got == 0) {
    int64_t end = wait_end(timeout_ns);
    while (!atomic_load(&k.woken))
      if (!w32_wait_event(k.ev, timeout_ns < 0 ? -1 : end)) break;
    got = ec_pk_detach(h, 1);
  }
  if (got < 0) return got;
  return got ? PK_FLAG : 0;
}
