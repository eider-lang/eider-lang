/* Namespaces, and the kernel's numbers for TUN/TAP and netlink (part of eider_core.c). */

#include <net/if.h>
#include <sys/ioctl.h>
/* The kernel's headers when the C library's directory has them; a musl sysroot often has not, so the
   few numbers and the one record used here are also written out: they are kernel ABI and the same on
   every architecture Eider builds for (EI_NO_LINUX_HEADERS forces this branch, for the test). */
#if !defined(EI_NO_LINUX_HEADERS) && defined(__has_include) && __has_include(<linux/if_tun.h>) && __has_include(<linux/netlink.h>)
#include <linux/if_tun.h>
#include <linux/netlink.h>
#else
#if !defined(IFF_TUN)
#define IFF_TUN 0x0001
#define IFF_TAP 0x0002
#endif
#define IFF_MULTI_QUEUE 0x0100
#define IFF_NO_PI 0x1000
#define IFF_VNET_HDR 0x4000
#define TUNSETIFF _IOW('T', 202, int)
#define TUNSETPERSIST _IOW('T', 203, int)
#define NETLINK_EXT_ACK 11
struct sockaddr_nl {
  sa_family_t nl_family;
  unsigned short nl_pad;
  uint32_t nl_pid;
  uint32_t nl_groups;
};
#endif
#if !defined(CLONE_NEWCGROUP)
#define CLONE_NEWCGROUP 0x02000000 /* Linux 4.6; the number is the kernel's on every architecture */
#endif
#if !defined(SOL_NETLINK)
#define SOL_NETLINK 270
#endif
#if !defined(NETLINK_EXT_ACK)
#define NETLINK_EXT_ACK 11 /* Linux 4.12 */
#endif
#define EC_LINUX_SETUP 1

static int ns_clone_flags(int32_t kinds) {
  int f = 0;
  if (kinds & 1) f |= CLONE_NEWUSER;
  if (kinds & 2) f |= CLONE_NEWNET;
  if (kinds & 4) f |= CLONE_NEWNS;
  if (kinds & 8) f |= CLONE_NEWPID;
  if (kinds & 16) f |= CLONE_NEWUTS;
  if (kinds & 32) f |= CLONE_NEWIPC;
  if (kinds & 64) f |= CLONE_NEWCGROUP;
  return f;
}

/* One write(2) of `text` to the file at `path` (a /proc id-map file takes its whole content in one
   write). Async-signal-safe: used between fork and exec. 0, or -1 with errno. */
static int write_once(const char *path, const char *text, size_t n) {
  int fd;
  do fd = open(path, O_WRONLY | O_CLOEXEC); while (fd < 0 && errno == EINTR);
  if (fd < 0) return -1;
  ssize_t w;
  do w = write(fd, text, n); while (w < 0 && errno == EINTR);
  int e = errno;
  close(fd);
  if (w < 0) {
    errno = e;
    return -1;
  }
  if ((size_t)w != n) {
    errno = EIO;
    return -1;
  }
  return 0;
}

/* In a process that has just entered a new user namespace: map one user id and one group id
   (`umap`, `gmap`: "<inside> <outside> 1"), after denying setgroups, which an unprivileged
   process must do before it may write gid_map (a kernel before 3.19 has no such file). */
static int ns_map_self(const char *umap, const char *gmap) {
  if (write_once("/proc/self/setgroups", "deny", 4) < 0 && errno != ENOENT) return -1;
  if (write_once("/proc/self/uid_map", umap, strlen(umap)) < 0) return -1;
  return write_once("/proc/self/gid_map", gmap, strlen(gmap));
}
