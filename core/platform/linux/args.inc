/* The program's arguments and its own path (part of eider_core.c; what each function answers is written there). */

/* The arguments as /proc/self/cmdline had them when the sandbox was applied (eider_sandbox.inc):
   a sandboxed program without `fs` cannot open the file later. NULL in every other program. */
static char *args_saved;
static size_t args_saved_len;
static void args_snapshot(void) {
  if (args_saved) return;
  FILE *f = fopen("/proc/self/cmdline", "rb");
  if (!f) return;
  size_t cap = 4096, len = 0, n;
  char *b = malloc(cap);
  while (b && (n = fread(b + len, 1, cap - len, f)) > 0) {
    len += n;
    if (len == cap) {
      char *nb = realloc(b, cap * 2);
      if (!nb) {
        free(b);
        b = NULL;
      }
      b = nb;
      cap *= 2;
    }
  }
  fclose(f);
  args_saved = b;
  args_saved_len = len;
}

EC_FN(int64_t, ec_args, (void)) {
  out_len = 0;
  if (args_saved) {
    out_put(args_saved, args_saved_len);
    return 0;
  }
  FILE *f = fopen("/proc/self/cmdline", "rb");
  if (!f) return fail();
  char buf[4096];
  size_t n;
  while ((n = fread(buf, 1, sizeof buf, f)) > 0) out_put(buf, n);
  fclose(f);
  return 0;
}

EC_FN(int64_t, ec_self_path, (void)) {
  out_len = 0;
  const char *p = "/proc/self/exe";
  out_put(p, strlen(p));
  return 0;
}
