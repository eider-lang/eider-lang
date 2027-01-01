/* The stacks and threads of the runtime (part of eider_rt.c). */

// ---- thread stacks on Windows (core/RUNTIME.md "Stack overflow"). The system gives every thread a
// stack with a guard and raises an exception when it is used up; the handler below reports that
// and ends the process. It runs on what SetThreadStackGuarantee keeps back of the same stack.
// The thread is the C library's (_beginthreadex), because pthread_create commits the whole stack
// instead of reserving it; ei_thread.th holds its handle.

/* (on a thread of its own: stdout may be locked by a thread that will not let go of it) */
static DWORD WINAPI w32_flush(void *p) {
  (void)p;
  fflush(stdout);
  return 0;
}

/* (no ASan checks in it: ASan maps its shadow memory from a fault handler of its own, which has to
   see such a fault first) */
__attribute__((no_sanitize("address"))) static LONG CALLBACK w32_on_fault(EXCEPTION_POINTERS *x) {
  if (x->ExceptionRecord->ExceptionCode != EXCEPTION_STACK_OVERFLOW) return EXCEPTION_CONTINUE_SEARCH;
  HANDLE fl = CreateThread(NULL, 0, w32_flush, NULL, 0, NULL);
  if (fl) WaitForSingleObject(fl, 1000);
  const char *file = atomic_load(&trap_file);
  const char *part[3] = {"eider: runtime error: stack overflow (", file ? file : "", ")\n"};
  HANDLE e = GetStdHandle(STD_ERROR_HANDLE);
  for (int i = 0; i < 3; i++) {
    DWORD n = 0;
    while (part[i][n]) n++;
    WriteFile(e, part[i], n, &n, NULL);
  }
  if (ec_term_restore) ec_term_restore();
  TerminateProcess(GetCurrentProcess(), 101);
  return EXCEPTION_CONTINUE_SEARCH;
}
static pthread_once_t fault_once = PTHREAD_ONCE_INIT;
static void fault_handlers_install(void) { AddVectoredExceptionHandler(0, w32_on_fault); }

static unsigned __stdcall w32_thread_main(void *p) {
  ei_thread *t = p;
  ULONG keep = 64 << 10;
  SetThreadStackGuarantee(&keep);
#ifdef EI_RT_PROFILE
  prof_thread_begin();
#endif
  if (t->until) ei_until_set(t->until); /* (0: a thread of the runtime's own) */
  t->run(t->arg);
#ifdef EI_RT_PROFILE
  prof_thread_end();
#endif
  return 0;
}

/* Starts t with a stack of `want` bytes (address space until touched); false with errno if refused. */
static bool w32_thread_start(ei_thread *t, size_t want) {
  pthread_once(&fault_once, fault_handlers_install);
  if (want > (size_t)0xffff0000u) want = (size_t)0xffff0000u;
  uintptr_t h = _beginthreadex(NULL, (unsigned)want, w32_thread_main, t, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
  t->th = (pthread_t)h;
  return h != 0;
}
static int w32_thread_join(ei_thread *t) {
  HANDLE h = (HANDLE)(uintptr_t)t->th;
  if (WaitForSingleObject(h, INFINITE) != WAIT_OBJECT_0) return EINVAL;
  CloseHandle(h);
  return 0;
}
