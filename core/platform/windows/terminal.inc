/* Raw mode (part of eider_core.c; ABI.md "Terminals"): not on Windows yet. */

EC_FN(int64_t, ec_term_raw, (int32_t fd, int64_t id)) {
  (void)fd;
  (void)id;
  in_len = 0;
  out_len = 0;
  return -ENOSYS;
}
EC_FN(void, ec_term_end, (int64_t id)) { (void)id; }
EC_FN(int64_t, ec_term_suspend, (void)) { return -ENOSYS; }
EC_FN(void, ec_term_restore, (void)) {}
