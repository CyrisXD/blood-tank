// Plain plumbing shared by the PS5 and Mac hosts: memory, threads and the order of passes.
// All physics, pixels and sound come from Blood (tank.h).
#pragma once
#include <math.h>
#include <pthread.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tank.h"

#define CAP 14000
#define W 1920
#define H 1080
#define FW 960
#define FH 540
#define NCELL (96 * 54)
#define TEX (400 * 460 * 8) // the baked mascot
#define JOBS 36 // 1080, 540 and 270 all divide by it or its half

typedef struct {
  float *x, *y, *vx, *vy, *qx, *qy, *lam, *ox, *oy, *scratch, *f0, *f1, *f2, *spd, *sdf, *stain, *bd[4], *tex;
  uint32_t *cells, *fb;
  size_t n; float beat, speed, squeeze, flash; int trap; float gx, gy, time; tank_Mascot m;
} Tank;

static Tank T;
// Work goes out as numbered tickets: pass number in the top half, job in the bottom half. A pass ends when its jobs
// are done, not when every worker has checked in, so a worker the system has parked cannot hold up the frame.
static struct { void (*fn)(int); uint64_t ticket; int left, threads, asleep; pthread_mutex_t m; pthread_cond_t go; } P =
  { .ticket = JOBS, .m = PTHREAD_MUTEX_INITIALIZER, .go = PTHREAD_COND_INITIALIZER };
#ifdef __x86_64__
#define RELAX() __builtin_ia32_pause()
#else
#define RELAX() __asm__ volatile("yield")
#endif

static uint32_t pool_drain(void) { // returns the pass that ran dry
  uint64_t t;
  while ((uint32_t)(t = __atomic_fetch_add(&P.ticket, 1, __ATOMIC_ACQ_REL)) < JOBS) {
    P.fn((int)(uint32_t)t);
    if (blood_last_trap_code()) __atomic_store_n(&T.trap, blood_last_trap_code(), __ATOMIC_RELAXED);
    __atomic_fetch_sub(&P.left, 1, __ATOMIC_ACQ_REL);
  }
  return t >> 32;
}
static int pool_new(uint32_t seen) { return (uint32_t)(__atomic_load_n(&P.ticket, __ATOMIC_SEQ_CST) >> 32) != seen; }
static void *pool_main(void *a) {
  (void)a; blood_thread_enter();
  for (;;) {
    uint32_t seen = pool_drain();
    for (int i = 0; i < 2000 && !pool_new(seen); i++) RELAX(); // the next pass is usually microseconds away
    if (pool_new(seen)) continue;
    pthread_mutex_lock(&P.m); __atomic_fetch_add(&P.asleep, 1, __ATOMIC_SEQ_CST);
    while (!pool_new(seen)) pthread_cond_wait(&P.go, &P.m);
    __atomic_fetch_sub(&P.asleep, 1, __ATOMIC_SEQ_CST); pthread_mutex_unlock(&P.m);
  }
  return 0;
}
static void pool_run(void (*fn)(int)) {
  static uint64_t pass; P.fn = fn; __atomic_store_n(&P.left, JOBS, __ATOMIC_RELAXED);
  __atomic_store_n(&P.ticket, ++pass << 32, __ATOMIC_SEQ_CST);
  if (__atomic_load_n(&P.asleep, __ATOMIC_SEQ_CST)) { pthread_mutex_lock(&P.m); pthread_cond_broadcast(&P.go); pthread_mutex_unlock(&P.m); }
  pool_drain();
  for (int i = 0; __atomic_load_n(&P.left, __ATOMIC_ACQUIRE); i++) if (i < 4000) RELAX(); else sched_yield();
}

#ifdef ROOM_DIRECT
static void *room(size_t n); // the PS5 host carves these from direct memory
#else
static void *room(size_t n) { void *p = 0; if (posix_memalign(&p, 64, n * 4)) abort(); memset(p, 0, n * 4); return p; }
#endif

#define SPAN size_t lo = T.n * j / JOBS, len = T.n * (j + 1) / JOBS - lo
static void j_lambda(int j) { SPAN; tank_lambda(T.qx, T.n + 8, T.qy, T.n + 8, T.cells, NCELL + 1, lo, T.squeeze, T.lam + lo, len); }
static void j_relax(int j) { SPAN; tank_relax(T.qx, T.n + 8, T.qy, T.n + 8, T.lam, T.n + 8, T.sdf, 480 * 270, T.cells, NCELL + 1, lo, &T.m, T.ox + lo, len, T.oy + lo, len); }
static void j_visc(int j) { SPAN; tank_viscosity(T.qx, T.n + 8, T.qy, T.n + 8, T.vx, T.n + 8, T.vy, T.n + 8, T.cells, NCELL + 1, lo, T.ox + lo, len, T.oy + lo, len); }
enum { FR = FH / JOBS, FB = FR * FW };
static void j_splat(int j) { tank_splat(T.x, T.n, T.y, T.n, T.vx, T.n, T.vy, T.n, T.cells, NCELL + 1, j * FR, T.f0 + j * FB, FB, T.spd + j * FB, FB); }
static int B_step, B_down; static float *B_src, *B_dst;
static void j_blur(int j) { tank_blur(B_src, FW * FH, j * FR, B_step, B_down, B_dst + j * FB, FB); }
static void blur(float *s, float *d, int step, int down) { B_down = down; B_src = s; B_dst = d; B_step = step; pool_run(j_blur); }
enum { PR = H / JOBS, PB = PR * W };
static void j_backdrop(int j) { size_t o = j * PB; tank_backdrop(T.sdf, 480 * 270, j * PR, T.bd[0] + o, PB, T.bd[1] + o, PB, T.bd[2] + o, PB, T.bd[3] + o, PB); }
static void j_paint(int j) {
  size_t o = j * PB;
  tank_paint(T.f0, FW * FH, T.f2, FW * FH, T.spd, FW * FH, T.stain, 480 * 270, T.bd[0] + o, PB, T.bd[1] + o, PB, T.bd[2] + o, PB, T.bd[3] + o, PB, j * PR, T.beat, T.fb + o, PB);
  tank_mascot_paint(T.tex, TEX, &T.m, j * PR, T.beat, T.time, T.fb + o, PB);
}
static void j_bake(int j) { int a = 460 * j / JOBS, b = 460 * (j + 1) / JOBS; tank_mascot_bake(a, T.tex + a * 3200, (b - a) * 3200); }
static void mascot_drop(void) { T.m = (tank_Mascot){ .x = 1080, .y = -420, .spin = 5 }; } // from above, into the dip between the Os
#define SWAP(a, b) do { float *t = a; a = b; b = t; } while (0)

static void engine_init(int extra_threads) {
  float **a[] = { &T.x, &T.y, &T.vx, &T.vy, &T.qx, &T.qy, &T.lam, &T.ox, &T.oy };
  for (int i = 0; i < 9; i++) *a[i] = room(CAP + 8); // 8 spare slots for vector loads
  T.scratch = room(CAP * 6); T.cells = room(NCELL + 1);
  T.f0 = room(FW * FH); T.f1 = room(FW * FH); T.f2 = room(FW * FH); T.spd = room(FW * FH);
  T.sdf = room(480 * 270); T.stain = room(480 * 270); T.fb = room(W * H);
  tank_init(T.sdf, 480 * 270);
  P.threads = extra_threads;
  pthread_attr_t at; pthread_attr_init(&at); pthread_attr_setstacksize(&at, 1 << 20);
  for (int i = 0; i < extra_threads; i++) { pthread_t t; if (pthread_create(&t, &at, pool_main, 0)) { P.threads = i; break; } }
  for (int i = 0; i < 4; i++) T.bd[i] = room(W * H);
  T.tex = room(TEX); mascot_drop();
  pool_run(j_backdrop); pool_run(j_bake);
}

static void engine_step(tank_Input in) {
  if (T.n < CAP) T.n = tank_pour(T.x, CAP, T.y, CAP, T.vx, CAP, T.vy, CAP, T.n, in.time);
  if (in.shock > 0) T.flash = 1.6f;
  T.flash *= 0.80f; T.beat = in.beat + T.flash; T.squeeze = 1 + in.pull * 0.9f; T.gx = in.gx; T.gy = in.gy; T.time = in.time; in.dt *= 0.5f;
  for (int s = 0; s < 2; s++) {
    tank_predict(T.x, CAP, T.y, CAP, T.vx, CAP, T.vy, CAP, T.qx, CAP, T.qy, CAP, T.scratch, CAP * 6, T.cells, NCELL + 1, T.n, &in);
    for (int k = 0; k < 3; k++) { pool_run(j_lambda); pool_run(j_relax); SWAP(T.qx, T.ox); SWAP(T.qy, T.oy); }
    T.speed = tank_finish(T.x, CAP, T.y, CAP, T.vx, CAP, T.vy, CAP, T.qx, CAP, T.qy, CAP, T.n, in.dt);
    tank_mascot_step(&T.m, T.sdf, 480 * 270, T.x, T.n, T.y, T.n, T.vx, T.n, T.vy, T.n, T.cells, NCELL + 1, &in); in.shock = 0;
    pool_run(j_visc); SWAP(T.vx, T.ox); SWAP(T.vy, T.oy);
  }
}
static void engine_draw(void) {
  pool_run(j_splat);
  static const int near[] = { 1, 2 }, wide[] = { 3, 6, 10 };
  for (int i = 0; i < 2; i++) { blur(T.f0, T.f1, near[i], 0); blur(T.f1, T.f0, near[i], 1); }
  for (int i = 0; i < 3; i++) { blur(i ? T.f2 : T.f0, T.f1, wide[i], 0); blur(T.f1, T.f2, wide[i], 1); }
  tank_stain(T.stain, 480 * 270, T.sdf, 480 * 270, T.f0, FW * FH, T.gx, T.gy);
  pool_run(j_paint);
}
