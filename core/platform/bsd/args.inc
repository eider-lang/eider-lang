/* The program's arguments and its own path (part of eider_core.c; what each function answers is written there). */

/* The BSDs pass (argc, argv, envp) to init_array functions (GNU C extension). */
static int saved_argc;
static char **saved_argv;
__attribute__((constructor)) static void save_args(int argc, char **argv) {
  saved_argc = argc;
  saved_argv = argv;
}

EC_FN(int64_t, ec_args, (void)) {
  out_len = 0;
  if (!saved_argv) return -ENOSYS;
  for (int i = 0; i < saved_argc; i++) out_put(saved_argv[i], strlen(saved_argv[i]) + 1);
  return 0;
}

EC_FN(int64_t, ec_self_path, (void)) {
  out_len = 0;
  const char *p = "/proc/self/exe";
  out_put(p, strlen(p));
  return 0;
}
