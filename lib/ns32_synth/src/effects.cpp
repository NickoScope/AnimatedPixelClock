#include "effects.h"
#include <cmath>
#include "mem.h"
#ifdef __XTENSA__
#pragma GCC optimize("O3")
#endif

namespace ns32_synth {
static const int kC[4] = {1116, 1277, 1422, 1617}, kA[2] = {556, 341};
bool Effects::begin(float sr) {
  sr *= .5f;
  int tot = 0; float k = sr / 44100.f;
  for (int s = 0; s < 2; s++) { for (int x : kC) tot += (int)(x * k) + s * 23; for (int x : kA) tot += (int)(x * k) + s * 23; }
  preN_ = (int)(.018f * sr); tot += preN_; hk_ = 1.f - expf(-6.2832f * 180.f / sr);
  mem_free(mem_); mem_ = (float*)psram_calloc(tot * sizeof(float));  // ~42 КБ, доступ последовательный
  if (!mem_) return false;
  float* p = mem_;
  for (int s = 0; s < 2; s++) {
    for (int i = 0; i < 4; i++) { int l = (int)(kC[i] * k) + s * 23; c_[s][i] = {p, l, 0, 0}; p += l; }
    for (int i = 0; i < 2; i++) { int l = (int)(kA[i] * k) + s * 23; a_[s][i] = {p, l, 0, 0}; p += l; }
  }
  pre_ = p; preI_ = 0;
  return true;
}
Effects::~Effects() { mem_free(mem_); }

static inline __attribute__((always_inline)) float soft(float x) {                   // до 0,7 линейно, дальше плавно к 1,0
  float a = fabsf(x); if (a < .7f) return x;
  float t = (a - .7f) * 3.3333333f, y = .7f + .3f * t / (1.f + t); return x < 0 ? -y : y;
}
void Effects::process(float* lr, int n, const float* room) {
  // На половинной частоте: верхней октавы у отражений не слышно, а работы вдвое меньше. Пары отсчётов усредняем, назад тянем прямой.
  if (mem_ && wet_ > .001f) {
    const float w = wet_ * .12f;
    for (int i = 0; i < n; i++) {
      const float raw = (room ? room[i] : (lr[2 * i] + lr[2 * i + 1]) * .5f) + 1e-18f;
      half_ += raw;
      if (!(odd_ = !odd_)) {
        const float x = half_ * .5f; half_ = 0;
        hp_ += (x - hp_) * hk_;                                           // низ в комнату не идёт
        const float in = pre_[preI_]; pre_[preI_] = x - hp_; if (++preI_ >= preN_) preI_ = 0;      // 18 мс до первого отражения: звук ближе
        for (int s = 0; s < 2; s++) {
          float o = 0;
          for (auto& c : c_[s]) { const float y = c.b[c.i]; o += y; c.lp = y * .68f + c.lp * .32f; c.b[c.i] = in + c.lp * .80f; if (++c.i >= c.len) c.i = 0; }
          for (auto& a : a_[s]) { const float y = a.b[a.i], z = o + y * .5f; a.b[a.i] = z; o = y - z * .5f; if (++a.i >= a.len) a.i = 0; }
          was_[s] = now_[s]; now_[s] = o * w;
        }
      }
      for (int s = 0; s < 2; s++) lr[2 * i + s] += odd_ ? (was_[s] + now_[s]) * .5f : now_[s];
    }
  }
  for (int i = 0; i < 2 * n; i++) lr[i] = soft(lr[i]);
}
}  // namespace ns32_synth
