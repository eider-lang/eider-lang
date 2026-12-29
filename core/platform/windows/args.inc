/* The program's arguments and its own path (part of eider_core.c; what each function answers is written there). */

EC_FN(int64_t, ec_args, (void)) {
  out_len = 0;
  int n = 0;
  wchar_t **v = CommandLineToArgvW(GetCommandLineW(), &n);
  if (!v) return -ENOMEM;
  /* the program's name as its full path: what was typed may be without `.exe`, or found on PATH */
  static wchar_t self[32768];
  DWORD sl = GetModuleFileNameW(NULL, self, 32768);
  for (int i = 0; i < n; i++) {
    char *a = i == 0 && sl > 0 && sl < 32768 ? w32_path_out(self) : w32_utf8(v[i]);
    if (a) out_put(a, strlen(a) + 1);
    free(a);
  }
  LocalFree(v);
  return 0;
}

EC_FN(int64_t, ec_self_path, (void)) {
  out_len = 0;
  static wchar_t self[32768];
  DWORD n = GetModuleFileNameW(NULL, self, 32768);
  char *p = n > 0 && n < 32768 ? w32_path_out(self) : NULL;
  if (!p) return -ENAMETOOLONG;
  out_put(p, strlen(p));
  free(p);
  return 0;
}
