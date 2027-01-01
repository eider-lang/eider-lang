/* The machine's network interfaces (ABI.md "Interfaces"), from GetAdaptersAddresses. */

static int64_t net_interfaces(void) {
  const ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
  IP_ADAPTER_ADDRESSES *all = NULL;
  ULONG size = 16384, e = ERROR_BUFFER_OVERFLOW;
  /* (the list can grow between two calls) */
  for (int i = 0; i < 8 && e == ERROR_BUFFER_OVERFLOW; i++) {
    free(all);
    if (!(all = malloc(size))) return -ENOMEM;
    e = GetAdaptersAddresses(AF_UNSPEC, flags, NULL, all, &size);
  }
  if (e != NO_ERROR) {
    free(all);
    return e == ERROR_NO_DATA ? 0 : -(int64_t)w32_errno_of(e);
  }
  int64_t count = 0;
  for (IP_ADAPTER_ADDRESSES *a = all; a; a = a->Next) {
    char name[256];
    int n = WideCharToMultiByte(CP_UTF8, 0, a->FriendlyName, -1, name, sizeof name, NULL, NULL);
    if (n <= 0) name[0] = 0;
    uint32_t addrs = 0;
    for (IP_ADAPTER_UNICAST_ADDRESS *u = a->FirstUnicastAddress; u; u = u->Next) addrs++;
    if_put(a->IfIndex ? a->IfIndex : a->Ipv6IfIndex, a->OperStatus == IfOperStatusUp, a->IfType == IF_TYPE_SOFTWARE_LOOPBACK, name, a->PhysicalAddress,
           a->PhysicalAddressLength, addrs);
    for (IP_ADAPTER_UNICAST_ADDRESS *u = a->FirstUnicastAddress; u; u = u->Next) {
      struct sockaddr_storage ss;
      memset(&ss, 0, sizeof ss);
      size_t len = (size_t)u->Address.iSockaddrLength;
      memcpy(&ss, u->Address.lpSockaddr, len < sizeof ss ? len : sizeof ss);
      if_put_addr(&ss, (socklen_t)len, u->OnLinkPrefixLength);
    }
    count++;
  }
  free(all);
  return count;
}
