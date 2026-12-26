#pragma once
// ============================================================
// lights.h - the LED strip on the Sense: what it can show
// ============================================================
// The panel keeps what the strip is to do (lnk::Light) and says it over the
// wire; the Sense works out every frame of it here. No Arduino:
// tools/link/link_test.cpp tries it, tools/link/lights_preview.py draws it.
#include <math.h>
#include <stdint.h>
#include <string.h>
#include "link_proto.h"

namespace lights {
const int kMost = 144;                          // LEDs
const int kMostMa = 500;                        // the whole strip, by the count of its colours: a USB port gives that much
enum Effect : uint8_t { OFF, SOLID, BREATHE, RAINBOW, WAVE, COMET, FIRE, TWINKLE, MUSIC, EFFECTS };
inline const char *name(uint8_t e) {
  static const char *const N[] = {"off", "solid", "breathe", "rainbow", "wave", "comet", "fire", "twinkle", "music"};
  return e < EFFECTS ? N[e] : "?";
}
inline int byName(const char *s) { for (int e = 0; e < EFFECTS; e++) if (!strcmp(s, name((uint8_t)e))) return e; return -1; }

struct Rgb { float r, g, b; };                  // 0..1, as the eye takes it
inline Rgb mix(Rgb a, Rgb b, float t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }
inline Rgb dim(Rgb a, float k) { return {a.r * k, a.g * k, a.b * k}; }
inline Rgb hue(float h) {
  h -= floorf(h);
  const float x = h * 6;
  auto f = [&](float at) { float d = fabsf(x - at); if (d > 3) d = 6 - d; return d < 1 ? 1.0f : d < 2 ? 2 - d : 0.0f; };
  return {f(0), f(2), f(4)};
}
inline uint32_t hash(uint32_t x) { x ^= x >> 16; x *= 0x7feb352d; x ^= x >> 15; x *= 0x846ca68b; return x ^ x >> 16; }
inline float grain(uint32_t a, uint32_t b) { return (hash(a * 7919u + b) & 0xFFFF) / 65535.0f; }
inline float smooth(float at, uint32_t seed) {   // noise that wanders, 0..1
  const float i = floorf(at), t = at - i, u = t * t * (3 - 2 * t);
  return grain((uint32_t)(int32_t)i, seed) * (1 - u) + grain((uint32_t)(int32_t)i + 1, seed) * u;
}

// One frame: out gets n times red, green, blue, as the LEDs take them. bands: 32 of the music, 0..1, or nullptr. The answer: mA.
inline int frame(const lnk::Light &L, uint32_t ms, const float *bands, uint8_t *out) {
  const int n = L.count < 1 ? 1 : L.count > kMost ? kMost : L.count;
  const float speed = 0.15f + (L.speed > 100 ? 100 : L.speed) / 100.0f * 1.85f;      // 50: about once
  const double s = ms / 1000.0 * speed;
  const Rgb a = {L.r / 255.0f, L.g / 255.0f, L.b / 255.0f}, b = {L.r2 / 255.0f, L.g2 / 255.0f, L.b2 / 255.0f};
  float bass = 0, all = 0;
  if (bands) { for (int i = 0; i < 32; i++) { all += bands[i] / 32; if (i < 6) bass += bands[i] / 6; } }
  Rgb v[kMost];
  float sum = 0;
  for (int i = 0; i < n; i++) {
    const float x = n > 1 ? (float)i / (n - 1) : 0;
    Rgb c = {0, 0, 0};
    switch (L.effect) {
      case SOLID: c = a; break;
      case BREATHE: c = dim(a, 0.12f + 0.88f * (0.5f - 0.5f * cosf((float)fmod(s / 4, 1) * 6.2832f))); break;
      case RAINBOW: c = hue((float)fmod(s / 8, 1) + x * 0.8f); break;
      case WAVE: c = mix(a, b, 0.5f + 0.5f * sinf(x * 4.5f - (float)fmod(s / 5, 1) * 6.2832f)); break;
      case COMET: {                             // there and back, with a tail
        const float t = (float)fmod(s / 2.4, 2), at = (t < 1 ? t : 2 - t) * (n - 1), d = (t < 1 ? at - i : i - at);
        c = d < -1 ? Rgb{0, 0, 0} : d < 0 ? dim(a, 1 + d) : dim(a, powf(0.62f, d * 15.0f / n));
        break;
      }
      case FIRE: {
        const float f = 0.35f * smooth((float)fmod(s * 3.1, 4096), i) + 0.35f * smooth((float)fmod(s * 7.3, 4096), 100 + i) + 0.3f * smooth((float)fmod(s * 2.2, 4096), 200 + i / 3);
        const float h = 0.25f + 0.75f * f;
        c = {h, h * h * 0.52f, h * h * h * 0.10f};
        break;
      }
      case TWINKLE: {
        const float k = 0.35f + grain(i, 5) * 0.5f, t = (float)fmod(s * k + grain(i, 9) * 8, 4096), u = t - floorf(t);
        const float up = grain((uint32_t)t, 300 + i) > 0.45f ? sinf(u * 3.1416f) : 0;
        c = mix(dim(a, 0.06f), a, up * up);
        break;
      }
      case MUSIC: {                             // a column from the middle, its length the bass, its colours the bands
        const float far = fabsf(x - 0.5f) * 2, len = 0.08f + bass * 1.15f, e = (len - far) * n * 0.25f + 0.5f;
        const float k = e < 0 ? 0 : e > 1 ? 1 : e;
        const int band = 2 + (int)(far * 26);
        c = dim(mix(a, b, far), k * (0.25f + 0.75f * (bands ? bands[band] : 0)) + 0.04f);
        break;
      }
      default: break;
    }
    v[i] = c;
  }
  const float bright = (L.bright > 100 ? 100 : L.bright) / 100.0f;
  for (int i = 0; i < n; i++) {
    float *c = &v[i].r;
    for (int k = 0; k < 3; k++) {               // the eye's scale to the LED's: 2.2
      const float e = c[k] < 0 ? 0 : c[k] > 1 ? 1 : c[k];
      c[k] = powf(e * bright, 2.2f);
      sum += c[k] * 20;                         // a WS2812B takes up to 20 mA a colour
    }
  }
  (void)all;
  const float idle = n * 1.0f, room = kMostMa - idle, k = sum > room ? room / sum : 1;
  for (int i = 0; i < n; i++) {
    const float *c = &v[i].r;
    for (int j = 0; j < 3; j++) out[i * 3 + j] = (uint8_t)(c[j] * k * 255 + 0.5f);
  }
  return (int)(sum * k + idle);
}
}  // namespace lights
