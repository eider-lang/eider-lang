/* How a thread that waits for a parker alone waits (part of eider_core.c). */

/* A thread that waits for a parker alone waits on a condition variable: it needs no descriptor, so a
   process that has none left can still wait (#302). The record is on the waiter's stack: the wake
   runs with the parker's stripe locked, and ec_pk_detach takes that lock, so none is running once
   detach has returned. (macOS has no condition variable on the monotonic clock: the pipe below.) */
#define PK_COND 1
typedef struct {
  pthread_mutex_t mu;
  pthread_cond_t cv;
  int woken;
} pk_cond;

static void pk_wake_cond(void *w) {
  pk_cond *k = w;
  pthread_mutex_lock(&k->mu);
  k->woken = 1;
  pthread_cond_signal(&k->cv);
  pthread_mutex_unlock(&k->mu);
}

static int64_t pk_wait_cond(int64_t h, int64_t timeout_ns) {
  pk_cond k;
  pthread_condattr_t a;
  int e = pthread_condattr_init(&a);
  if (e) return -(int64_t)e;
  e = pthread_condattr_setclock(&a, CLOCK_MONOTONIC);
  if (!e) e = pthread_cond_init(&k.cv, &a);
  pthread_condattr_destroy(&a);
  if (e) return -(int64_t)e;
  e = pthread_mutex_init(&k.mu, NULL);
  if (e) {
    pthread_cond_destroy(&k.cv);
    return -(int64_t)e;
  }
  k.woken = 0;
  int64_t got = ec_pk_attach(h, &k, pk_wake_cond);
  if (got == 0) {
    int64_t end = wait_end(timeout_ns);
    struct timespec ts;
    ts.tv_sec = (time_t)(end / 1000000000);
    ts.tv_nsec = (long)(end % 1000000000);
    pthread_mutex_lock(&k.mu);
    while (!k.woken) {
      if (timeout_ns < 0) pthread_cond_wait(&k.cv, &k.mu);
      else if (pthread_cond_timedwait(&k.cv, &k.mu, &ts) == ETIMEDOUT) break;
    }
    pthread_mutex_unlock(&k.mu);
    got = ec_pk_detach(h, 1);
  }
  pthread_mutex_destroy(&k.mu);
  pthread_cond_destroy(&k.cv);
  if (got < 0) return got;
  return got ? PK_FLAG : 0;
}
