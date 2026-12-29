// Entry point for a home screen app: libc's environment, constructors, then main. (Payloads use the SDK's crt1.o.)
// Follows app_crt.cpp in cybervisi0n/ps5-app-crt; licence in ps5/vendor/licenses/ps5-app-crt-MIT.txt.
#include <stdint.h>
#include <stdlib.h>
void _init_env(void *);
int main(void);
typedef void (*Fn)(void);
extern Fn __preinit_array_start[], __preinit_array_end[], __init_array_start[], __init_array_end[];
__attribute__((visibility("default"), noreturn)) void _start(void *params, Fn teardown) {
  _init_env(params);
  if (teardown) atexit(teardown);
  for (Fn *f = __preinit_array_start; f < __preinit_array_end; f++) (*f)();
  for (Fn *f = __init_array_start; f < __init_array_end; f++) (*f)();
  exit(main());
}

// Apps have no dynamic loader calls; Blood only probes for optional symbols, so "not found" is a fine answer.
void *dlsym(void *h, const char *name) { (void)h; (void)name; return 0; }
char *dlerror(void) { return "not available"; }
