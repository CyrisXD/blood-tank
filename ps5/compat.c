// Blood's runtime is compiled from its Linux IR, so it passes Linux constants and calls.
// The build renames those libc references to bt_*; this file answers them for the PS5 (FreeBSD 11).
#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/mman.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

int *bt___errno_location(void) { return &errno; }
unsigned long bt_getauxval(unsigned long t) { return t == 6 ? 0x4000 : 0; } // AT_PAGESZ
int bt_getpagesize(void) { return 0x4000; }

int bt_dprintf(int fd, const char *f, ...) {
  char b[1024]; va_list a; va_start(a, f); int n = vsnprintf(b, sizeof b, f, a); va_end(a);
  if (n > (int)sizeof b - 1) n = sizeof b - 1;
  return n > 0 ? (int)write(fd, b, n) : n;
}

void *bt_mmap(void *p, size_t n, int prot, int fl, int fd, off_t off) {
  int f = fl & 0x13;             // SHARED, PRIVATE and FIXED match
  if (fl & 0x20) f |= MAP_ANON;  // Linux MAP_ANONYMOUS; NORESERVE and STACK have no use here
  return mmap(p, n, prot, f, fd, off);
}
// Linux DONTNEED promises zeroed pages, FreeBSD's does not: refuse rather than lie.
int bt_madvise(void *p, size_t n, int a) { (void)p; (void)n; (void)a; errno = EINVAL; return -1; }

int bt_clock_gettime(int c, struct timespec *ts) {
  return clock_gettime(c == 0 ? CLOCK_REALTIME : CLOCK_MONOTONIC, ts);
}

// Only futex (202) matters. Sleeping briefly is a legal spurious wake, so no umtx mapping is needed.
long bt_syscall(long n, ...) {
  va_list a; va_start(a, n);
  uint32_t *u = va_arg(a, uint32_t *); int op = va_arg(a, int) & 0x7f; uint32_t v = va_arg(a, uint32_t);
  va_end(a);
  if (n != 202) { errno = ENOSYS; return -1; }
  if (op == 1) return 0;
  if (__atomic_load_n(u, __ATOMIC_ACQUIRE) != v) { errno = EAGAIN; return -1; }
  usleep(200);
  return 0;
}
// The crash unwinder and profiler look for /proc and Linux struct layouts. There are none.
int bt_open(const char *p, int f, ...) { (void)p; (void)f; errno = ENOENT; return -1; }
int bt_fstat(int fd, void *s) { (void)fd; (void)s; errno = EBADF; return -1; }
int bt_fcntl(int fd, int c, ...) { (void)fd; (void)c; errno = EINVAL; return -1; }
// SIG_BLOCK/UNBLOCK/SETMASK are 0/1/2 on Linux, 1/2/3 on FreeBSD, and the sets differ in size.
int bt_sigprocmask(int h, const void *s, void *o) { (void)h; (void)s; if (o) __builtin_memset(o, 0, 16); return 0; }
