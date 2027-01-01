/* The machine's network interfaces (ABI.md "Interfaces"), from getifaddrs. */

#include <ifaddrs.h>
#include <net/if.h>
#if defined(__linux__)
#include <netpacket/packet.h>
#else
#include <net/if_dl.h>
#endif

/* The leading one bits of a netmask. On macOS and the BSDs its structure ends early, with the last byte that is not zero. */
static int net_prefix(const struct sockaddr *m, int family) {
  if (!m) return family == AF_INET ? 32 : 128;
  size_t at = family == AF_INET ? offsetof(struct sockaddr_in, sin_addr) : offsetof(struct sockaddr_in6, sin6_addr);
  size_t end = at + (family == AF_INET ? 4 : 16);
#if !defined(__linux__)
  if (end > m->sa_len) end = m->sa_len;
#endif
  const unsigned char *b = (const unsigned char *)m;
  int n = 0;
  for (; at < end; at++) {
    for (int k = 7; k >= 0; k--) {
      if (!((b[at] >> k) & 1)) return n;
      n++;
    }
  }
  return n;
}

static int64_t net_interfaces(void) {
  struct ifaddrs *all = NULL;
  if (getifaddrs(&all) != 0) return fail();
  int64_t count = 0;
  for (struct ifaddrs *a = all; a; a = a->ifa_next) {
    int seen = 0;
    for (struct ifaddrs *b = all; b != a && !seen; b = b->ifa_next) seen = strcmp(a->ifa_name, b->ifa_name) == 0;
    if (seen) continue;
    unsigned char mac[32];
    size_t maclen = 0;
    uint32_t addrs = 0;
    for (struct ifaddrs *b = a; b; b = b->ifa_next) {
      if (!b->ifa_addr || strcmp(a->ifa_name, b->ifa_name) != 0) continue;
      int f = b->ifa_addr->sa_family;
      if (f == AF_INET || f == AF_INET6) addrs++;
#if defined(__linux__)
      if (f == AF_PACKET) {
        const struct sockaddr_ll *l = (const struct sockaddr_ll *)b->ifa_addr;
        if (l->sll_halen <= sizeof l->sll_addr) memcpy(mac, l->sll_addr, maclen = l->sll_halen);
      }
#else
      if (f == AF_LINK) {
        const struct sockaddr_dl *l = (const struct sockaddr_dl *)b->ifa_addr;
        if (l->sdl_alen <= sizeof mac) memcpy(mac, LLADDR(l), maclen = l->sdl_alen);
      }
#endif
    }
    if_put(if_nametoindex(a->ifa_name), (a->ifa_flags & IFF_UP) && (a->ifa_flags & IFF_RUNNING), (a->ifa_flags & IFF_LOOPBACK) != 0, a->ifa_name, mac, maclen, addrs);
    for (struct ifaddrs *b = a; b; b = b->ifa_next) {
      if (!b->ifa_addr || strcmp(a->ifa_name, b->ifa_name) != 0) continue;
      int f = b->ifa_addr->sa_family;
      if (f != AF_INET && f != AF_INET6) continue;
      struct sockaddr_storage ss;
      socklen_t n = f == AF_INET ? sizeof(struct sockaddr_in) : sizeof(struct sockaddr_in6);
      memset(&ss, 0, sizeof ss);
      memcpy(&ss, b->ifa_addr, n);
#if !defined(__linux__)
      /* (these systems keep the interface of a link-local address inside the address) */
      struct sockaddr_in6 *s6 = (struct sockaddr_in6 *)&ss;
      if (f == AF_INET6 && IN6_IS_ADDR_LINKLOCAL(&s6->sin6_addr) && (s6->sin6_addr.s6_addr[2] | s6->sin6_addr.s6_addr[3])) {
        if (!s6->sin6_scope_id) s6->sin6_scope_id = (uint32_t)(s6->sin6_addr.s6_addr[2] << 8 | s6->sin6_addr.s6_addr[3]);
        s6->sin6_addr.s6_addr[2] = s6->sin6_addr.s6_addr[3] = 0;
      }
#endif
      if_put_addr(&ss, n, net_prefix(b->ifa_netmask, f));
    }
    count++;
  }
  freeifaddrs(all);
  return count;
}
