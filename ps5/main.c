// PS5 host: opens the TV, the DualSense and the speakers, and hands everything to Blood.
#define ROOM_DIRECT
#include "engine.h"
#include <fcntl.h>
#include <immintrin.h>
#include <sys/types.h>
#include <sys/event.h>
#include <time.h>
#include <unistd.h>

typedef struct { void *data; uint64_t junk[3]; } VBuf;
typedef struct { uint8_t junk[80]; } VAttr;
typedef struct { uint16_t x, y; uint8_t finger, pad[3]; } Touch;
typedef struct {
  uint32_t buttons; uint8_t lx, ly, rx, ry, l2, r2; uint16_t pad0;
  float quat[4], vel[3], acc[3];
  struct { uint8_t fingers, pad1[3]; uint32_t pad2; Touch touch[2]; } touch;
  uint8_t connected; uint64_t timestamp; uint8_t ext[16], count, unknown[15];
  uint8_t slack[64];
} Pad;

int sceSystemServiceHideSplashScreen(void);
int sceSystemServiceLoadExec(const char *, const char *const *);
int sceKernelAllocateMainDirectMemory(size_t, size_t, int, intptr_t *);
int sceKernelMapDirectMemory(void **, size_t, int, int, intptr_t, size_t);
int sceKernelCreateEqueue(struct kevent **, const char *);
int sceKernelWaitEqueue(struct kevent *, struct kevent *, int, int *, unsigned *);
int sceKernelSendNotificationRequest(int, void *, size_t, int);
int sceVideoOutOpen(int, int, int, const void *);
void sceVideoOutClose(int);
int sceVideoOutAddFlipEvent(struct kevent *, int, void *);
int sceVideoOutSetFlipRate(int, int);
int sceVideoOutSubmitFlip(int, int, uint32_t, int64_t);
void sceVideoOutSetBufferAttribute2(VAttr *, uint64_t, uint32_t, uint32_t, uint32_t, uint64_t, uint32_t, uint64_t);
int sceVideoOutRegisterBuffers2(int, int, int, VBuf *, int, VAttr *, int, void *);
int sceUserServiceInitialize(void *);
int sceUserServiceGetLoginUserIdList(int[4]);
int scePadInit(void);
int scePadOpen(int, int, int, void *);
int scePadGetHandle(int, int, int);
int scePadReadState(int, Pad *);
int scePadSetLightBar(int, const uint8_t[4]);
int scePadResetLightBar(int);
int scePadSetVibrationMode(int, int);
int scePadSetVibration(int, const uint8_t[2]);
int scePadSetMotionSensorState(int, _Bool);
int sceAudioOutInit(void);
int sceAudioOutOpen(int, int, int, uint32_t, uint32_t, uint32_t);
int sceAudioOutOutput(int, const void *);

enum { L3 = 0x2, OPTIONS = 0x8, TRIANGLE = 0x1000, CIRCLE = 0x2000, CROSS = 0x4000, SQUARE = 0x8000 };

static void say(const char *fmt, long a) {
  struct { char junk[45]; char msg[3075]; } n; memset(&n, 0, sizeof n);
  snprintf(n.msg, sizeof n.msg, fmt, a); printf("%s\n", n.msg); fflush(stdout);
  sceKernelSendNotificationRequest(0, &n, sizeof n, 0);
}
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }

// A home screen app's malloc has only about 16 MB, so the big buffers share one block of direct memory.
static void *room(size_t n) {
  static char *base; static size_t used; const size_t size = 0x6000000;
  if (!base) {
    intptr_t phys = 0; void *mem = 0;
    int e = sceKernelAllocateMainDirectMemory(size, 0x200000, 11, &phys); // 11: cached, for the CPU
    if (!e) e = sceKernelMapDirectMemory(&mem, size, 0x3, 0, phys, 0x200000);
    if (e) { say("Blood Tank: no memory (0x%08lx)", (unsigned)e); abort(); }
    base = mem;
  }
  void *p = base + used; used += (n * 4 + 127) & ~(size_t)63;
  if (used > size) { say("Blood Tank: buffers need %ld bytes", (long)used); abort(); }
  memset(p, 0, n * 4); return p;
}

int sceVideoOutIsFlipPending(int); void *scePthreadSelf(void); int scePthreadGetaffinity(void *, uint64_t *);

// ---- screen: the display wants 64 KB swizzled tiles (layout as worked out in ps5-payload-dev/SDL)
static struct { int handle; VBuf buf[3]; struct kevent *q; uint32_t *dst; uint32_t colx[W / 4], yoff[128]; int64_t frame; } V;
static uint32_t swizzle(uint32_t x, uint32_t y) {
#define B(v, n) (((v) >> (n)) & 1u)
  return B(x,0) | B(x,1) << 1 | B(y,0) << 2 | B(y,1) << 3 | B(y,2) << 4 | B(x,2) << 5 | (B(x,3) ^ B(y,3)) << 6 | (B(x,4) ^ B(y,4)) << 7
       | (B(x,6) ^ B(y,5)) << 8 | (B(x,5) ^ B(y,6)) << 9 | B(y,3) << 10 | B(x,4) << 11 | B(y,6) << 12 | B(x,6) << 13 | B(x,7) << 14 | B(x,8) << 15;
}
static void j_tile(int j) {
  for (int b = 135 * j / JOBS; b < 135 * (j + 1) / JOBS; b++) {
    uint32_t y = b * 8, *d = V.dst + (y / 128) * 128 * W, yo = V.yoff[y % 128];
    for (int g = 0; g < W / 4; g++) {
      const uint32_t *s = T.fb + y * W + g * 4; uint32_t *o = d + (V.colx[g] ^ yo);
      for (int k = 0; k < 8; k += 2, s += 2 * W, o += 8)
        _mm256_stream_si256((__m256i *)o, _mm256_inserti128_si256(_mm256_castsi128_si256(_mm_loadu_si128((const __m128i *)s)), _mm_loadu_si128((const __m128i *)(s + W)), 1));
    }
  }
  _mm_sfence();
}
static int video_open(void) {
  intptr_t phys = 0; void *mem = 0; size_t size = 0x6000000; int e; VAttr at; memset(&at, 0, sizeof at);
  sceSystemServiceHideSplashScreen();
  if ((V.handle = sceVideoOutOpen(0xff, 0, 0, 0)) < 0) return V.handle;
  if ((e = sceKernelAllocateMainDirectMemory(size, 0x20000, 3, &phys))) return e;
  if ((e = sceKernelMapDirectMemory(&mem, size, 0x33, 0, phys, 0x20000))) return e;
  for (int i = 0; i < 3; i++) V.buf[i].data = (char *)mem + size / 3 * i;
  if ((e = sceKernelCreateEqueue(&V.q, "flip"))) return e;
  if ((e = sceVideoOutAddFlipEvent(V.q, V.handle, 0))) return e;
  sceVideoOutSetFlipRate(V.handle, 0);
  sceVideoOutSetBufferAttribute2(&at, 0x8000000022000000UL, 0, W, H, 0, 0, 0);
  if ((e = sceVideoOutRegisterBuffers2(V.handle, 0, 0, V.buf, 3, &at, 0, 0))) return e;
  for (int x = 0; x < W; x += 4) V.colx[x / 4] = x / 512 * 65536 + swizzle(x % 512, 0);
  for (int y = 0; y < 128; y++) V.yoff[y] = swizzle(0, y);
  return 0;
}
// Three buffers: one on screen, one queued, one being drawn. A frame that runs late borrows from the next
// instead of dropping to 30 fps.
static double video_flip(void) { // returns when the drawing ended and the waiting began
  int i = V.frame % 3, n; struct kevent ev;
  V.dst = V.buf[i].data; pool_run(j_tile); double t = now();
  sceVideoOutSubmitFlip(V.handle, i, 1, V.frame++);
  while (sceVideoOutIsFlipPending(V.handle) > 1) { unsigned us = 20000; sceKernelWaitEqueue(V.q, &ev, 1, &n, &us); }
  return t;
}

// ---- timings, to /data/blood-tank.log every 2 seconds, from a thread of its own so a slow disk never costs a frame
static struct { int frames, late; float step, draw, copy, worst; } L; // sums in ms; a torn read only blurs one line
static void *log_main(void *cores) {
  int f = open("/data/blood-tank.log", O_WRONLY | O_CREAT | O_TRUNC, 0666); if (f < 0) return 0;
  char s[200]; double from = now();
  write(f, s, snprintf(s, sizeof s, "cores 0x%lx threads %d\n", (unsigned long)cores, P.threads + 1));
  for (;;) {
    usleep(2000000); double t = now(); __typeof__(L) l = L; memset(&L, 0, sizeof L); float k = l.frames ? l.frames : 1;
    write(f, s, snprintf(s, sizeof s, "%.1f fps  step %.2f  draw %.2f  copy %.2f  worst %.2f ms  over budget %d of %d  n=%zu\n",
      l.frames / (t - from), l.step / k, l.draw / k, l.copy / k, l.worst, l.late, l.frames, T.n)); from = t;
  }
}

// ---- sound: this thread's sample count is the clock the heartbeat follows
static volatile float A_time, A_slosh;
static int A_boom;
static void *audio_main(void *arg) {
  (void)arg; blood_thread_enter();
  static int16_t pcm[1024]; float mem[5] = { 0, 0, 7, 0, 9 }; uint64_t n = 0;
  sceAudioOutInit();
  int port = sceAudioOutOpen(0xff, 0, 0, 512, 48000, 1);
  for (;;) {
    float t = (float)fmod(n / 48000.0, 909.0); // 1000 beats: keeps the float precise all night
    A_time = t; if (__atomic_exchange_n(&A_boom, 0, __ATOMIC_RELAXED)) mem[4] = 0;
    tank_audio(pcm, 1024, mem, 5, t, A_slosh); n += 512;
    if (port > 0) sceAudioOutOutput(port, pcm); else usleep(10667);
  }
  return 0;
}

// ---- DualSense
static int pad_open(void) {
  int ids[4] = { -1, -1, -1, -1 }, h = -1;
  sceUserServiceInitialize(0); scePadInit(); sceUserServiceGetLoginUserIdList(ids);
  for (int i = 0; i < 4 && h < 0; i++) if (ids[i] != -1) {
    h = scePadOpen(ids[i], 0, 0, 0); if (h < 0) h = scePadGetHandle(ids[i], 0, 0);
  }
  if (h >= 0) { scePadSetMotionSensorState(h, 1); scePadSetVibrationMode(h, 2); }
  return h;
}
static float stick(uint8_t v) { float f = (v - 128) / 127.0f; return fabsf(f) < 0.12f ? 0 : f; }

int main(void) {
  int e = video_open();
  if (e) { say("Blood Tank: no screen (0x%08lx).", (unsigned)e); return 1; }
  uint64_t mask = 0; scePthreadGetaffinity(scePthreadSelf(), &mask); // the cores this app may use, not all the console has
  int cpus = __builtin_popcountll(mask); if (cpus < 4 || cpus > 16) cpus = 13;
  engine_init(cpus - 2); // this thread is one more, and sound keeps a core
  pthread_t lt; pthread_create(&lt, 0, log_main, (void *)mask);
  pthread_t at; pthread_create(&at, 0, audio_main, 0);
  int pad = pad_open(); if (pad < 0) say("Blood Tank: no controller (0x%08lx)", (unsigned)pad);

  uint32_t held = 0; float unit = 0, up = 1, mirror = 1, ltx = 0, lty = 0; int touching = 0;
  double last = now(), mark = last; int frames = 0, fps = 0; float time = 0;
  for (;;) {
    double t0 = now(); float dt = (float)(t0 - last); last = t0;
    dt = dt < 1 / 120.0f ? 1 / 120.0f : dt > 1 / 30.0f ? 1 / 30.0f : dt; time = fmodf(time + dt, 3600);
    tank_Input in = { 0 }; in.time = time; in.dt = dt; in.beat = tank_beat(A_time); in.gy = 2400;

    Pad p; memset(&p, 0, sizeof p); p.lx = p.ly = p.rx = p.ry = 128;
    if (pad >= 0 && scePadReadState(pad, &p) == 0) {
      uint32_t press = p.buttons & ~held; held = p.buttons;
      if (press & OPTIONS) break;
      if (press & L3) say("Blood lang " BLOOD_VERSION " on PS5: %ld fps", fps); // the version comes from the compiler, at build time
      if (press & TRIANGLE) mirror = -mirror;
      if (press & (CROSS | SQUARE)) { in.shock = 1; __atomic_store_n(&A_boom, 1, __ATOMIC_RELAXED); }
      if (press & CIRCLE) { T.n = 0; time = 0; mascot_drop(); memset(T.stain, 0, 480 * 270 * 4); }
      // The accelerometer reads "up" at rest. Learn its unit (g or m/s2) from the first real sample.
      float ax = p.acc[0], ay = p.acc[1], az = p.acc[2], m = sqrtf(ax * ax + ay * ay + az * az);
      if (unit == 0 && m > 0.3f) unit = m > 4 ? 9.81f : 1;
      if (unit > 0) {
        ax /= unit; ay /= unit; az /= unit;
        if (ay * up < -0.25f) up = -up;            // turned right over: the blood goes to the ceiling
        in.gx = -ax * mirror * 2400;
        in.gy = up * sqrtf(ay * ay + az * az) * 2400; // so pitching the pad up or down does not weaken gravity
      }
      in.gx += stick(p.lx) * 3600; in.gy += stick(p.ly) * 3600;
      float zero = 1 - p.l2 / 255.0f; in.pull = p.r2 / 255.0f;
      if (in.pull > 0.05f) zero *= 1 - in.pull * 0.95f; else in.pull = 0;
      in.gx *= zero; in.gy *= zero;
      in.gx = fmaxf(-9000, fminf(9000, in.gx)); in.gy = fmaxf(-9000, fminf(9000, in.gy));
      if (p.touch.fingers) {
        float x = p.touch.touch[0].x, y = p.touch.touch[0].y * (1080 / 1070.0f);
        if (touching) { in.touch_on = 1; in.touch_vx = (x - ltx) / dt; in.touch_vy = (y - lty) / dt; }
        in.touch_x = ltx = x; in.touch_y = lty = y;
      }
      touching = p.touch.fingers != 0;
      uint8_t light[4] = { (uint8_t)(14 + in.beat * 241), 0, 0, 0 }, motor[2] = { (uint8_t)(in.beat * in.beat * 200), in.shock ? 255 : 0 };
      scePadSetLightBar(pad, light); scePadSetVibration(pad, motor);
    }
    engine_step(in); double t1 = now(); engine_draw(); double t2 = now();
    float s = T.speed / 1400; A_slosh = s > 1 ? 1 : s;
    if (T.trap) { say("Blood Tank: Blood trapped, code %ld", T.trap); break; }
    double t3 = video_flip(); float ms = (float)(t3 - t0) * 1e3f;
    L.frames++; L.late += ms > 16.6f; L.step += (float)(t1 - t0) * 1e3f; L.draw += (float)(t2 - t1) * 1e3f; L.copy += (float)(t3 - t2) * 1e3f;
    if (ms > L.worst) L.worst = ms;
    if (++frames == 60) { double t = now(); fps = (int)(60 / (t - mark) + 0.5); mark = t; frames = 0; }
  }
  if (pad >= 0) { uint8_t off[2] = { 0, 0 }; scePadSetVibration(pad, off); scePadResetLightBar(pad); }
  sceVideoOutClose(V.handle);
  sceSystemServiceLoadExec("exit", 0); // on 14.x a plain _exit leaves the app registered (websrv issue 60)
  sleep(5);
  _exit(0);
}
