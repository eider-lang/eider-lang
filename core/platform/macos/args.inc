/* The program's arguments and its own path (part of eider_core.c; what each function answers is written there). */

EC_FN(int64_t, ec_args, (void)) {
  out_len = 0;
  int n = *_NSGetArgc();
  char **v = *_NSGetArgv();
  for (int i = 0; i < n; i++) out_put(v[i], strlen(v[i]) + 1);
  return 0;
}

EC_FN(int64_t, ec_self_path, (void)) {
  out_len = 0;
  char p[4 * PATH_MAX];
  uint32_t n = sizeof p;
  if (_NSGetExecutablePath(p, &n) != 0) return -ENAMETOOLONG;
  out_put(p, strlen(p));
  return 0;
}
