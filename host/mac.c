// Mac preview: the same engine, with scripted controller moves instead of a DualSense.
#include "engine.h"
#include <time.h>
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }
static float ramp(float t, float a, float b) { float u = (t - a) / (b - a); u = u < 0 ? 0 : u > 1 ? 1 : u; return u * u * (3 - 2 * u); }
int main(int c, char **v) { // frames threads video.raw audio.raw
  int frames = atoi(v[1]); engine_init(atoi(v[2]) - 1);
  FILE *fv = fopen(v[3], "wb"), *fa = fopen(v[4], "wb");
  float mem[5] = { 0, 0, 7, 0, 9 }; double sim = 0, draw = 0, worst = 0;
  for (int f = 0; f < frames; f++) {
    float t = f / 60.0f; tank_Input in = { 0 };
    float roll = -0.75f * ramp(t, 7, 7.6f) + 1.6f * ramp(t, 8.6f, 9.2f) - 0.85f * ramp(t, 10.4f, 11)
               + 3.14159f * ramp(t, 12, 12.7f) + 3.14159f * ramp(t, 14.5f, 15.2f);
    in.pull = ramp(t, 17, 17.5f) * (t < 20.5f); float g = in.pull > 0 ? 150 : 2400;
    in.gx = sinf(roll) * g; in.gy = cosf(roll) * g;
    in.shock = f == 1230 ? 1 : 0; in.time = t; in.dt = 1 / 60.0f; in.beat = tank_beat(t);
    double a = now(); engine_step(in); double b = now(); engine_draw(); double e = now();
    sim += b - a; draw += e - b; if (e - a > worst) worst = e - a;
    if (T.trap) { fprintf(stderr, "blood trap %d at frame %d: %s\n", T.trap, f, blood_last_trap_msg()); return 1; }
    fwrite(T.fb, 4, W * H, fv);
    if (in.shock > 0) mem[4] = 0;
    int16_t pcm[1600]; float s = T.speed / 1400; tank_audio(pcm, 1600, mem, 5, t, s > 1 ? 1 : s); fwrite(pcm, 2, 1600, fa);
  }
  fprintf(stderr, "n=%zu sim %.2f ms  draw %.2f ms  worst %.2f ms\n", T.n, sim / frames * 1e3, draw / frames * 1e3, worst * 1e3);
  return 0;
}
