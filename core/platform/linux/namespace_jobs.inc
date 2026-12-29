/* Descriptors made inside another network namespace (part of eider_core.c). */

/* One descriptor made inside another network namespace. setns changes only the calling thread,
   and a task can resume on another thread, so the namespace is never changed on a thread that runs
   Eider code: a thread of its own enters the namespace, makes the descriptor and ends, and the
   caller waits for it. The descriptor belongs to the process; the namespace it was made in stays
   with it. The job is all the thread reads or writes (the buffers are per thread). */
enum { NSJOB_NETLINK, NSJOB_SOCK, NSJOB_TUN };
struct ns_job {
  int op, nsfd;
  int32_t a, b, c;
  char name[IFNAMSIZ];
  int64_t result;
};

static int64_t netlink_open(int32_t protocol) {
  int fd = socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC, protocol);
  if (fd < 0) return fail();
  struct sockaddr_nl a;
  memset(&a, 0, sizeof a);
  a.nl_family = AF_NETLINK;
  if (bind(fd, (struct sockaddr *)&a, sizeof a) < 0) {
    int64_t r = fail();
    close(fd);
    return r;
  }
  int one = 1; /* the kernel's reason for an error, as text, where it gives one; older kernels refuse the option */
  (void)setsockopt(fd, SOL_NETLINK, NETLINK_EXT_ACK, &one, sizeof one);
  return fd;
}

/* flags: 1 tap (else tun), 2 no packet information header, 4 multi-queue, 8 persistent,
   16 non-blocking, 32 virtio-net header. `name` in (may be empty or a "tap%d" pattern), the
   interface's name out. */
static int64_t tun_open(int32_t flags, char name[IFNAMSIZ]) {
  int fd;
  do fd = open("/dev/net/tun", O_RDWR | O_CLOEXEC | ((flags & 16) ? O_NONBLOCK : 0)); while (fd < 0 && errno == EINTR);
  if (fd < 0) return fail();
  struct ifreq r;
  memset(&r, 0, sizeof r);
  memcpy(r.ifr_name, name, IFNAMSIZ - 1);
  int f = (flags & 1) ? IFF_TAP : IFF_TUN;
  if (flags & 2) f |= IFF_NO_PI;
  if (flags & 4) f |= IFF_MULTI_QUEUE;
  if (flags & 32) f |= IFF_VNET_HDR;
  r.ifr_flags = (short)f;
  if (ioctl(fd, TUNSETIFF, &r) < 0 || ((flags & 8) && ioctl(fd, TUNSETPERSIST, (unsigned long)1) < 0)) {
    int64_t e = fail();
    close(fd);
    return e;
  }
  memcpy(name, r.ifr_name, IFNAMSIZ);
  name[IFNAMSIZ - 1] = 0;
  return fd;
}

static int64_t ns_job_do(struct ns_job *j) {
  if (j->op == NSJOB_NETLINK) return netlink_open(j->a);
  if (j->op == NSJOB_SOCK) return ec_sock_open(j->a, j->b, j->c);
  return tun_open(j->a, j->name);
}

static void *ns_job_thread(void *p) {
  struct ns_job *j = p;
  j->result = setns(j->nsfd, CLONE_NEWNET) < 0 ? fail() : ns_job_do(j);
  return NULL;
}

/* Run the job here (nsfd < 0), or in network namespace `nsfd` on a thread of its own. */
static int64_t ns_job_run(struct ns_job *j) {
  if (j->nsfd < 0) return ns_job_do(j);
  pthread_t th;
  sigset_t old;
  block_signals(&old); /* the thread takes none of the process's signals */
  int e = pthread_create(&th, NULL, ns_job_thread, j);
  restore_signals(&old);
  if (e != 0) return -(int64_t)e;
  pthread_join(th, NULL);
  return j->result;
}
