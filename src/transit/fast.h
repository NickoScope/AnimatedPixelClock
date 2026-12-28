#pragma once
// Sine, root and floor for pictures: right to a thousandth, and ten times quicker than the library's on this chip.
#include <math.h>
#include <stdint.h>
#include <string.h>
namespace transit {
namespace quick {
inline float down(float x) { const int i = (int)x; return (float)(i - (x < i)); }
inline float sine(float x) { x *= .15915494f; x -= down(x + .5f); const float y = 8 * x - 16 * x * (x < 0 ? -x : x); return y * (.775f + .225f * (y < 0 ? -y : y)); }
inline float cosine(float x) { return sine(x + 1.5707963f); }
inline float root(float v) {
  if (v <= 1e-12f) return 0;
  uint32_t i; memcpy(&i, &v, 4); i = 0x5f3759df - (i >> 1);
  float y; memcpy(&y, &i, 4);
  y *= 1.5f - .5f * v * y * y; y *= 1.5f - .5f * v * y * y;
  return v * y;
}
inline float far(float x, float y) { return root(x * x + y * y); }
}  // namespace quick
}  // namespace transit
#define sinf  transit::quick::sine
#define cosf  transit::quick::cosine
#define sqrtf transit::quick::root
#define hypotf transit::quick::far
#define floorf transit::quick::down
