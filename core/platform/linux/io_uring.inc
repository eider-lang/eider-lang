/* File operations of tasks through io_uring (part of eider_core.c; ABI.md "Async file I/O"). */

/* One ring for the process, made by the first file operation of a task. Raw system calls and
   our own copies of the kernel's structures: no liburing, and no kernel header newer than the
   C library's.

   An operation is a heap record (ur_op) whose address is the request's user_data. Its task
   submits it under UR.mu and, unless the kernel finished it during the submission, parks on a
   Parker of its own; the reaper thread waits in io_uring_enter for completions and unparks.
   The record, and every buffer the request names, is freed by the task after it has seen
   `done`, which is only set from the request's completion: nothing the kernel was given goes
   away before the kernel is done with it. A wait has no deadline and nothing cancels it, so
   there is no other way out. */
int64_t ec_sleep_ns(int64_t ns) EC_SYM(ec_sleep_ns);

#if !defined(SYS_io_uring_setup) && !defined(__alpha__)
#define SYS_io_uring_setup 425
#define SYS_io_uring_enter 426
#define SYS_io_uring_register 427
#endif

struct ur_sqe {
  uint8_t opcode, flags;
  uint16_t ioprio;
  int32_t fd;
  uint64_t off, addr;
  uint32_t len, op_flags;
  uint64_t user_data;
  uint16_t buf_index, personality;
  int32_t splice_fd_in;
  uint64_t pad[2];
};
struct ur_cqe {
  uint64_t user_data;
  int32_t res;
  uint32_t flags;
};
struct ur_params {
  uint32_t sq_entries, cq_entries, flags, sq_thread_cpu, sq_thread_idle, features, wq_fd, resv[3];
  struct {
    uint32_t head, tail, ring_mask, ring_entries, flags, dropped, array, resv1;
    uint64_t user_addr;
  } sq;
  struct {
    uint32_t head, tail, ring_mask, ring_entries, overflow, cqes, flags, resv1;
    uint64_t user_addr;
  } cq;
};
struct ur_probe {
  uint8_t last_op, ops_len;
  uint16_t resv;
  uint32_t resv2[3];
  struct {
    uint8_t op, resv;
    uint16_t flags;
    uint32_t resv2;
  } ops[64];
};
_Static_assert(sizeof(struct ur_sqe) == 64 && sizeof(struct ur_cqe) == 16 && sizeof(struct ur_params) == 120, "io_uring layouts");

typedef struct {
  int64_t parker;  /* what the task parks on; 0 until it has to (under UR.mu) */
  int32_t res;     /* the completion's result */
  int waiting;     /* counted in UR.pending (under UR.mu) */
  atomic_int done; /* set by whoever reads the completion; the task frees the record after */
} ur_op;

enum { UR_NEW = 0, UR_ON = 1, UR_UNAVAILABLE = 2, UR_OFF = 3 };
#define UR_ENTRIES 256

static struct {
  pthread_mutex_t mu;  /* the submission queue, the completion queue's head, the counts */
  pthread_cond_t cv;   /* the reaper sleeps here while nobody is parked */
  atomic_int state;
  int err;             /* why the ring is unavailable (errno) */
  int fd;
  void *sq_map, *cq_map;
  size_t sq_len, cq_len;
  uint32_t *sq_head, *sq_tail, *sq_array, sq_mask;
  uint32_t *cq_head, *cq_tail, cq_mask;
  struct ur_sqe *sqes;
  struct ur_cqe *cqes;
  uint32_t inflight, limit; /* requests the kernel has; never more than the completion queue holds */
  uint32_t pending;         /* of those, the ones whose task is parked */
  atomic_uint_fast64_t count;
} UR = {.mu = PTHREAD_MUTEX_INITIALIZER, .cv = PTHREAD_COND_INITIALIZER, .fd = -1};

/* The completions that are there, with UR.mu held: each one's record gets its result, and its
   task is unparked if it parked. */
static void ur_reap(void) {
  uint32_t head = *UR.cq_head, tail = __atomic_load_n(UR.cq_tail, __ATOMIC_ACQUIRE);
  while (head != tail) {
    const struct ur_cqe *c = &UR.cqes[head & UR.cq_mask];
    ur_op *op = (ur_op *)(uintptr_t)c->user_data;
    head++;
    op->res = c->res;
    int64_t pk = op->parker;
    if (op->waiting) UR.pending--;
    UR.inflight--;
    atomic_fetch_add_explicit(&UR.count, 1, memory_order_relaxed);
    atomic_store(&op->done, 1); /* the record is its task's from here on: not touched again */
    if (pk > 0) ec_parker_unpark(pk); /* a handle its task has closed meanwhile is refused */
  }
  __atomic_store_n(UR.cq_head, head, __ATOMIC_RELEASE);
}

/* The reaper: while some task is parked on an operation it waits in the kernel for a completion
   and hands it out. It takes no signals. */
static void *ur_reaper(void *arg) {
  (void)arg;
  for (;;) {
    pthread_mutex_lock(&UR.mu);
    while (UR.pending == 0) pthread_cond_wait(&UR.cv, &UR.mu);
    int fd = UR.fd;
    pthread_mutex_unlock(&UR.mu);
    long n = syscall(SYS_io_uring_enter, fd, 0, 1, 1 /* IORING_ENTER_GETEVENTS */, NULL, (size_t)0);
    if (n < 0 && errno != EINTR && errno != EAGAIN && errno != EBUSY) {
      struct timespec ts = {0, 1000000}; /* the ring's descriptor is gone (the program closed it): look now and then */
      nanosleep(&ts, NULL);
    }
    pthread_mutex_lock(&UR.mu);
    ur_reap();
    pthread_mutex_unlock(&UR.mu);
  }
  return NULL;
}

static void ur_unmap(void) {
  if (UR.sqes) munmap(UR.sqes, (size_t)UR_ENTRIES * sizeof(struct ur_sqe));
  if (UR.cq_map && UR.cq_map != UR.sq_map) munmap(UR.cq_map, UR.cq_len);
  if (UR.sq_map) munmap(UR.sq_map, UR.sq_len);
  if (UR.fd >= 0) close(UR.fd);
  UR.sqes = NULL;
  UR.sq_map = UR.cq_map = NULL;
  UR.fd = -1;
}

/* After fork the ring is the parent's, and so are the reaper and the tasks: the child lets go
   of it and would make its own. */
static void ur_atfork_child(void) {
  pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
  pthread_cond_t c = PTHREAD_COND_INITIALIZER;
  UR.mu = m;
  UR.cv = c;
  if (atomic_load(&UR.state) == UR_ON) {
    ur_unmap();
    UR.inflight = UR.pending = 0;
    atomic_store(&UR.count, 0);
    atomic_store(&UR.state, UR_NEW);
  }
}

/* Makes the ring, with UR.mu held: UR_ON, or why not in UR.err. EIDER_IO_URING=off (or 0)
   turns it off; a kernel without io_uring (ENOSYS), one that forbids it (EPERM: a seccomp
   filter, a container, kernel.io_uring_disabled) or one too old for the operations used here
   (before 5.6) leaves the system calls. */
static int ur_start(void) {
  static int atfork_set;
  const char *e = getenv("EIDER_IO_URING");
  if (e && (strcmp(e, "off") == 0 || strcmp(e, "0") == 0)) return UR_OFF;
  struct ur_params p;
  memset(&p, 0, sizeof p);
  UR.fd = (int)syscall(SYS_io_uring_setup, UR_ENTRIES, &p); /* close-on-exec by itself */
  if (UR.fd < 0) {
    UR.err = errno;
    return UR_UNAVAILABLE;
  }
  UR.err = ENOSYS;
  /* the features and operations of Linux 5.6: completions are never dropped (2), and the probe
     says that read, write and fsync are there */
  struct ur_probe pr;
  memset(&pr, 0, sizeof pr);
  if (!(p.features & 2) || syscall(SYS_io_uring_register, UR.fd, 8 /* IORING_REGISTER_PROBE */, &pr, 64) != 0) goto no;
  static const uint8_t need[] = {UR_FSYNC, UR_READ, UR_WRITE};
  for (size_t i = 0; i < sizeof need; i++)
    if (need[i] > pr.last_op || !(pr.ops[need[i]].flags & 1)) goto no;
  UR.sq_len = p.sq.array + p.sq_entries * sizeof(uint32_t);
  UR.cq_len = p.cq.cqes + p.cq_entries * sizeof(struct ur_cqe);
  if (p.features & 1) { /* IORING_FEAT_SINGLE_MMAP: both rings in one mapping */
    if (UR.cq_len > UR.sq_len) UR.sq_len = UR.cq_len;
    UR.cq_len = UR.sq_len;
  }
  UR.sq_map = mmap(NULL, UR.sq_len, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_POPULATE, UR.fd, 0);
  if (UR.sq_map == MAP_FAILED) {
    UR.sq_map = NULL;
    UR.err = errno;
    goto no;
  }
  UR.cq_map = (p.features & 1) ? UR.sq_map : mmap(NULL, UR.cq_len, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_POPULATE, UR.fd, 0x8000000);
  void *sq = mmap(NULL, (size_t)UR_ENTRIES * sizeof(struct ur_sqe), PROT_READ | PROT_WRITE, MAP_SHARED | MAP_POPULATE, UR.fd, 0x10000000);
  if (UR.cq_map == MAP_FAILED || sq == MAP_FAILED || p.sq_entries != UR_ENTRIES) {
    UR.err = errno ? errno : ENOMEM;
    if (UR.cq_map == MAP_FAILED) UR.cq_map = NULL;
    if (sq != MAP_FAILED) munmap(sq, (size_t)UR_ENTRIES * sizeof(struct ur_sqe));
    goto no;
  }
  UR.sqes = sq;
  unsigned char *s = UR.sq_map, *c = UR.cq_map;
  UR.sq_head = (uint32_t *)(void *)(s + p.sq.head);
  UR.sq_tail = (uint32_t *)(void *)(s + p.sq.tail);
  UR.sq_array = (uint32_t *)(void *)(s + p.sq.array);
  UR.sq_mask = *(uint32_t *)(void *)(s + p.sq.ring_mask);
  UR.cq_head = (uint32_t *)(void *)(c + p.cq.head);
  UR.cq_tail = (uint32_t *)(void *)(c + p.cq.tail);
  UR.cq_mask = *(uint32_t *)(void *)(c + p.cq.ring_mask);
  UR.cqes = (struct ur_cqe *)(void *)(c + p.cq.cqes);
  UR.limit = p.cq_entries; /* every request in flight has a place for its completion */
  UR.inflight = UR.pending = 0;
  {
    pthread_t th;
    pthread_attr_t at;
    sigset_t old;
    pthread_attr_init(&at);
    pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    block_signals(&old);
    int pe = pthread_create(&th, &at, ur_reaper, NULL);
    restore_signals(&old);
    pthread_attr_destroy(&at);
    if (pe != 0) {
      UR.err = pe;
      goto no;
    }
  }
  if (!atfork_set) {
    atfork_set = 1;
    pthread_atfork(NULL, NULL, ur_atfork_child);
  }
  return UR_ON;
no:
  ur_unmap();
  return UR_UNAVAILABLE;
}

static int ur_state(void) {
  int st = atomic_load(&UR.state);
  if (st != UR_NEW) return st;
  pthread_mutex_lock(&UR.mu);
  st = atomic_load(&UR.state);
  if (st == UR_NEW) {
    st = ur_start();
    atomic_store(&UR.state, st);
  }
  pthread_mutex_unlock(&UR.mu);
  return st;
}

/* Whether the caller is a task whose file operations go through the ring. */
static int ur_on(void) {
  const ec_block_ops *blk = atomic_load(&ec_block_hook);
  if (!blk || !blk->in_task || !blk->in_task()) return 0;
  return ur_state() == UR_ON;
}

/* One operation through the ring (only after ur_on): the calling task parks until the kernel
   has finished it. The system call's result, or UR_NONE: the ring did not take it (it has as
   many requests as it has room for completions, or the kernel refused the submission), or the
   kernel gave it back without doing it (-EAGAIN: a descriptor that does not wait; -ECANCELED). */
EC_NOINLINE static int64_t ur_run(int opcode, int fd, uint64_t off, const void *addr, uint32_t len, uint32_t op_flags) {
  for (;;) {
    ur_op *op = calloc(1, sizeof *op);
    if (!op) return UR_NONE;
    pthread_mutex_lock(&UR.mu);
    if (atomic_load(&UR.state) != UR_ON || UR.inflight >= UR.limit) {
      pthread_mutex_unlock(&UR.mu);
      free(op);
      return UR_NONE;
    }
    uint32_t tail = *UR.sq_tail, at = tail & UR.sq_mask;
    struct ur_sqe *q = &UR.sqes[at];
    memset(q, 0, sizeof *q);
    q->opcode = (uint8_t)opcode;
    q->fd = fd;
    q->off = off;
    q->addr = (uint64_t)(uintptr_t)addr;
    q->len = len;
    q->op_flags = op_flags;
    q->user_data = (uint64_t)(uintptr_t)op;
    UR.sq_array[at] = at;
    __atomic_store_n(UR.sq_tail, tail + 1, __ATOMIC_RELEASE);
    long n = syscall(SYS_io_uring_enter, UR.fd, 1, 0, 0, NULL, (size_t)0);
    /* whatever the call answered, the queue's head says whether the kernel took the request */
    if (n != 1 && __atomic_load_n(UR.sq_head, __ATOMIC_ACQUIRE) != tail + 1) {
      __atomic_store_n(UR.sq_tail, tail, __ATOMIC_RELEASE); /* it did not: take the entry back */
      pthread_mutex_unlock(&UR.mu);
      free(op);
      return UR_NONE;
    }
    UR.inflight++;
    ur_reap(); /* data that was in memory is there already: no park, and the reaper is not needed */
    int64_t pk = 0;
    if (!atomic_load(&op->done)) {
      pk = ec_parker_new();
      if (pk > 0) {
        op->parker = pk;
        op->waiting = 1;
        UR.pending++;
        pthread_cond_signal(&UR.cv);
      }
    }
    pthread_mutex_unlock(&UR.mu);
    while (!atomic_load(&op->done)) {
      if (pk > 0 && pk_wait(-1, 0, -1, 0, pk, -1) >= 0) continue;
      /* no parker to be had: look for the completion now and then */
      ec_sleep_ns(200000);
      pthread_mutex_lock(&UR.mu);
      ur_reap();
      pthread_mutex_unlock(&UR.mu);
    }
    if (pk > 0) ec_parker_close(pk);
    int64_t res = op->res;
    free(op);
    if (res == -EINTR) continue; /* as the system call is retried */
    if (res == -EAGAIN || res == -ECANCELED) return UR_NONE;
    return res;
  }
}
