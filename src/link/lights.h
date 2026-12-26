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
#include "light_code.h"
#include "link_proto.h"

namespace lights {
const int kMost = 144;                          // LEDs
const int kMostMa = 500;                        // the whole strip, by the count of its colours: a USB port gives that much
// The second row is from the owner's Atom VoiceS3R (NickoScope/esphome-nickohome_atom-voices3r-led, MIT). In order: a file has them by number.
enum Effect : uint8_t { OFF, SOLID, BREATHE, RAINBOW, WAVE, COMET, FIRE, TWINKLE, MUSIC,
                        VU, CENTER, BEATS, FLOW, TV, FIREPLACE, MATRIX, FIREWORKS,
                        TEST,                   // red, green, blue, three seconds each, the same on every LED
                        OWN,                    // written in light_code.h's language
                        SCREEN, THINK, AIR,     // the case takes the picture's colours; the crystal ball's fog; how clean the air is
                        EFFECTS };
inline bool hears(uint8_t e) { return e >= MUSIC && e <= FLOW; }
inline const char *name(uint8_t e) {
  static const char *const N[] = {"off", "solid", "breathe", "rainbow", "wave", "comet", "fire", "twinkle", "music",
                                    "vu", "center", "beats", "flow", "tv", "fireplace", "matrix", "fireworks", "test", "own", "screen", "think", "air"};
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

// What the Atom's effects remember from one frame to the next.
struct Memory {
  uint8_t effect = OFF;
  uint32_t last = 0, rnd = 2463534242u;
  float due = 0, vu = 0, peak = 0, slow = 0, phase = 0, now[3] = {0.47f, 0.55f, 0.78f}, to[3] = {0.47f, 0.55f, 0.78f}, scene = 0.6f;
  int hold = 0, quiet = 0;
  float v[kMost] = {}, h[kMost] = {}, w[kMost] = {}, mean[kMost] = {};      // of each LED: how bright or hot, and its colour; or r, g, b, and its usual brightness
  uint32_t any() { rnd ^= rnd << 13; rnd ^= rnd >> 17; return rnd ^= rnd << 5; }
  float one() { return (any() & 0xFFFF) / 65536.0f; }
  void spark(int n) {                            // one LED and its neighbours, a colour of its own
    const int c = any() % n; const float hue = one();
    for (int d = -1; d <= 1; d++) if (c + d >= 0 && c + d < n) { v[c + d] = d ? 0.6f : 1; h[c + d] = hue; }
  }
  // One step, as long as the Atom's own: stepMs().
  void step(uint8_t e, int n, float level, float bass) {
    switch (e) {
      case VU: case CENTER:
        vu = level > vu ? level : vu * 0.88f + level * 0.12f;
        peak = vu > peak ? vu : peak - 0.012f;
        break;
      case BEATS:
        for (int i = 0; i < n; i++) v[i] *= 0.86f;
        if (quiet) quiet--;
        if (!quiet && bass > 0.35f && bass > slow + 0.12f) { quiet = 4; for (int k = 0; k <= n / 40; k++) spark(n); }
        slow = slow * 0.8f + bass * 0.2f;
        break;
      case FLOW:
        vu = level > vu ? level : vu * 0.85f + level * 0.15f;
        phase += (0.6f + vu * 5) / 256; phase -= floorf(phase);
        break;
      case TV: {
        if (hold-- <= 0) {
          hold = 5 + any() % 30;
          const uint32_t mode = any() % 10;
          if (mode < 6) { to[0] = (90 + any() % 90) / 255.0f; to[1] = (120 + any() % 80) / 255.0f; to[2] = (200 + any() % 56) / 255.0f; }
          else if (mode < 9) to[0] = to[1] = to[2] = (225 + any() % 31) / 255.0f;
          else { to[0] = (200 + any() % 56) / 255.0f; to[1] = (110 + any() % 70) / 255.0f; to[2] = (40 + any() % 70) / 255.0f; }
          scene = 0.25f + 0.75f * one();
        }
        for (int k = 0; k < 3; k++) now[k] += (to[k] - now[k]) * 0.18f;
        vu = scene * (0.85f + 0.3f * one());
        break;
      }
      case FIREPLACE: {                          // Fire2012: it cools, it rises, a spark at the bottom. A short strip cools faster
        const int cool = n < 60 ? 1100 / n + 2 : 100 / n + 3;      // than the Atom's 120 LEDs, or all of it is one yellow
        for (int i = 0; i < n; i++) { v[i] -= (any() % cool) / 255.0f; if (v[i] < 0) v[i] = 0; }
        for (int i = n - 1; i >= 2; i--) v[i] = (v[i - 1] + v[i - 2] * 2) / 3;
        if (one() < 0.6f) { const int y = any() % (n / 4 + 1); v[y] += (160 + any() % 96) / 255.0f; if (v[y] > 1) v[y] = 1; }
        break;
      }
      case MATRIX:
        for (int i = n - 1; i > 0; i--) v[i] = v[i - 1] * 0.92f;
        v[0] = one() < 0.22f ? 1 : v[0] * 0.55f;
        break;
      case FIREWORKS:
        for (int i = 0; i < n; i++) v[i] *= 0.88f;
        if (one() < 0.12f) spark(n);
        break;
      default: break;
    }
  }
  static float stepMs(uint8_t e) { return e == TV ? 90 : e == FIREPLACE || e == MATRIX ? 60 : 33; }
  Rgb led(uint8_t e, int i, int n) const {
    switch (e) {
      case VU: {
        const float f = (float)i / n;
        if ((int)(peak * n) == i && peak > 0.02f) return {1, 1, 1};
        return i < vu * n ? Rgb{f, 1 - f, 0} : Rgb{0, 0, 0};
      }
      case CENTER: {
        const float half = n / 2.0f, d = fabsf(i + 0.5f - half);
        if (peak > 0.02f && (int)d == (int)(peak * half < half - 1 ? peak * half : half - 1)) return {1, 1, 1};
        return d < vu * half ? hue(0.63f * (1 - d / half)) : Rgb{0, 0, 0};
      }
      case BEATS: case FIREWORKS: return dim(hue(h[i]), v[i]);
      case FLOW: return dim(hue(phase + (float)i / n), 0.32f + 0.68f * vu);
      case TV: return dim({now[0], now[1], now[2]}, vu < 1 ? vu : 1);
      case FIREPLACE: {
        const float t = v[i] * 3;
        return t > 2 ? Rgb{1, 1, (t - 2) * 0.5f} : t > 1 ? Rgb{1, t - 1, 0} : Rgb{t, 0, 0};
      }
      case MATRIX: return v[i] > 0.92f ? Rgb{0.7f, 1, 0.7f} : Rgb{0, v[i], v[i] / 6};
      default: return {0, 0, 0};
    }
  }
};

// One frame: out gets n times red, green, blue, as the LEDs take them. bands: 32 of the music, 0..1, or nullptr. The answer: mA.
inline int frame(Memory &m, const lnk::Light &L, uint32_t ms, const float *bands, uint8_t *out, lightcode::Program *own = nullptr, const lnk::LightEnv *env = nullptr) {
  const int n = L.count < 1 ? 1 : L.count > kMost ? kMost : L.count;
  const float speed = 0.15f + (L.speed > 100 ? 100 : L.speed) / 100.0f * 1.85f;      // 50: about once
  const double s = ms / 1000.0 * speed;
  const Rgb a = {L.r / 255.0f, L.g / 255.0f, L.b / 255.0f}, b = {L.r2 / 255.0f, L.g2 / 255.0f, L.b2 / 255.0f};
  float bass = 0, all = 0;
  if (bands) { for (int i = 0; i < 32; i++) { all += bands[i] / 32; if (i < 6) bass += bands[i] / 6; } }
  // The Atom's go in steps of their own length, whatever the pace of the frames; at speed 50 in the Atom's time.
  const bool atoms = L.effect > MUSIC && L.effect < TEST;
  if (m.effect != L.effect) { const uint32_t r = m.rnd ^ (ms | 1); m = Memory(); m.effect = L.effect; m.last = ms; m.rnd = r ? r : 1; }
  if (atoms) {
    const float level = all * 1.6f < 1 ? all * 1.6f : 1;
    m.due += (ms - m.last) * (hears(L.effect) ? 1 : speed / 1.075f) / Memory::stepMs(L.effect);
    if (m.due > 8) m.due = 8;
    for (; m.due >= 1; m.due--) m.step(L.effect, n, level, bass);
  }
  const float *mine = nullptr;
  const int cols = env && env->n <= 24 ? env->n : 0;
  if (L.effect == SCREEN || L.effect == OWN) {    // the picture glides: a cut on the screen is a turn of the light
    // Up quickly, down slowly, as the eye likes light; and the rhythm of the screen comes out: what is brighter here than it
    // has been these seconds shines more, a cut or a flash gives the whole case a beat (m.peak).
    const float gone = (float)(ms - m.last), up = 1 - expf(gone / -90.0f), down = 1 - expf(gone / -320.0f), slow = 1 - expf(gone / -2500.0f);
    float jump = 0;
    m.peak *= expf(gone / -260.0f);
    for (int i = 0; i < n && cols; i++) {
      const float at = n > 1 ? (float)i / (n - 1) * (cols - 1) : 0; const int c = (int)at, d = c + 1 < cols ? c + 1 : c; const float f = at - c;
      float *to[] = {&m.v[i], &m.h[i], &m.w[i]};
      for (int j = 0; j < 3; j++) { const float want = (env->rgb[c * 3 + j] * (1 - f) + env->rgb[d * 3 + j] * f) / 255; jump += fabsf(want - *to[j]) / (3 * n); *to[j] += (want - *to[j]) * (want > *to[j] ? up : down); }
      const float lum = (m.v[i] + m.h[i] + m.w[i]) / 3;
      m.mean[i] += (lum - m.mean[i]) * slow;
    }
    if (jump > 0.16f && m.peak < 0.25f && m.vu > 0) m.peak = jump * 2.2f < 1 ? jump * 2.2f : 1;
    if (L.effect == SCREEN) m.vu = 1;             // the first picture is no cut
  }
  if (L.effect == OWN) {
    lightcode::Music a;
    const float dt = (ms - m.last) / 1000.0f;
    for (int i = 6; bands && i < 32; i++) (i < 18 ? a.mid : a.treble) += bands[i] / (i < 18 ? 12 : 14);
    a.level = all * 1.6f < 1 ? all * 1.6f : 1; a.bass = bass; a.bands = bands;
    m.vu -= dt * 3; if (m.vu < 0) m.vu = 0;       // the beat: 1, and gone in a third of a second
    if (bass > 0.35f && bass > m.slow + 0.12f && m.vu < 0.55f) m.vu = 1;
    m.slow += (bass - m.slow) * (dt * 7 < 1 ? dt * 7 : 1);
    a.beat = m.vu;
    m.phase += dt * speed / 1.075f;
    if (env) { if (env->minute < 1440) a.hour = env->minute / 60.0f; if (env->air <= 100) a.air = env->air / 100.0f; if (env->temp != 127) a.temp = env->temp; }
    if (own && cols) { for (int i = 0; i < n; i++) { own->seen[i * 3] = m.v[i]; own->seen[i * 3 + 1] = m.h[i]; own->seen[i * 3 + 2] = m.w[i]; } a.picture = own->seen; }
    if (own && own->good()) { own->run(m.phase, (dt < 0.2f ? dt : 0.2f) * speed / 1.075f, n, a, own->shown); mine = own->shown; }
  }
  m.last = ms;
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
      case TEST: { const int k = ms / 3000 % 3; c = {k == 0 ? 1.0f : 0, k == 1 ? 1.0f : 0, k == 2 ? 1.0f : 0}; break; }
      case SCREEN: if (cols) {
          const float more = (m.v[i] + m.h[i] + m.w[i]) / 3 - m.mean[i], calm = 0.06f * sinf((float)fmod(ms / 7000.0, 1) * 6.2832f + x * 2);
          c = dim({m.v[i], m.h[i], m.w[i]}, 0.80f + calm + (more > 0 ? more * 1.6f : more * 0.8f) + m.peak * 0.6f);
          break;
        }
        c = dim(a, 0.3f + 0.12f * sinf((float)fmod(s / 6, 1) * 6.2832f)); break;
      case THINK: {                             // violet, rose and cyan, stirred; it breathes with the ball
        const float q = (float)fmod(s, 4096), u = smooth(q * 0.9f + x * 2.2f, 11), w = smooth(q * 1.4f - x * 2.8f, 23);
        const Rgb f = mix(mix({0.42f, 0.10f, 1}, {1, 0.12f, 0.72f}, u), {0.15f, 0.75f, 1}, w * w);
        c = dim(f, 0.35f + 0.65f * (0.5f + 0.5f * sinf(q * 2.6f + x * 3.2f)));
        break;
      }
      case AIR: {                               // green and calm, or red and short of breath
        if (!env || env->air > 100) { c = {0.10f, 0.12f, 0.18f}; break; }
        const float k = env->air / 100.0f, tone = k < 0.35f ? k / 0.35f * 0.06f : k < 0.6f ? 0.06f + (k - 0.35f) * 0.36f : k < 0.8f ? 0.15f + (k - 0.6f) * 0.9f : 0.33f + (k - 0.8f) * 0.5f;
        c = dim(hue(tone), 0.55f + 0.45f * sinf((float)fmod(s / (2 + 5 * k), 1) * 6.2832f + x * 1.2f));
        break;
      }
      case OWN: if (mine) c = {mine[i * 3], mine[i * 3 + 1], mine[i * 3 + 2]}; break;
      default: if (atoms) c = m.led(L.effect, i, n); break;
    }
    v[i] = c;
  }
  // Never so little that a colour falls apart: at 10 % its strongest part still gets nine steps of 255, not two.
  const float bright = 0.02f + 0.98f * powf((L.bright > 100 ? 100 : L.bright) / 100.0f, 1.8f);
  for (int i = 0; i < n; i++) {
    float *c = &v[i].r;
    for (int k = 0; k < 3; k++) {               // the eye's scale to the LED's: 2.2
      const float e = c[k] < 0 ? 0 : c[k] > 1 ? 1 : c[k];
      c[k] = powf(e, atoms ? 2.8f : 2.2f) * bright;      // 2.8 is ESPHome's own, for every colour the Atom shows
      sum += c[k] * 20;                         // a WS2812B takes up to 20 mA a colour
    }
  }
  const float idle = n * 1.0f, room = kMostMa - idle, k = sum > room ? room / sum : 1;
  for (int i = 0; i < n; i++) {
    const float *c = &v[i].r;
    for (int j = 0; j < 3; j++) out[i * 3 + j] = (uint8_t)(c[j] * k * 255 + 0.5f);
  }
  return (int)(sum * k + idle);
}
}  // namespace lights
