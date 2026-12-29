/* ec_signal_set and ec_signal_mask (part of eider_core.c; ABI.md "Signals"). */

/* how: 0 default action, 1 ignore, 2 deliver to the signal pipe (ABI.md "Windows"). */
EC_FN(int64_t, ec_signal_set, (int32_t sig, int32_t how)) {
  int n = sig_native(sig);
  if (n <= 0 || how < 0 || how > 2) return -EINVAL;
  if (how == 2) {
    int64_t p = ec_signal_fd();
    if (p < 0) return p;
    w32_sig_put = put_signal;
  }
  return w32_signal(n, how) == 0 ? 0 : fail();
}

/* Hold sig back (block != 0) or let it come: for the whole process, there is no mask per thread. */
EC_FN(int64_t, ec_signal_mask, (int32_t sig, int32_t block)) {
  int n = sig_native(sig);
  if (n <= 0) return -EINVAL;
  w32_sigmask(n, block != 0);
  return 0;
}
