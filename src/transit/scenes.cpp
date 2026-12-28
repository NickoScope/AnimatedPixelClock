// The transitions that are little scenes: a cloud rolls in, lightning cuts the screen, a wave washes it off, it grows legs and runs.
#include "transit.h"
#include <math.h>
#include <string.h>
#include "fast.h"                                                      // last: it takes the names of the library's
#if defined(__XTENSA__)
#pragma GCC optimize("O3")
#endif

namespace transit {
namespace {
const float TAU = 6.2831853f;
inline float clamp(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
inline float mix(float a, float b, float k) { return a + (b - a) * k; }
inline float smooth(float x) { x = clamp(x, 0, 1); return x * x * (3 - 2 * x); }
inline uint32_t hash(uint32_t x) { x ^= x >> 16; x *= 0x7feb352d; x ^= x >> 15; x *= 0x846ca68b; return x ^ x >> 16; }
inline float rnd(uint32_t x) { return (float)(hash(x) >> 8) / 16777216.f; }
struct C { float r, g, b; };
inline C mixc(C a, C b, float k) { return {mix(a.r, b.r, k), mix(a.g, b.g, k), mix(a.b, b.b, k)}; }
inline C rgb(uint32_t v) { return {(float)(v >> 16 & 255), (float)(v >> 8 & 255), (float)(v & 255)}; }
inline uint8_t u8(float v) { return (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v); }

struct Stage {
  const Recipe &r; Room &m; const uint8_t *a, *b; float t; uint8_t *out;
  const uint8_t *A(int x, int y) const { return a + (y * W + x) * 3; }
  const uint8_t *B(int x, int y) const { return b + (y * W + x) * 3; }
  // a cloud of noise, 0..1, that joins with itself on every side: made once, read at any place
  float tex(int x, int y) const { return m.hit[(y & 63) << 7 | (x & 127)] * (1 / 255.f); }
  float bump(int x, int y) const { return tex(x, y) - tex(x + 3, y + 3); }
  void put(int x, int y, C c, float k = 1) {
    if (x < 0 || y < 0 || x >= W || y >= H || k <= 0) return;
    uint8_t *o = out + (y * W + x) * 3;
    if (k >= 1) { o[0] = u8(c.r); o[1] = u8(c.g); o[2] = u8(c.b); return; }
    o[0] = u8(mix(o[0], c.r, k)); o[1] = u8(mix(o[1], c.g, k)); o[2] = u8(mix(o[2], c.b, k));
  }
  void add(int x, int y, C c, float k) {
    if (x < 0 || y < 0 || x >= W || y >= H) return;
    uint8_t *o = out + (y * W + x) * 3;
    o[0] = u8(o[0] + c.r * k); o[1] = u8(o[1] + c.g * k); o[2] = u8(o[2] + c.b * k);
  }
  void copy(int x, int y, const uint8_t *c) { memcpy(out + (y * W + x) * 3, c, 3); }
  C tint(uint32_t usual) const { return rgb(r.edges ? r.edge[0] : usual); }

  void line(float x0, float y0, float x1, float y1, C c) {
    const int n = (int)(fabsf(x1 - x0) > fabsf(y1 - y0) ? fabsf(x1 - x0) : fabsf(y1 - y0)) + 1;
    for (int i = 0; i <= n; i++) put((int)floorf(mix(x0, x1, (float)i / n) + .5f), (int)floorf(mix(y0, y1, (float)i / n) + .5f), c);
  }
  void disc(float cx, float cy, float q, C c, float k = 1) {
    for (int y = (int)(cy - q); y <= (int)(cy + q + 1); y++) for (int x = (int)(cx - q); x <= (int)(cx + q + 1); x++) { const float d = hypotf(x - cx, y - cy); if (d <= q) put(x, y, c, k * (q - d > 1 ? 1 : .55f + .45f * (q - d))); }
  }

  void cloud() {
    const C light = tint(0xF4F8FF), deep = {light.r * .52f, light.g * .58f, light.b * .72f};
    const float X = -52 + t * (W + 104);
    const int ix = (int)X;
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
      copy(x, y, x < X ? B(x, y) : A(x, y));
      const float d = 1.15f - fabsf(x - X) / 46 + (tex(x - ix + 64, y) - .5f) * 1.5f;
      if (d <= .2f) continue;
      const float s = clamp(.62f - (float)y / H * .35f + bump(x - ix + 64, y) * 2.6f + (d < .6f ? .12f : 0), 0, 1);
      put(x, y, mixc(deep, light, s), clamp((d - .2f) * 3.5f, 0, 1));
    }
  }

  void storm() {
    float bx[H]; float x = 56 + 16 * rnd(m.seed), v = 0;
    for (int y = 0; y < H; y++) { if (!(y & 3)) v = (rnd(m.seed + 50 + y) * 2 - 1) * 2.2f; x = clamp(x + v, 34, 94); bx[y] = x; }
    const float dark = smooth(t / .3f), open = t < .44f ? 0 : powf((t - .44f) / .56f, 1.6f) * 100;
    const auto flash = [&](float at, float len) { const float q = (t - at) / len; return q < 0 || q > 1 ? 0.f : (1 - q) * (((int)(q * 6) & 1) ? .45f : 1.f); };
    const float f = flash(.14f, .08f) * .5f + flash(.27f, .06f) * .4f + flash(.38f, .14f);
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
      const float l = x + open - bx[y], q = x - open - bx[y];
      const int sx = (int)(l < 0 ? x + open : x - open);
      uint8_t *o = out + (y * W + x) * 3;
      if ((l < 0 || q >= 0) && sx >= 0 && sx < W) {
        const uint8_t *c = A(sx, y);
        const float k = 1 - .62f * dark;
        o[0] = u8(c[0] * k * (1 - .25f * dark) + f * 150); o[1] = u8(c[1] * k + f * 165); o[2] = u8(c[2] * k + 14 * dark + f * 200);
      } else memcpy(o, B(x, y), 3);
      if (t > .37f) {                                                // the cut glows
        const float d = fabsf(l) < fabsf(q) ? fabsf(l) : fabsf(q), g = clamp(1 - d / (t < .5f ? 9 : 5), 0, 1) * clamp((1 - t) * 2.4f, 0, 1);
        if (g > 0) { const float w = d < 1.2f ? 1 : g * g * .7f; o[0] = u8(o[0] + 170 * w); o[1] = u8(o[1] + 200 * w); o[2] = u8(o[2] + 255 * w); }
      }
    }
    if (t < .6f) for (int i = 0; i < 46; i++) {                      // rain
      const float s = 1.8f + rnd(m.seed + i * 3) * 1.4f; const int y = (int)(fmodf(rnd(m.seed + i * 3 + 1) + t * s * 2, 1) * (H + 8)) - 8, x = (int)(rnd(m.seed + i * 3 + 2) * (W + 20)) - y / 5;
      for (int k = 0; k < 5; k++) add(x - (k > 2), y + k, {70, 95, 135}, dark * .8f);
    }
  }

  void wave() {
    const float X = W + 22 - smooth(t) * (W + 118);
    const int run = (int)(t * 110);
    for (int y = 0; y < H; y++) {
      const float c = (y - H * .5f) / H, fx = X + 7 * sinf(y * .13f + t * 8) + (tex(y * 2, 11) - .5f) * 20 + c * c * 46, bx = fx + 66 + (tex(y * 3, 40) - .5f) * 26;
      for (int x = 0; x < W; x++) {
        if (x < fx) { copy(x, y, A(x, y)); if (x > fx - 5) put(x, y, {0, 20, 40}, .1f * (x - fx + 5)); continue; }
        const float u = (x - fx) / (bx - fx), foam = tex(x + run, y + run / 3);
        if (u >= 1) { copy(x, y, B(x, y)); if (u < 1.35f && foam > .5f + (u - 1)) put(x, y, {225, 245, 250}, .8f); continue; }      // lace left on the sand
        const float glint = tex(x * 2 - run, y * 2 + run / 2);
        C w = mixc({8, 62, 138}, {70, 205, 215}, u * u + glint * .3f);
        if (glint > .66f) w = mixc(w, {190, 245, 250}, (glint - .66f) * 4);
        const float white = clamp(1 - u / .16f, 0, 1) * (.45f + foam) + clamp((u - .8f) * 3, 0, 1) * (foam > .45f ? 1 : .1f);
        w = mixc(w, {245, 252, 255}, clamp(white * 1.4f, 0, 1));
        const int sx = (int)clamp(x + (foam - .5f) * 14, 0, W - 1);          // the old one still shows through the shallow
        const uint8_t *q = A(sx, y); copy(x, y, q);
        put(x, y, w, clamp(.62f + u * 1.6f + white, 0, 1));
      }
    }
    for (int i = 0; i < 26; i++) { const float y = rnd(m.seed + i) * H, j = fmodf(rnd(m.seed + i + 40) + t * 5, 1); add((int)(X - 2 - 16 * j * rnd(m.seed + i + 80)), (int)(y - 12 * sinf(j * 3.14f)), {200, 230, 255}, 1 - j); }
  }

  void campfire() {
    const float e = t, up = H + 12 - e * (H + 44);
    const int climb = (int)(t * 210);
    for (int x = 0; x < W; x++) {
      const float L = up + (tex(x, 20 + climb / 9) - .5f) * 26 + 3 * sinf(x * .3f + t * 20), tongue = 18 + 20 * tex(x * 2, climb / 3);
      for (int y = 0; y < H; y++) {
        const float d = L - y;                                       // > 0: above the burning line
        if (d > 0) {
          copy(x, y, A(x, y));
          const float hot = clamp(1 - d / 34, 0, 1);
          if (hot > 0) put(x, y, {60, 14, 0}, hot * .8f);
        } else copy(x, y, B(x, y));
        const float reach = d > 0 ? 1 - d / tongue : 1 + d / 13;
        float h = reach + (tex(x * 2, y * 2 + climb) - .5f) * 1.15f * (1.1f - reach * .4f);
        if (reach <= -.3f || h <= .1f) continue;
        if (h > 1.2f) h = 1.2f;
        const C c = h < .4f ? mixc({110, 8, 0}, {255, 74, 0}, h / .4f) : h < .8f ? mixc({255, 74, 0}, {255, 196, 40}, (h - .4f) / .4f) : mixc({255, 196, 40}, {255, 250, 200}, (h - .8f) / .4f);
        put(x, y, c, clamp(h * 2.6f, 0, 1));
      }
    }
    for (int i = 0; i < 24; i++) {                                   // sparks
      const float j = fmodf(rnd(m.seed + i) + t * (1.5f + rnd(m.seed + i + 30)), 1), y = up - j * 46;
      const int x = (int)(rnd(m.seed + i + 60) * W + 7 * sinf(j * 9 + i));
      put(x, (int)y, mixc({255, 230, 120}, {220, 40, 0}, j), 1 - j * j);
    }
  }

  void snow() {
    const C light = tint(0xF2F7FF), deep = {light.r * .66f, light.g * .74f, light.b * .9f};
    const bool melts = t > .56f;
    const float g = melts ? -9 + (t - .56f) / .44f * (H + 18) : H + 9 - powf(t / .56f, 1.35f) * (H + 18);
    for (int x = 0; x < W; x++) {
      const float s = g + (tex(x, 30) - .5f) * 20 + 3 * sinf(x * .11f + m.seed % 7);
      for (int y = 0; y < H; y++) {
        const float d = y - s;
        if (d < 0) { copy(x, y, melts ? B(x, y) : A(x, y)); if (d > -1) put(x, y, light, 1 + d); continue; }
        put(x, y, mixc(deep, light, clamp((d < 3 ? 1.f : .72f) + bump(x, y) * 1.6f, 0, 1)));
      }
    }
    for (int i = 0; i < 90; i++) {
      const float v = .9f + rnd(m.seed + i) * 1.1f, y = fmodf(rnd(m.seed + i + 200) + t * v * 1.5f, 1) * (H + 6) - 3, x = rnd(m.seed + i + 400) * W + 6 * sinf(t * 9 + i) + t * 18;
      const int ix = (int)x & 127; const float k = melts ? clamp((1 - t) * 4, 0, 1) : clamp(t * 6, 0, 1);
      put(ix, (int)y, light, k);
      if (i % 3 == 0) { put(ix + 1, (int)y, light, k * .8f); put(ix, (int)y + 1, light, k * .8f); if (r.edges) put(ix + 1, (int)y + 1, deep, k); }
    }
  }

  void base() { memcpy(out, b, N * 3); }
  // The old screen as a card: its middle, half its size, how round (0 a rectangle, 1 an egg), a lean.
  void card(float cx, float cy, float hw, float hh, float round, float lean, float shine) {
    const int y0 = (int)clamp(cy - hh - 1, 0, H), y1 = (int)clamp(cy + hh + 2, 0, H), x0 = (int)clamp(cx - hw - fabsf(lean) - 2, 0, W), x1 = (int)clamp(cx + hw + fabsf(lean) + 3, 0, W);
    for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) {
      const float ny = (y - cy) / hh, nx = (x - cx + lean * ny) / hw, ax = fabsf(nx), ay = fabsf(ny), q = sqrtf(nx * nx + ny * ny), in = mix(ax > ay ? ax : ay, q, round);
      if (in >= 1) continue;
      const float k = 1 - round * .35f * (1 - q * q);                  // a ball's middle comes closer
      const uint8_t *c = A((int)clamp((nx * k * .5f + .5f) * W, 0, W - 1), (int)clamp((ny * k * .5f + .5f) * H, 0, H - 1));
      const float l = 1 - shine * .55f * q * q, hx = nx + .38f, hy = ny + .42f, spot = clamp(1 - (hx * hx + hy * hy) * 9, 0, 1) * shine;
      put(x, y, {c[0] * l + 200 * spot, c[1] * l + 200 * spot, c[2] * l + 200 * spot}, clamp((1 - in) * (hw < hh ? hw : hh), 0, 1));
    }
  }
  void balloon() {
    base();
    const float e = smooth(t / .36f), v = clamp((t - .34f) / .66f, 0, 1), puff = 1 + .07f * sinf(t * 40) * (1 - e);
    const float hw = mix(66, 21, e) * puff, hh = mix(34, 25, e) * puff, cx = 64 + sinf(v * 8) * 13 * v, cy = 32 - 100 * v * v;
    if (e > .5f) {                                                   // its string trails behind
      const C s = {225, 225, 235};
      float px = cx, py = cy + hh;
      for (int i = 1; i <= 24; i++) { const float x = cx + sinf(i * .35f - t * 16) * i * .16f - cosf(v * 8) * v * i * .35f, y = cy + hh + i * (e - .5f) * 2; line(px, py, x, y, s); px = x; py = y; }
      line(cx - 2, cy + hh + 1, cx + 2, cy + hh + 1, s);
    }
    card(cx, cy, hw, hh, e, 0, e);
  }
  void eyes(float x, float y, float s, float look, bool shut) {
    for (int k = -1; k <= 1; k += 2) {
      const float ex = x + k * s * 1.25f;
      if (shut) { line(ex - s * .7f, y, ex + s * .7f, y, {20, 20, 30}); continue; }
      disc(ex, y, s + .8f, {15, 15, 25}); disc(ex, y, s, {255, 255, 255}); disc(ex + look * s * .42f, y + s * .15f, s * .5f, {10, 10, 20});
    }
  }
  void runs() {
    base();
    const float e = smooth(t / .28f), v = clamp((t - .44f) / .56f, 0, 1), go = v * v * (1.6f - .6f * v), step = v * 44;
    const float hop = v > 0 ? fabsf(sinf(step)) * 5 : t > .3f ? sinf(clamp((t - .32f) / .1f, 0, 1) * 3.14f) * 9 : 0;      // it looks round, jumps, and is off
    const float hw = mix(66, 23, e), hh = mix(34, 14, e) * (1 + .1f * sinf(step * 2) * (v > 0)), cx = mix(64, 42, e) + go * 122, cy = mix(32, 34, e) - hop, floor_ = 57;
    if (e > .6f) {
      const float leg = (e - .6f) * 2.5f;
      for (int x = -18; x <= 18; x++) put((int)(cx + x), (int)floor_ + 1, {0, 0, 0}, .45f * (1 - fabsf((float)x) / 19.f) * leg);
      for (int k = -1; k <= 1; k += 2) {
        const float sw = v > 0 ? sinf(step + (k > 0 ? 3.14f : 0)) : 0, hx = cx + k * 8, hy = cy + hh - 1, fx = hx + sw * 9, fy = mix(hy, floor_ - (sw > 0 && v > 0 ? 4 * sw : 0) - (v > 0 ? 0 : hop), leg), kx = (hx + fx) / 2 + 3, ky = (hy + fy) / 2;
        const C c = {250, 200, 60};
        line(hx, hy, kx, ky, c); line(kx, ky, fx, fy, c); line(hx + 1, hy, kx + 1, ky, c); line(kx + 1, ky, fx + 1, fy, c);
        line(fx, fy, fx + 5, fy, {235, 70, 50}); line(fx, fy - 1, fx + 4, fy - 1, {235, 70, 50});
      }
    }
    if (v > 0) for (int i = 0; i < 9; i++) { const float j = fmodf(i / 9.f + v * 4, 1); disc(cx - hw - 4 - j * 22, floor_ - j * 7 - rnd(i) * 3, 3.4f * (1 - j), {200, 195, 185}, .6f * (1 - j)); }
    card(cx, cy, hw, hh, .12f * e, v > 0 ? -5 * clamp(v * 5, 0, 1) : 0, 0);
    if (t > .14f) { const float s = smooth((t - .14f) / .12f) * 4.6f; eyes(cx + 5 * v, cy - 2, s, v > 0 ? 1 : t < .3f ? -1 : sinf(t * 40), t > .30f && t < .33f); }
  }
  void butterfly() {
    base();
    const float e = smooth(t / .32f), v = clamp((t - .3f) / .7f, 0, 1), flap = mix(1, .28f + .72f * fabsf(cosf(t * 26)), e);
    const float hw = mix(66, 27, e), hh = mix(34, 21, e), cx = 64 + 46 * sinf(v * 4.4f) * v + 30 * v * v, cy = 32 + 9 * sinf(v * 9) - 74 * v * v;
    for (int y = (int)clamp(cy - hh - 1, 0, H); y < (int)clamp(cy + hh + 2, 0, H); y++) for (int x = (int)clamp(cx - hw - 1, 0, W); x < (int)clamp(cx + hw + 2, 0, W); x++) {
      const float nx = (x - cx) / (hw * flap), ny = (y - cy - fabsf(x - cx) * (1 - flap) * .35f) / hh, ax = fabsf(nx);
      if (ax >= 1 || fabsf(ny) >= 1) continue;
      const float u1 = (ax - .53f) / .47f, v1 = (ny + .38f) / .60f, u2 = (ax - .40f) / .36f, v2 = (ny - .50f) / .48f, w = fminf(u1 * u1 + v1 * v1, u2 * u2 + v2 * v2), in = mix(0, w, e);
      if (in >= 1) continue;
      const uint8_t *c = A((int)((nx * .5f + .5f) * (W - 1)), (int)((ny * .5f + .5f) * (H - 1)));
      const float l = mix(1, .55f + .45f * flap, e), rim = in > .74f ? .25f : 1;
      put(x, y, {c[0] * l * rim, c[1] * l * rim, c[2] * l * rim});
    }
    if (e > .4f) {
      const C c = {30, 22, 26};
      for (int k = 0; k < 2; k++) line(cx + k, cy - 9 * e, cx + k, cy + 10 * e, c);
      line(cx, cy - 9, cx - 5, cy - 16, {240, 220, 170}); line(cx + 1, cy - 9, cx + 6, cy - 16, {240, 220, 170});
      for (int i = 0; i < 16; i++) { const float j = fmodf(i / 16.f + t * 2, 1); add((int)(cx + (rnd(i) - .5f) * 40), (int)(cy + 8 + j * 30), rgb(i & 1 ? 0xFFE080 : 0xFF90E0), (1 - j) * e); }
    }
  }
  void smoke() {
    const int rise = (int)(t * 95);
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
      const float u = clamp((t * 1.55f - .55f * (1 - (float)y / H) - .12f * tex(x, 5)) / .95f, 0, 1);      // it catches below and goes up
      if (u <= 0) { copy(x, y, A(x, y)); continue; }
      copy(x, y, B(x, y));
      if (u >= 1) continue;
      const float n1 = tex(x + 13, y + rise) - .5f, n2 = tex(x + 70, y + rise * 2) - .5f;
      const float sx = x + n1 * 90 * u, sy = y + 34 * u + n2 * 40 * u;
      if (sx < 0 || sx >= W || sy < 0 || sy >= H + 20) continue;
      const uint8_t *c = A((int)sx, sy >= H ? H - 1 : (int)sy);
      const float l = c[0] * .3f + c[1] * .59f + c[2] * .11f, g = 58 + l * .62f + n2 * 90, k = clamp(u * 2.4f, 0, 1);
      put(x, y, mixc({(float)c[0], (float)c[1], (float)c[2]}, {g * .96f, g, g * 1.08f}, k), clamp((1 - u) * 2.2f + (n1 + n2) * 2.4f * u, 0, 1) * clamp((1 - u) * 4, 0, 1));
    }
  }
  void wand() {
    const float q = clamp(t / .9f, 0, 1), X = -16 + q * (W + 40), Y = 32 + 22 * sinf(q * 8.5f);
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
      const float d = X - 4 - fabsf(y - Y) * .45f - (tex(x, y) - .5f) * 16 - x;      // > 0: it has been here
      copy(x, y, d > 0 ? B(x, y) : A(x, y));
      if (d > 0 && d < 34) {
        const float k = 1 - d / 34, p = rnd((uint32_t)(y * W + x) + (uint32_t)(t * 24) * 7919);
        if (d < 4) put(x, y, {255, 236, 170}, (1 - d / 4) * .8f);
        if (p > 1 - .16f * k) add(x, y, rgb(p * 97 - floorf(p * 97) < .5f ? 0xFFD860 : 0xFF9CF0), k * 1.2f);
      }
    }
    for (int i = 0; i < 40; i++) {                                   // stardust falls from it
      const float j = fmodf(rnd(m.seed + i) + t * 2.6f, 1), w = clamp(q - j * .2f, 0, 1);
      add((int)(-16 + w * (W + 40) + (rnd(m.seed + i + 99) - .5f) * 16 * j), (int)(32 + 22 * sinf(w * 8.5f) + j * j * 34), rgb(i % 3 ? 0xFFE27A : 0xB0F0FF), 1 - j);
    }
    const float s = 9 + 2 * sinf(t * 50);
    for (int y = -11; y <= 11; y++) for (int x = -11; x <= 11; x++) { const float ax = fabsf((float)x), ay = fabsf((float)y), d = sqrtf(ax) + sqrtf(ay), k = clamp((sqrtf(s) + .3f - d) * 1.6f, 0, 1) + clamp(1 - hypotf(x, y) / 9, 0, 1) * .5f; if (k > 0) add((int)X + x, (int)Y + y, {255, 244, 190}, k); }
  }
  void curtain() {
    const C red = tint(0xD01830);
    const bool shut = t < .48f;
    const float e = shut ? smooth(t / .42f) : 1 - smooth((t - .56f) / .44f), edge = e * 65;
    for (int y = 0; y < H; y++) {
      const float belly = 5 * sinf(y * .035f + 1.2f) * (1 - e) + 1.5f * sinf(y * .2f + t * 14) * (1 - e), L = edge - belly;
      for (int x = 0; x < W; x++) {
        const int d = x < W / 2 ? x : W - 1 - x;
        if (d >= L) { copy(x, y, shut ? A(x, y) : B(x, y)); if (d < L + 4) put(x, y, {0, 0, 0}, .55f * (1 - (d - L) / 4)); continue; }
        const float u = d / (L + .01f) * 65, f = .5f + .5f * sinf(u * .62f + .7f * sinf(y * .05f)), g = .22f + .78f * f * f;      // folds: they draw together as it opens
        if (L - d < 2.2f) put(x, y, {250 * (.6f + .4f * f), 190 * (.6f + .4f * f), 70}); else put(x, y, {red.r * g + 30 * f * f * f, red.g * g, red.b * g});
        if (y < 7) put(x, y, y == 6 ? C{250, 190, 70} : C{red.r * .8f, red.g * .8f, red.b * .8f}, .9f);
      }
    }
  }
  void twister() {
    const auto axis = [&](float y, float at) { return -34 + at * (W + 84) + 7 * sinf(y * .075f + at * 13); };
    const auto wide = [](float y) { return 3 + (H - y) * (H - y) / H * .42f; };
    base();
    const int Z = 4;
    for (int pass = 0; pass < 2; pass++) {
      for (int k = 0; k < 512; k++) {
        const int bx = k % 32 * Z, by = k / 32 * Z;
        const float r1 = rnd(m.seed + k * 2), r2 = rnd(m.seed + k * 2 + 1), tp = (bx + 34 - 10 - 26 * r1) / (W + 84), u = (t - tp) / .42f;
        float x = bx, y = by, l = 1; bool front = true; int z = Z;
        if (u <= 0) { if (pass) continue; for (int j = 0; j < Z; j++) memcpy(out + ((by + j) * W + bx) * 3, A(bx, by + j), Z * 3); continue; }
        if (u >= 1) continue;
        const float yy = by - u * u * (H + 24 + 20 * r2), in = smooth(u * 2.6f), turn = r1 * TAU + u * (16 + 8 * r2), rad = wide(clamp(yy, 0, H)) + 3 + 7 * r2, cx = axis(yy, t);
        x = mix(bx, cx + cosf(turn) * rad, in); y = yy + sinf(turn) * rad * .2f * in; front = sinf(turn) > 0; l = front ? 1.1f : .55f; z = r2 > .5f ? 3 : 2;
        if (front != (pass == 1)) continue;
        for (int j = 0; j < z; j++) for (int i = 0; i < z; i++) { const uint8_t *c = A(bx + i, by + j); put((int)x + i, (int)y + j, {c[0] * l, c[1] * l, c[2] * l}); }
      }
      if (pass) break;
      const int spin = (int)(t * 420);
      for (int y = 0; y < H; y++) {
        const float cx = axis(y, t), w = wide(y);
        for (int x = (int)(cx - w - 1); x <= (int)(cx + w + 1); x++) {
          const float nx = (x - cx) / w;
          if (nx <= -1 || nx >= 1) continue;
          const float round = sqrtf(1 - nx * nx), p = tex((int)(nx * 26 * (1.6f - round * .6f)) - spin + y * 2, y * 2), g = (.35f + .65f * round) * (.45f + .95f * p);
          put(x, y, {150 * g, 142 * g, 138 * g}, clamp(round * 1.5f, 0, .93f));
        }
      }
      const float fx = axis(H, t);
      for (int i = 0; i < 16; i++) { const float j = fmodf(rnd(i) + t * 6, 1), s = (i & 1) * 2 - 1; disc(fx + s * j * 24, H - 2 - 9 * sinf(j * 3.1f) * rnd(i + 20), 4 * (1 - j) + 1, {165, 150, 130}, .5f * (1 - j)); }
    }
  }

  // ---- a lens: the light of a bright point spreads into a disc of its own
  // Whole numbers: the light is squared before and rooted after, so that the bright points win.
  static uint8_t root(uint32_t v) { uint32_t r = 0, bit_ = 1u << 14; while (bit_ > v) bit_ >>= 2; while (bit_) { if (v >= r + bit_) { v -= r + bit_; r = (r >> 1) + bit_; } else r >>= 1; bit_ >>= 2; } return (uint8_t)(r > 255 ? 255 : r); }
  static void boxed(const uint16_t *v, uint16_t *o, int n, int q) {   // the mean of 2q+1 points, one colour
    uint32_t s = v[0] * (uint32_t)(q + 1); for (int i = 1; i <= q; i++) s += v[i < n ? i : n - 1];
    const uint32_t k = 65536 / (2 * q + 1);
    for (int i = 0; i < n; i++) { o[i] = (uint16_t)((s >> 4) * k >> 12); s += v[i + q + 1 < n ? i + q + 1 : n - 1]; s -= v[i - q > 0 ? i - q : 0]; }
  }
  void blurred(float q) {
    const int n = (int)(q + .5f);
    if (n < 1) return;
    uint16_t v[W], w[W];
    const int q2 = (n + 1) / 2;
    for (int y = 0; y < H; y++) for (int c = 0; c < 3; c++) {
      uint8_t *o = out + y * W * 3 + c;
      for (int i = 0; i < W; i++) v[i] = o[i * 3] * o[i * 3];
      boxed(v, w, W, n); boxed(w, v, W, q2);
      for (int i = 0; i < W; i++) o[i * 3] = root(v[i]);
    }
    for (int x = 0; x < W; x++) for (int c = 0; c < 3; c++) {
      uint8_t *o = out + x * 3 + c;
      for (int i = 0; i < H; i++) v[i] = o[i * W * 3] * o[i * W * 3];
      boxed(v, w, H, n); boxed(w, v, H, q2);
      for (int i = 0; i < H; i++) o[i * W * 3] = root(v[i]);
    }
  }
  void focus() {
    const float k = smooth((t - .42f) / .14f);
    { const int z = (int)(k * 256); for (int i = 0; i < N * 3; i++) out[i] = (uint8_t)(a[i] + ((b[i] - a[i]) * z >> 8)); }
    blurred(t < .46f ? 12 * smooth(t / .46f) : t < .78f ? 12 * (1 - smooth((t - .46f) / .32f)) : 3.2f * sinf((t - .78f) / .22f * 3.1416f) * (1 - (t - .78f) * 2));      // past the sharp point and back, as a lens hunts
  }

  // ---- the big ones
  void whiter(float k) { if (k > 0) for (int i = 0; i < N * 3; i++) out[i] = u8(out[i] + (255 - out[i]) * (k > 1 ? 1 : k)); }
  void meteor() {
    const float hit = .36f, ex = 70, ey = 44; const uint32_t f = now(50);
    if (t < hit) {
      const float u = t / hit, x = mix(150, ex, u * u), y = mix(-34, ey, u * u), glow = u * u;
      const int shake = u > .5f ? (int)((rnd(f) - .5f) * 6 * u) : 0;
      for (int v = 0; v < H; v++) for (int h = 0; h < W; h++) {
        const uint8_t *c = A((h + shake) & 127, v); const float d = hypotf(h - x, v - y), g = clamp(1 - d / 60, 0, 1) * glow;
        put(h, v, {c[0] * (1 - .55f * u) + 210 * g, c[1] * (1 - .6f * u) + 95 * g, c[2] * (1 - .5f * u) + 20 * g});
      }
      for (int i = 46; i >= 0; i--) { const float j = i / 46.f, w = (1 - j) * (6 + 5 * u); disc(x + 68 * j + (rnd(f + i) - .5f) * 7 * j, y - 66 * j + (rnd(f + i + 60) - .5f) * 7 * j, w, mixc({255, 230, 120}, {230, 40, 0}, j), .5f * (1 - j)); }
      disc(x, y, 6 + 4 * u, {120, 60, 30}); disc(x - 1.5f, y + 1.5f, 5 + 3 * u, {255, 248, 215});
      return;
    }
    const float u = (t - hit) / (1 - hit), R = 175 * powf(u, .62f), quake = (1 - u) * (1 - u) * 7;
    const int sx = (int)((rnd(f) - .5f) * quake), sy = (int)((rnd(f + 1) - .5f) * quake);
    for (int v = 0; v < H; v++) for (int h = 0; h < W; h++) {
      const float dx = h - ex, dy = (v - ey) * 1.3f, d = hypotf(dx, dy) + .01f, q = d - R - (tex(h, v) - .5f) * 14, bend = q > -14 && q < 14 ? cosf(q * .112f) * 15 * (1 - u) : 0;
      const int x = (int)clamp(h + sx - dx / d * bend, 0, W - 1), y = (int)clamp(v + sy - dy / d * bend, 0, H - 1);
      const uint8_t *c = q < 0 ? B(x, y) : A(x, y); const float hot = q < 0 ? clamp(1 + q / 42, 0, 1) * (1 - u) : 0, ring = clamp(1 - fabsf(q) / 6, 0, 1) * (1 - u * .7f);
      put(h, v, {c[0] + 330 * hot + 255 * ring, c[1] + 130 * hot + 220 * ring, c[2] + 20 * hot + 150 * ring});
    }
    for (int i = 0; i < 80; i++) {                                   // what it threw up
      const float an = -3.1416f * rnd(m.seed + i), sp = 45 + 130 * rnd(m.seed + i + 100), x = ex + cosf(an) * sp * u * 1.3f, y = ey + sinf(an) * sp * u * 1.2f + 120 * u * u, k = 1 - u;
      disc(x, y, .8f + 2.2f * rnd(m.seed + i + 200) * k, mixc({130, 40, 10}, {255, 235, 150}, k), k * 1.6f);
    }
    whiter(1.15f - u * 6);
  }
  void hyper() {                                                     // the stars draw out, a tunnel of light, and we are there
    const float k = clamp(t / .4f, 0, 1), jump = .72f;
    if (t < jump) {
      const float z = 1 + k * k * k * 5, dark = 1 - smooth((t - .16f) / .26f);
      for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        float c[3] = {};
        if (dark > 0) for (int s = 0; s < 3; s++) { const float q = z * (1 + s * .16f * k); const uint8_t *p = A((int)(63.5f + (x - 63.5f) / q), (int)(31.5f + (y - 31.5f) / q)); for (int i = 0; i < 3; i++) c[i] += p[i] * dark / 3; }
        const float d = hypotf(x - 64, y - 32), g = clamp(1 - d / 40, 0, 1) * smooth((t - .3f) / .3f);
        put(x, y, {c[0] + 40 * g, c[1] + 80 * g, c[2] + 190 * g});
      }
      for (int i = 0; i < 150; i++) {
        const float an = rnd(m.seed + i) * TAU, sp = .5f + rnd(m.seed + i + 200), j = fmodf(rnd(m.seed + i + 400) + t * t * 5 * sp, 1), d0 = 4 + j * j * 84, d1 = d0 + 2 + k * k * 44 * j, co = cosf(an), si = sinf(an);
        const C c = i % 5 == 0 ? C{255, 190, 240} : i % 3 ? C{170, 205, 255} : C{255, 255, 255};
        const float w = clamp(t * 8, 0, 1) * (.35f + .65f * j);
        for (float d = d0; d < d1 && d < 80; d += 1) add((int)(64 + co * d), (int)(32 + si * d), c, w * (.3f + .7f * (d - d0) / (d1 - d0)));
      }
      whiter((t - jump + .07f) / .07f);
      return;
    }
    const float u = (t - jump) / (1 - jump), z = mix(.25f, 1, 1 - powf(1 - u, 4));
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) { const int sx = (int)(64 + (x - 63.5f) / z), sy = (int)(32 + (y - 31.5f) / z); if (sx >= 0 && sy >= 0 && sx < W && sy < H) copy(x, y, B(sx, sy)); else put(x, y, {20, 40, 110}); }
    whiter(1 - u * 2.6f);
  }
  void saucer(float x, float y, float s, int lamp) {
    disc(x, y - 5 * s, 6.5f * s, {90, 220, 240}); disc(x - 2 * s, y - 7 * s, 2.2f * s, {225, 255, 255});
    for (int v = (int)(-5 * s); v <= (int)(5 * s); v++) for (int h = (int)(-20 * s); h <= (int)(20 * s); h++) {
      const float q = h * h / (400 * s * s) + v * v / (24 * s * s); if (q > 1) continue;
      const float l = .45f + .5f * (1 - (v + 5 * s) / (10 * s)) + .25f * clamp(1 - fabsf(h + 6 * s) / (7 * s), 0, 1); put((int)x + h, (int)y + v, {185 * l, 195 * l, 215 * l});
    }
    static const uint32_t L[3] = {0xFF3040, 0xFFE040, 0x40FF80};
    for (int i = -3; i <= 3; i++) disc(x + i * 5 * s, y + 1.6f * s, 1.3f * s, rgb(L[(i + 3 + lamp) % 3]));
  }
  void ufo() {
    const float in = smooth(t / .2f), away = clamp((t - .72f) / .28f, 0, 1), x = 64 + (1 - in) * -96 + away * away * 130 + 3 * sinf(t * 24), y = 11 + 2 * sinf(t * 31) - away * away * 44, lift = clamp((t - .3f) / .38f, 0, 1), beam = smooth((t - .2f) / .08f) * (1 - smooth((t - .69f) / .05f));
    if (lift <= 0) memcpy(out, a, N * 3);
    else { base(); if (lift < 1) { const float e = smooth(lift), s = 1 - e * .93f; card(64 + 3 * sinf(t * 50) * e, mix(32, 15, e * e), 64 * s + 1, 32 * s + 1, e * .5f, 9 * sinf(t * 38) * e, 0); } }
    if (beam > 0) for (int v = (int)y + 4; v < H; v++) {
      if (v < 0) continue;
      const float w = 9 + (v - y) * 1.05f, wave_ = .75f + .25f * sinf(v * .55f + t * 90);
      for (int h = (int)clamp(x - w, 0, W); h < (int)clamp(x + w, 0, W); h++) { const float e = 1 - fabsf(h - x) / w; add(h, v, {110, 255, 170}, beam * wave_ * clamp(e * 2.5f, 0, 1) * .42f); }
    }
    saucer(x, y, 1, (int)(t * 40));
  }
  void jaws() {
    const bool shut = t < .40f;
    const float e = shut ? powf(t / .40f, 2.4f) : t < .54f ? 1 : 1 - smooth((t - .54f) / .4f), reach = -16 + e * 50; const uint32_t f = now(50);
    const float q = t > .40f && t < .56f ? 1 - (t - .40f) / .16f : 0; const int sx = (int)((rnd(f) - .5f) * 14 * q), sy = (int)((rnd(f + 1) - .5f) * 10 * q);
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
      const int h = x + sx, v = y + sy;
      const auto side = [&](bool top) -> bool {
        const float arch = (h - 64) * (h - 64) * .0052f, d = top ? v : H - 1 - v, gum = reach - 10 + arch * (1.1f - e * .8f), tw = top ? 14 : 14, ph = fmodf(h + (top ? 0 : 7) + 280, tw) / tw, spike = 14 * (1 - fabsf(2 * ph - 1)), tip = gum + spike;
        if (d >= tip) return false;
        if (d > gum) { const float l = .72f + .28f * (1 - ph) - .25f * clamp((gum + 3 - d) / 3, 0, 1); put(x, y, {255 * l, 252 * l, 238 * l}); return true; }
        const float in = gum - d;
        if (in < 5) { put(x, y, mixc({225, 60, 75}, {120, 14, 34}, in / 5)); return true; }
        const float n = tex(h * 2, v * 2); const C skin = top ? mixc({70, 92, 120}, {38, 52, 78}, clamp(in / 26, 0, 1)) : mixc({205, 214, 222}, {140, 152, 168}, clamp(in / 26, 0, 1)); const float g = .85f + n * .3f;
        put(x, y, {skin.r * g, skin.g * g, skin.b * g}); return true;
      };
      if (side(true) || side(false)) continue;
      const uint8_t *c = shut ? A(x, y) : B(x, y); const float l = shut ? 1 - .6f * e : 1 - .75f * e; put(x, y, {c[0] * l, c[1] * l, c[2] * l});
    }
    if (reach > 14) for (int k = -1; k <= 1; k += 2) { const float ey = reach - 24 - sy, ex = 64 + k * 34 - sx; disc(ex, ey, 4.2f, {250, 235, 120}); disc(ex + k * -.8f, ey + .6f, 1.9f, {10, 6, 10}); }
  }
  void salute() {
    static const uint32_t K[6] = {0xFF4060, 0x40E0FF, 0xFFD040, 0xB060FF, 0x60FF80, 0xFF80D0}; const float X[5] = {34, 94, 62, 16, 112}, Y[5] = {22, 26, 16, 40, 38};
    const float night = 1 - .72f * smooth(t / .18f);
    float at[5], U[5], Q[5]; for (int i = 0; i < 5; i++) { at[i] = .20f + i * .115f; U[i] = (t - at[i]) / .34f; Q[i] = U[i] > 0 ? 82 * powf(U[i], .55f) : 0; }
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
      float in = -99, heat = 0; C tone = {0, 0, 0};
      for (int i = 0; i < 5; i++) { const float u = U[i]; if (u <= 0) continue; const float d = hypotf(x - X[i], y - Y[i]) + (tex(x + i * 20, y) - .5f) * 9, q = Q[i] - d; if (q > 6 && u > .2f) { in = in > q ? in : q; continue; } if (q > in) in = q; const float g = clamp(1 - fabsf(q) / 5, 0, 1) * clamp(1.2f - u, 0, 1) + clamp(1 - u * 5, 0, 1) * clamp(1 - d / 60, 0, 1); if (g > heat) { heat = g; tone = rgb(K[i]); } }
      const uint8_t *c = in > 0 ? B(x, y) : A(x, y); const float l = in > 0 ? 1 : night; put(x, y, {c[0] * l + tone.r * heat, c[1] * l + tone.g * heat, c[2] * l + tone.b * heat});
    }
    for (int i = 0; i < 5; i++) {
      const float u = (t - at[i]) / .34f;
      if (u > -.55f && u < 0) { const float j = 1 + u / .55f; for (int s = 0; s < 9; s++) { const float w = j - s * .035f; if (w > 0) add((int)(X[i] + 3 * sinf(w * 12) * (1 - w)), (int)(mix(H + 4, Y[i], 1 - (1 - w) * (1 - w))), {255, 220, 150}, 1 - s / 9.f); } }
      if (u <= 0 || u >= 1) continue;
      for (int p = 0; p < 56; p++) {
        const float an = p * TAU / 28 + rnd(m.seed + i), sp = (p & 1 ? 42 : 25) * (.85f + .3f * rnd(m.seed + p + i * 60)), d = sp * (1 - (1 - u) * (1 - u));
        for (int s = 0; s < 4; s++) { const float w = d - s * 2.2f * (1 - u); if (w > 0) add((int)(X[i] + cosf(an) * w), (int)(Y[i] + sinf(an) * w + 16 * u * u), s ? rgb(K[(i + (p & 1) * 2) % 6]) : C{255, 255, 235}, (1 - u) * (1 - s * .22f) * ((p + (int)(t * 60)) % 5 ? 1 : 1.6f)); }
      }
    }
  }
  void kaleido() {
    const float k = sinf(t * 3.1416f), e = smooth(k * 1.25f), turn = t * 5, mid = smooth((t - .4f) / .2f), co = cosf(turn), si = sinf(turn);
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
      const float px = x - 63.5f, py = y - 31.5f; float u = px, v = py;
      u = fabsf(u); v = fabsf(v);                                    // mirrors: twice across, then by 60 degrees
      float d = u * .5f - v * .866f; if (d < 0) { u -= 2 * d * .5f; v += 2 * d * .866f; }
      d = u * -.5f + v * .866f; if (d > 0) { u += d; v -= 1.732f * d; }
      v = fabsf(v);
      const float ru = (u * co - v * si) * (1.3f - .5f * e) + 20 * sinf(turn), rv = (u * si + v * co) * (1.3f - .5f * e);
      int sx = (int)(63.5f + mix(px, ru, e)), sy = (int)(31.5f + mix(py, rv, e));
      sx = sx < 0 ? -sx : sx; sx = sx % 254; if (sx > 127) sx = 254 - sx; sy = sy < 0 ? -sy : sy; sy = sy % 126; if (sy > 63) sy = 126 - sy;
      const uint8_t *p = A(sx, sy), *q = B(sx, sy); const float g = 1 + .7f * e, shine = 60 * e * clamp(1 - hypotf(px, py) / 26, 0, 1);
      put(x, y, {mix(p[0], q[0], mid) * g + shine, mix(p[1], q[1], mid) * g + shine, mix(p[2], q[2], mid) * g + shine});
    }
  }
  void ghost(float x, float y, uint32_t c, float dir, int foot) {
    for (int v = -9; v <= 9; v++) for (int h = -8; h <= 8; h++) { if (v < 0 && h * h + (v + 1) * (v + 1) > 66) continue; if (v > 6 && ((h + 8 + foot * 3) / 3) % 2 == 0) continue; put((int)x + h, (int)y + v, rgb(c)); }
    for (int k = -1; k <= 1; k += 2) { disc(x + k * 3.6f + dir, y - 2, 2.6f, {255, 255, 255}); disc(x + k * 3.6f + dir * 2, y - 2, 1.3f, {20, 40, 200}); }
  }
  void munch() {                                                     // two rows, there and back, and those who are after it
    const float all = 2 * (W + 60), s = t * all; const bool second = s > all / 2; const float along = second ? s - all / 2 : s, dir = second ? -1 : 1, x = second ? W + 18 - along : along - 18, y = second ? 48 : 16;
    for (int v = 0; v < H; v++) for (int h = 0; h < W; h++) { const bool gone = v < 32 ? second || h < x : second && h > x; copy(h, v, gone ? B(h, v) : A(h, v)); }
    const float open = .15f + .75f * fabsf(sinf(t * 62));
    for (int v = -17; v <= 17; v++) for (int h = -17; h <= 17; h++) {
      const float d = hypotf(h, v); if (d > 16.6f) continue;
      const float f = h * dir; if (f > 0 && fabsf((float)v) < f * open) { if ((int)x + h >= 0) continue; }
      const float l = .82f + .25f * clamp(1 - hypotf(h + 5, v + 7) / 16, 0, 1); put((int)x + h, (int)y + v, {255 * l, 214 * l, 20 * l}, clamp(16.6f - d, 0, 1));
    }
    disc(x + 2 * dir, y - 9, 2.2f, {15, 10, 10});
    static const uint32_t G[3] = {0xFF2020, 0xFF90D0, 0x20E0F0};
    for (int i = 0; i < 3; i++) ghost(x - dir * (31 + i * 20), y + 1.5f * sinf(t * 70 + i * 2), G[i], dir, (int)(t * 40 + i) & 1);
  }
  void dragon() {
    const float hx = -26 + t * (W + 150); const auto path = [&](float x) { return 31 + 15 * sinf(x * .052f + 1 + t * 2.4f); }; const uint32_t f = now(50);
    const float hy = path(hx), burn = hx + 30;                       // its breath goes before it
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
      const float d = burn - 8 + (tex(x * 2, y * 2 + (int)(t * 160)) - .5f) * 34 - x;
      copy(x, y, d > 0 ? B(x, y) : A(x, y));
      if (d > -9 && d < 16) put(x, y, d < 0 ? C{50, 10, 0} : mixc({255, 200, 60}, {230, 40, 0}, d / 16), d < 0 ? 1 + d / 9 : 1 - d / 17);
    }
    for (int i = 0; i < 70; i++) { const float j = fmodf(rnd(m.seed + i) + t * 9, 1), w = 1.5f + j * 8; disc(hx + 13 + j * 44, hy + 3 + (rnd(f + i) - .5f) * 20 * j, w * .6f, j < .4f ? mixc({255, 255, 215}, {255, 190, 40}, j / .4f) : mixc({255, 190, 40}, {200, 25, 0}, (j - .4f) / .6f), .62f * (1 - j * .8f)); }
    for (int i = 60; i >= 0; i--) {                                  // the body from the tail on, scales, a crest
      const float x = hx - i * 2.1f, y = path(x), w = i > 44 ? 7 * (61 - i) / 17.f : i < 8 ? 6 + i * .2f : 7.4f; const bool ring = i % 4 < 2;
      if (x < -12 || x > W + 12) continue;
      if (i % 5 == 0) { line(x, y - w, x - 4, y - w - 5, {255, 200, 50}); line(x + 1, y - w, x - 3, y - w - 5, {255, 160, 30}); }
      disc(x, y, w, ring ? C{190, 18, 26} : C{232, 44, 34}); disc(x, y + w * .45f, w * .45f, ring ? C{240, 180, 60} : C{255, 214, 110}); disc(x - 1, y - w * .45f, w * .22f, {255, 130, 90});
      if (i == 14 || i == 38) { const float s = 5 * sinf(t * 40 + i); line(x, y + w - 1, x + s, y + w + 6, {200, 26, 26}); line(x + 1, y + w - 1, x + 1 + s, y + w + 6, {200, 26, 26}); line(x + s, y + w + 6, x + s + 4, y + w + 7, {255, 220, 120}); }
    }
    for (int k = 0; k < 2; k++) { line(hx - 2 + k * 4, hy - 7, hx - 12 + k * 4, hy - 16, {255, 225, 140}); line(hx - 1 + k * 4, hy - 7, hx - 11 + k * 4, hy - 16, {255, 190, 80}); }
    disc(hx, hy, 9, {214, 30, 30}); disc(hx + 9, hy - 2, 5.5f, {232, 50, 38}); disc(hx + 7, hy + 6, 3.6f, {190, 20, 24});
    line(hx + 6, hy + 3, hx + 15, hy + 1, {255, 235, 150}); for (int k = 0; k < 3; k++) line(hx + 7 + k * 3, hy + 2, hx + 7 + k * 3, hy + 4, {255, 255, 255});
    disc(hx + 2, hy - 4, 3.2f, {255, 240, 90}); disc(hx + 3, hy - 4, 1.3f, {10, 10, 10}); put((int)hx + 13, (int)hy - 5, {60, 0, 0});
    for (int k = 0; k < 2; k++) { float px = hx + 12, py = hy; for (int i = 1; i < 14; i++) { const float x = hx + 12 - i * 2, y = hy + (k ? 6 : -1) + 4 * sinf(i * .5f + t * 30 + k); line(px, py, x, y, {255, 210, 90}); px = x; py = y; } }
  }

  // ---- an old television
  uint32_t now(int perRun) const { return m.seed + (uint32_t)(t * perRun) * 9176u; }
  float hiss(int x, int y, uint32_t f) const { return rnd(f + (uint32_t)(y * W + x / 2)); }      // snow on the tube: grains two points wide
  void tube(int x, int y, const uint8_t *c, float snow, uint32_t f, float gain) {
    const float s = snow > 0 ? hiss(x, y, f) * 235 : 0, l = (y & 1 ? .78f : 1.06f) * gain;
    put(x, y, {mix(c[0], s, snow) * l, mix(c[1], s, snow) * l, mix(c[2], s * 1.05f, snow) * l});
  }
  void vhold() {                                                     // the picture rolls, tears aside, drowns in snow, and is caught again
    const uint32_t f = now(60);
    const float k = 1 - fabsf(2 * t - 1), turns = t < .5f ? 5 * powf(t * 2, 2.2f) : 5 + 5 * (1 - powf(2 - t * 2, 2.2f)), roll = (turns - floorf(turns)) * (H + 9);
    const float snow = clamp(k * 1.7f - .75f, 0, .92f), strength = smooth(k * 5);
    for (int y = 0; y < H; y++) {
      int v = (int)(y + roll) % (H + 9);
      const float pull = strength * (k * 26 * sinf(y * .11f + t * 31) * sinf(t * 17) + (rnd(f + y / 5 * 77) > 1 - .3f * k ? (rnd(f + y / 5) - .5f) * 60 * k : 0) + (v < 7 ? (7 - v) * 3.5f * k : 0));
      for (int x = 0; x < W; x++) {
        static const uint8_t black[3] = {6, 6, 9};
        const int sx = (int)(x + pull);
        const uint8_t *s = t < .5f ? a : b;
        if (v >= H || sx < 0 || sx >= W) { tube(x, y, black, snow * .8f + (v >= H ? .12f : 0), f, 1); continue; }
        const int red = sx - (int)(3 * k * strength), blue = sx + (int)(3 * k * strength);
        const uint8_t c[3] = {s[(v * W + (red < 0 ? 0 : red)) * 3], s[(v * W + sx) * 3 + 1], s[(v * W + (blue >= W ? W - 1 : blue)) * 3 + 2]};
        if (strength < .02f) copy(x, y, c); else tube(x, y, c, snow, f, 1);
      }
    }
  }
  static C bars(int x, int y) {                                      // the colour bars every set was adjusted by
    static const uint32_t top[7] = {0xBFBFBF, 0xBFBF00, 0x00BFBF, 0x00BF00, 0xBF00BF, 0xBF0000, 0x0000BF}, mid[7] = {0x0000BF, 0x131313, 0xBF00BF, 0x131313, 0x00BFBF, 0x131313, 0xBFBFBF};
    const int k = x * 7 / W;
    if (y < 42) return rgb(top[k]);
    if (y < 48) return rgb(mid[k]);
    return rgb(x < 23 ? 0x00214C : x < 46 ? 0xFFFFFF : x < 69 ? 0x32006A : x > 91 && x < 97 ? 0x0A0A0A : x > 96 && x < 103 ? 0x202020 : 0x131313);
  }
  void testcard() {
    const uint32_t f = now(60);
    const bool card = t > .16f && t < .74f;
    const float edge = t < .45f ? fabsf(t - .16f) : fabsf(t - .74f), snow = clamp(1.05f - edge / .09f, 0, 1), slip = card ? clamp(1 - (t - .16f) / .12f, 0, 1) : 0;
    const int up = (int)(slip * slip * 90);
    for (int y = 0; y < H; y++) {
      const float pull = snow * (rnd(f + y / 4 * 31) - .5f) * 50;
      for (int x = 0; x < W; x++) {
        const int sx = (int)clamp(x + pull, 0, W - 1);
        if (!card) { if (snow <= 0) copy(x, y, t < .5f ? A(x, y) : B(x, y)); else tube(x, y, t < .5f ? A(sx, y) : B(sx, y), snow, f, 1); continue; }
        const int v = (y + up) % H; C c = bars(sx, v);
        const float ring = fabsf(hypotf(x - 63.5f, v - 31.5f) - 28);
        if (ring < 1) c = mixc(c, {255, 255, 255}, 1 - ring * .7f);
        if ((x == 63 || x == 64) && v > 12 && v < 52) c = mixc(c, {255, 255, 255}, .55f);
        const uint8_t q[3] = {u8(c.r), u8(c.g), u8(c.b)};
        tube(x, y, q, snow, f, 1.1f);
      }
    }
  }

  // ---- a film projector. The strip: frames of 64 lines, 6 between them, holes at both sides
  static const int STEP = 70;
  void strip(float p, float jx, int last, float old, float fast) {
    const uint32_t f = now(48);
    const float lamp = 1 + old * (.16f * rnd(f) - .10f), warm = old * .35f;
    const int scratch = (int)(rnd(f / 3 + 5) * W), scratch2 = (int)(rnd(f + 6) * W), side = (int)(9 * smooth(old));
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
      C c = {0, 0, 0}; const int many = fast > 6 ? 3 : 1;
      for (int s = 0; s < many; s++) {
        const float q = y + p + (many > 1 ? (s - 1) * fast * .3f : 0); const int n = (int)floorf(q / STEP), v = (int)(q - n * STEP), sx = (int)(x + jx);
        if (v >= H || sx < 0 || sx >= W) { c.r += 8; c.g += 6; c.b += 5; continue; }
        const uint8_t *g = n < last ? A(sx, v) : B(sx, v); c.r += g[0]; c.g += g[1]; c.b += g[2];
      }
      c = {c.r / many * lamp, c.g / many * lamp, c.b / many * lamp};
      if (warm > 0) { const float l = c.r * .3f + c.g * .59f + c.b * .11f; c = mixc(c, {l * 1.12f + 8, l * .96f + 4, l * .72f}, warm); }
      if (x < side || x >= W - side) {
        const int e = x < side ? side - 1 - x : x - (W - side), h = ((int)floorf(y + p) % 14 + 14) % 14;
        c = e > 1 && e < 7 && h > 3 && h < 11 ? C{255 * lamp, 246 * lamp, 220 * lamp} : C{16, 12, 10};
      } else if (old > .3f && (x == scratch || (x == scratch2 && rnd(f + 9) > .6f))) c = mixc(c, {235, 230, 205}, .45f * old);
      if (old > .3f && rnd(f + 77 + (uint32_t)(y / 2 * W + x / 2)) > .9985f) c = {20, 16, 12};      // dust
      put(x, y, c);
    }
  }
  float old() const { return smooth(fminf(t / .1f, (1 - t) / .12f)); }
  void filmRun() {
    const auto at = [](float u) { u = clamp(u, 0, 1); return STEP * 7 * (u * u * u * (u * (u * 6 - 15) + 10)); };
    const float p = at(t);
    strip(p, 1.5f * sinf(t * 60) * old(), 7, old(), at(t + .012f) - p);
  }
  void filmSpeed() {                                                 // it slips, sticks half way, goes back, and races
    static const float K[][2] = {{0, 0}, {.09f, 16}, {.15f, 2}, {.23f, 40}, {.33f, 34}, {.38f, 72}, {.47f, 104}, {.55f, 98}, {.60f, 128}, {.72f, 268}, {.80f, 330}, {.87f, 368}, {.93f, 343}, {1, 350}};
    int i = 0; while (i < 12 && t > K[i + 1][0]) i++;
    const float u = (t - K[i][0]) / (K[i + 1][0] - K[i][0]), p = mix(K[i][1], K[i + 1][1], smooth(u)), v = (K[i + 1][1] - K[i][1]) / (K[i + 1][0] - K[i][0]) / 60;
    const uint32_t f = now(40);
    strip(p + (rnd(f) - .5f) * 5 * old(), (rnd(f + 1) - .5f) * 6 * old(), 5, old(), fabsf(v));
  }
  void filmMelt() {
    const uint32_t f = now(48);
    if (t > .70f) {                                                  // the next reel, out of the white
      strip(STEP * 2 * 1.f + (1 - smooth((t - .7f) / .16f)) * 26, 0, 0, old(), 0);
      const float w = clamp(1 - (t - .7f) / .14f, 0, 1);
      if (w > 0) for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) put(x, y, {255, 246, 220}, w);
      return;
    }
    const float jam = clamp(1 - t / .2f, 0, 1);
    strip((rnd(f) - .3f) * 9 * jam * old(), 0, 9, old(), 0);
    const float g = t < .12f ? -20 : powf((t - .12f) / .50f, 1.5f) * 108 - 9, lamp = 1 + .05f * sinf(t * 160);
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
      const float d = hypotf(x - 58.f, (y - 34.f) * 1.25f) + (tex(x + 20, y + 9) - .5f) * 44 + (tex(x * 2, y * 2) - .5f) * 12 - g;      // < 0: burnt through
      if (d < 0) { const float k = clamp(-d / 7, 0, 1); put(x, y, mixc({255, 170, 60}, {255 * lamp, 246 * lamp, 220 * lamp}, k)); continue; }
      if (d < 5) put(x, y, mixc({255, 120, 10}, {60, 16, 2}, d / 5));
      else if (d < 26) { const float k = 1 - (d - 5) / 21, bubble = tex(x * 3, y * 3) > .62f ? .5f : 0; put(x, y, mixc({44, 14, 4}, {170, 92, 28}, bubble), k * .95f); }
    }
  }
  void filmTear() {
    const uint32_t f = now(48);
    if (t > .60f) {                                                  // threaded again: it jumps in and settles
      const float u = (t - .6f) / .4f, p = STEP * 3 - STEP * 3 * powf(1 - clamp(u * 1.5f, 0, 1), 2) + 9 * sinf(u * 34) * clamp(1 - u * 1.7f, 0, 1);
      strip(p, 0, -9, old(), u < .4f ? 14 * (1 - u) : 0);
      return;
    }
    const float open = t < .2f ? 0 : (t - .2f) / .36f, up = open * open * 74, down = powf(open, 1.6f) * 84, lamp = 1 + .07f * sinf(t * 190) + .05f * rnd(f);
    strip((rnd(f) - .4f) * 10 * clamp(t * 8, 0, 1) * (open > 0 ? 0 : 1), 0, 9, old(), 0);
    if (open <= 0) return;
    const auto rip = [&](int x) { return 30 + (x - 64) * .16f + (tex(x * 2, 17) - .5f) * 20 + (rnd(m.seed + x / 3) - .5f) * 4; };
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
      const float lean = (x - 64) * .012f * open * 22, y1 = y + up + lean, y2 = y - down + lean * .8f; const int x2 = (int)(x - 8 * open);
      const float r1 = rip(x), r2 = rip(x2 < 0 ? 0 : x2), e1 = r1 - y1, e2 = y2 - r2;
      const bool one = e1 > 0 && y1 < H, two = e2 > 0 && y2 < H && x2 >= 0;
      if (!one && !two) { put(x, y, {255 * lamp, 246 * lamp, 220 * lamp}); continue; }
      const int sx = two ? x2 : x, sy = (int)clamp(two ? y2 : y1, 0, H - 1); const float e = two ? e2 : e1;
      const uint8_t *c = A(sx, sy); C q = {c[0] * 1.02f + 6, c[1] * .92f + 3, c[2] * .75f};
      if (sx < 9 || sx >= W - 9) { const int z = sx < 9 ? 8 - sx : sx - W + 9, h = sy % 14; q = z > 1 && z < 7 && h > 3 && h < 11 ? C{255, 246, 220} : C{16, 12, 10}; }
      put(x, y, e < 1.6f ? C{250, 240, 225} : q);                    // the torn edge is pale
    }
  }
};
}  // namespace

void sceneBegin(Room &m) {                                           // noise in three sizes, joined at the edges
  for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
    float v = 0;
    static const struct { uint8_t z; float k; } O[] = {{16, .55f}, {8, .3f}, {4, .15f}};
    for (const auto &o : O) {
      const int nx = W / o.z, ny = H / o.z, i = x / o.z, j = y / o.z; const float fx = smooth((float)(x % o.z) / o.z), fy = smooth((float)(y % o.z) / o.z);
      const auto g = [&](int p, int q) { return rnd(m.seed + o.z * 100003u + (q % ny) * 131 + p % nx); };
      v += o.k * mix(mix(g(i, j), g(i + 1, j), fx), mix(g(i, j + 1), g(i + 1, j + 1), fx), fy);
    }
    m.hit[y * W + x] = u8(clamp((v - .5f) * 1.5f + .5f, 0, 1) * 255);
  }
}
void sceneDraw(const Recipe &r, Room &m, const uint8_t *a, const uint8_t *b, float t, uint8_t *out) {
  Stage s = {r, m, a, b, t, out};
  switch (r.scene) {
  case CLOUD: s.cloud(); break;
  case STORM: s.storm(); break;
  case WAVE: s.wave(); break;
  case CAMPFIRE: s.campfire(); break;
  case SNOW: s.snow(); break;
  case BALLOON: s.balloon(); break;
  case RUNS: s.runs(); break;
  case BUTTERFLY: s.butterfly(); break;
  case SMOKE: s.smoke(); break;
  case WAND: s.wand(); break;
  case CURTAIN: s.curtain(); break;
  case VHOLD: s.vhold(); break;
  case TESTCARD: s.testcard(); break;
  case FILM_RUN: s.filmRun(); break;
  case FILM_SPEED: s.filmSpeed(); break;
  case FILM_MELT: s.filmMelt(); break;
  case FILM_TEAR: s.filmTear(); break;
  case FOCUS: s.focus(); break;
  case METEOR: s.meteor(); break;
  case HYPER: s.hyper(); break;
  case UFO: s.ufo(); break;
  case JAWS: s.jaws(); break;
  case SALUTE: s.salute(); break;
  case KALEIDO: s.kaleido(); break;
  case MUNCH: s.munch(); break;
  case DRAGON: s.dragon(); break;
  default: s.twister();
  }
}
}  // namespace transit
