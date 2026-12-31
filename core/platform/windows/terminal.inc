/* Terminals on Windows (part of eider_core.c; ABI.md "Terminals"): the console, and pseudo-consoles (ConPTY) for programs of ours. */

/* A handle of the console itself: the standard ones may be a file or a pipe. */
static HANDLE con_open(const wchar_t *name) {
  return CreateFileW(name, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
}

EC_FN(int64_t, ec_term_size, (int32_t fd)) {
  w32_file *f = w32_get(fd);
  if (!f) return fail();
  int64_t r = -ENOTTY;
  DWORD m;
  if (f->pty) {
    AcquireSRWLockShared(&f->pty->mu);
    r = (int64_t)f->pty->size.Y << 16 | f->pty->size.X;
    ReleaseSRWLockShared(&f->pty->mu);
  } else if (f->kind == K_CHAR && GetConsoleMode(f->h, &m)) {
    CONSOLE_SCREEN_BUFFER_INFO i;
    HANDLE o = con_open(L"CONOUT$");
    if (GetConsoleScreenBufferInfo(o, &i)) r = (int64_t)(i.srWindow.Bottom - i.srWindow.Top + 1) << 16 | (i.srWindow.Right - i.srWindow.Left + 1);
    else { w32_err(); r = fail(); }
    if (o != INVALID_HANDLE_VALUE) CloseHandle(o);
  }
  w32_unref(f);
  return r;
}

EC_FN(int64_t, ec_term_resize, (int32_t fd, int32_t rows, int32_t cols)) {
  if (rows < 1 || rows > 32767 || cols < 1 || cols > 32767) return -EINVAL;
  w32_file *f = w32_get(fd);
  if (!f) return fail();
  int64_t r = -ENOTTY;
  if (f->pty) {
    COORD c = {(SHORT)cols, (SHORT)rows};
    AcquireSRWLockExclusive(&f->pty->mu);
    r = f->pty->closed || FAILED(ResizePseudoConsole(f->pty->pc, c)) ? -EIO : 0;
    if (!r) f->pty->size = c;
    ReleaseSRWLockExclusive(&f->pty->mu);
  }
  w32_unref(f);
  return r;
}

EC_FN(int64_t, ec_pty_open, (int32_t rows, int32_t cols)) {
  out_len = 0;
  if (rows < 1 || rows > 32767 || cols < 1 || cols > 32767) return -EINVAL;
  int fds[2];
  if (w32_pty_open(rows, cols, fds) != 0) return fail();
  out_u32((uint32_t)fds[0]);
  out_u32((uint32_t)fds[1]);
  return 0;
}

/* ---- key by key. A console can't be waited for together with other descriptors, so a thread reads its events, and leaves what was
   typed in one pipe and the news of another size in a second one. */

#define TERM_UNDO 256
static struct {
  atomic_int on;
  HANDLE in, out, stop, thread; /* the console, and what ends the thread */
  DWORD was_in, was_out;
  int keys[2], size[2];         /* pipes: the read end, the write end */
  unsigned char undo[TERM_UNDO];
  size_t nundo;
  int64_t id, ids;
} term = {.keys = {-1, -1}, .size = {-1, -1}};
static pthread_mutex_t term_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_once_t term_once = PTHREAD_ONCE_INIT;

EC_FN(void, ec_term_restore, (void)) {
  int one = 1;
  DWORD n;
  if (!atomic_compare_exchange_strong(&term.on, &one, 0)) return;
  if (term.nundo) WriteFile(term.out, term.undo, (DWORD)term.nundo, &n, NULL);
  SetConsoleMode(term.in, term.was_in);
  SetConsoleMode(term.out, term.was_out);
}

static void term_at_exit(void) {
  if (!atomic_load(&term.on)) return;
  fflush(stdout);
  ec_term_restore();
}
static void term_guard(void) {
  atexit(term_at_exit);
  pthread_once(&w32_sig_once, w32_sig_start); /* w32_console and w32_die put the terminal back */
}

/* All of b, unless we are to stop: nobody may be reading. */
static void term_put(const unsigned char *b, size_t n) {
  while (n > 0) {
    ssize_t k = write(term.keys[1], b, n);
    if (k > 0) {
      b += k;
      n -= (size_t)k;
    } else if (errno != EAGAIN || WaitForSingleObject(term.stop, 10) == WAIT_OBJECT_0) {
      return;
    }
  }
}

/* The UTF-8 of what the key event types, into b (at most 4 bytes); `high`: the first half of a character that comes in two. */
static size_t term_key(const KEY_EVENT_RECORD *k, wchar_t *high, char *b) {
  wchar_t w[2] = {k->uChar.UnicodeChar, 0};
  int n = 1;
  /* (Alt with numbers gives its character when Alt goes up) */
  if (!k->bKeyDown && !(k->wVirtualKeyCode == VK_MENU && w[0])) return 0;
  if (!w[0]) {
    /* most keys without a character are Shift and the like; Ctrl-Space is byte 0 */
    if (k->wVirtualKeyCode != VK_SPACE || !(k->dwControlKeyState & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED))) return 0;
    b[0] = 0;
    return 1;
  }
  if (w[0] >= 0xD800 && w[0] < 0xDC00) {
    *high = w[0];
    return 0;
  }
  if (w[0] >= 0xDC00 && w[0] < 0xE000) {
    if (!*high) return 0;
    w[1] = w[0];
    w[0] = *high;
    n = 2;
  }
  *high = 0;
  int r = WideCharToMultiByte(CP_UTF8, 0, w, n, b, 4, NULL, NULL);
  return r > 0 ? (size_t)r : 0;
}

static DWORD WINAPI term_reader(void *unused) {
  (void)unused;
  HANDLE h[2] = {term.stop, term.in};
  wchar_t high = 0;
  while (WaitForMultipleObjects(2, h, FALSE, INFINITE) == WAIT_OBJECT_0 + 1) {
    INPUT_RECORD r[64];
    DWORD n = 0;
    unsigned char b[512];
    size_t at = 0;
    if (!ReadConsoleInputW(term.in, r, 64, &n)) break;
    for (DWORD i = 0; i < n; i++) {
      if (r[i].EventType == WINDOW_BUFFER_SIZE_EVENT) (void)!write(term.size[1], "", 1);
      if (r[i].EventType != KEY_EVENT) continue;
      char c[4];
      size_t k = term_key(&r[i].Event.KeyEvent, &high, c);
      for (int j = r[i].Event.KeyEvent.wRepeatCount; k && j > 0; j--) {
        if (at + k > sizeof b) {
          term_put(b, at);
          at = 0;
        }
        memcpy(b + at, c, k);
        at += k;
      }
    }
    term_put(b, at);
  }
  /* the console is gone: the end of the input */
  if (WaitForSingleObject(term.stop, 0) != WAIT_OBJECT_0) close_fd(&term.keys[1]);
  return 0;
}

static int64_t term_pipe(int p[2]) {
  if (p[0] >= 0 && p[1] >= 0) return 0;
  close_fd(&p[0]);
  close_fd(&p[1]);
  if (cloexec_pipe(p) != 0) return fail();
  return set_cloexec_nonblock(p[0], 1) == 0 && set_cloexec_nonblock(p[1], 1) == 0 ? 0 : fail();
}

EC_FN(int64_t, ec_term_raw, (int32_t fd, int64_t id)) {
  size_t n = in_len;
  in_len = 0;
  out_len = 0;
  if (n > TERM_UNDO || id < 0) return -EINVAL;
  int64_t r = ec_term_size(fd);
  if (r < 0) return r;
  /* our end of a pseudo-console is no console: its program's mode is that program's */
  w32_file *f = w32_get(fd);
  if (!f) return fail();
  int pty = f->pty != NULL;
  w32_unref(f);
  if (pty) return -ENOTTY;
  pthread_mutex_lock(&term_mu);
  pthread_once(&term_once, term_guard);
  if (term.id && (id != term.id || term.thread)) {
    r = -EBUSY;
  } else if ((r = term_pipe(term.keys)) == 0 && (r = term_pipe(term.size)) == 0) {
    if (!term.stop) {
      term.in = con_open(L"CONIN$");
      term.out = con_open(L"CONOUT$");
      term.stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    }
    ResetEvent(term.stop);
    if (!GetConsoleMode(term.in, &term.was_in) || !GetConsoleMode(term.out, &term.was_out)) {
      w32_err();
      r = fail();
    } else {
      if (n) memcpy(term.undo, in_p, n);
      term.nundo = n;
      DWORD in = (term.was_in & ~(DWORD)(ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT | ENABLE_PROCESSED_INPUT)) | ENABLE_WINDOW_INPUT | ENABLE_VIRTUAL_TERMINAL_INPUT;
      DWORD out = term.was_out | ENABLE_PROCESSED_OUTPUT | ENABLE_VIRTUAL_TERMINAL_PROCESSING;
      atomic_store(&term.on, 1);
      if (!SetConsoleMode(term.in, in) || !SetConsoleMode(term.out, out) || !(term.thread = CreateThread(NULL, 65536, term_reader, NULL, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL))) {
        w32_err();
        r = fail();
        term.nundo = 0;
        ec_term_restore();
      } else {
        r = term.id = id ? id : ++term.ids;
        out_u32((uint32_t)term.keys[0]);
        out_u32((uint32_t)term.size[0]);
      }
    }
  }
  pthread_mutex_unlock(&term_mu);
  return r;
}

/* (a pipe that never waits) */
EC_FN(int64_t, ec_term_read, (int32_t fd, int64_t max)) { return ec_read_fd(fd, max); }

EC_FN(void, ec_term_pause, (int64_t id)) {
  pthread_mutex_lock(&term_mu);
  if (term.id == id && term.thread) {
    SetEvent(term.stop);
    WaitForSingleObject(term.thread, INFINITE);
    CloseHandle(term.thread);
    term.thread = NULL;
    fflush(stdout);
    ec_term_restore();
  }
  pthread_mutex_unlock(&term_mu);
}

EC_FN(void, ec_term_end, (int64_t id)) {
  ec_term_pause(id);
  pthread_mutex_lock(&term_mu);
  if (term.id == id) term.id = 0;
  pthread_mutex_unlock(&term_mu);
}

/* (there are no stopped programs) */
EC_FN(int64_t, ec_term_suspend, (void)) { return -ENOSYS; }
