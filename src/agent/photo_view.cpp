// See photo_view.h.
#if defined(AGENT_ENABLED)
#include "photo_view.h"
#include <Arduino.h>
#include <esp_heap_caps.h>
#include "../debug/dbg_log.h"
#include "../display/display.h"
#include "photo.h"

namespace {
const int W = 128, H = 64;
struct Pic { uint16_t *p = nullptr; int w = 0, h = 0; uint8_t lo = 0, hi = 255; };
Pic s_pic, s_next;                            // s_next: from another task, taken over by loop()
SemaphoreHandle_t s_lock = nullptr;
volatile bool s_has = false, s_fresh = false;
bool     s_open = false;
float    s_zoom = 1, s_to = 1, s_drawn = 0;   // as it is, where it goes, what s_out holds
uint32_t s_ms = 0, s_turnMs = 0;
uint8_t  *s_rgb = nullptr, *s_copy = nullptr; // the screen's picture, PSRAM
SemaphoreHandle_t lock() { if (!s_lock) s_lock = xSemaphoreCreateMutex(); return s_lock; }

float least() { return min(1.0f, (float)H * s_pic.w / (W * (float)s_pic.h)); }     // the whole picture in view
float most() { return max(2.0f, s_pic.w / (float)W * 1.5f); }                      // a little past a pixel for a pixel

void draw() {
  const float side = s_pic.w / (W * s_zoom);                    // of the picture for one LED
  const float x0 = s_pic.w * .5f - side * W / 2, y0 = s_pic.h * .5f - side * H / 2;
  const int k = side < 1.5f ? 1 : side < 3 ? 2 : side < 5 ? 3 : 4;
  const int span = max(1, s_pic.hi - s_pic.lo);
  int16_t col[W * 4], row[H * 4];                               // where each sample lies; -1 outside
  for (int i = 0; i < W * k; i++) { const int u = (int)floorf(x0 + (i + .5f) / k * side); col[i] = u < 0 || u >= s_pic.w ? -1 : (int16_t)u; }
  for (int i = 0; i < H * k; i++) { const int v = (int)floorf(y0 + (i + .5f) / k * side); row[i] = v < 0 || v >= s_pic.h ? -1 : (int16_t)v; }
  static uint8_t *tone = (uint8_t *)heap_caps_malloc(256, MALLOC_CAP_SPIRAM);
  if (!tone) return;
  for (int i = 0; i < 256; i++) tone[i] = (uint8_t)constrain((i - s_pic.lo) * 255 / span, 0, 255);
  uint32_t sum[W][4];                                    // a row of LEDs at a time: the picture is read along its rows
  for (int y = 0; y < H; y++) {
    memset(sum, 0, sizeof sum);
    for (int j = 0; j < k; j++) {
      if (row[y * k + j] < 0) continue;
      const uint16_t *line = s_pic.p + (size_t)row[y * k + j] * s_pic.w;
      for (int x = 0, i = 0; x < W; x++) for (int q = 0; q < k; q++, i++) {
        if (col[i] < 0) continue;
        const uint16_t c = line[col[i]];
        sum[x][0] += c >> 8 & 0xF8; sum[x][1] += c >> 3 & 0xFC; sum[x][2] += c << 3 & 0xF8; sum[x][3]++;
      }
    }
    for (int x = 0; x < W; x++) for (int q = 0; q < 3; q++) s_rgb[(y * W + x) * 3 + q] = sum[x][3] ? tone[sum[x][q] / sum[x][3]] : 0;
  }
  if (side > 1.2f) {                                            // shrunk pictures are soft
    memcpy(s_copy, s_rgb, W * H * 3);
    for (int y = 1; y < H - 1; y++) for (int x = 1; x < W - 1; x++) for (int q = 0; q < 3; q++) {
      const uint8_t *p = s_copy + (y * W + x) * 3 + q;
      const int near = (p[-3] + p[3] + p[-W * 3] + p[W * 3]) / 4;
      s_rgb[(y * W + x) * 3 + q] = (uint8_t)constrain(p[0] + (p[0] - near) / 3, 0, 255);
    }
  }
  s_drawn = s_zoom;
}
}  // namespace

bool photoViewKeep(const uint8_t *jpeg, size_t n) {
  Pic a;
  const uint32_t t = millis();
  if (!photoOpen(jpeg, n, 1024, a.p, a.w, a.h)) return false;
  // The darkest and the brightest hundredth, from every seventh pixel.
  uint32_t hist[64] = {0}, all = 0, c = 0;
  for (int i = 0; i < a.w * a.h; i += 7, all++) hist[a.p[i] >> 5 & 63]++;       // the green's six bits stand for the light
  int lo = 0, hi = 63;
  for (; lo < 24 && (c += hist[lo]) < all / 100;) lo++;
  for (c = 0; hi > 38 && (c += hist[hi]) < all / 100;) hi--;
  a.lo = (uint8_t)(lo * 4); a.hi = (uint8_t)(hi * 4 + 3);
  dbgLogf("[photo] kept %d x %d in %u ms\n", a.w, a.h, (unsigned)(millis() - t));
  xSemaphoreTake(lock(), portMAX_DELAY);
  heap_caps_free(s_next.p);
  s_next = a;
  s_fresh = s_has = true;
  xSemaphoreGive(s_lock);
  return true;
}
bool photoViewReady() { return s_has; }

static void takeOver() {
  if (!s_fresh) return;
  xSemaphoreTake(lock(), portMAX_DELAY);
  heap_caps_free(s_pic.p);
  s_pic = s_next;
  s_next = Pic();
  s_fresh = false;
  xSemaphoreGive(s_lock);
  s_drawn = 0;
  s_zoom = s_to = 1;
}

void photoViewOpen(bool open) {
  if (open) {
    takeOver();
    if (!s_rgb) { s_rgb = (uint8_t *)heap_caps_malloc(W * H * 3, MALLOC_CAP_SPIRAM); s_copy = (uint8_t *)heap_caps_malloc(W * H * 3, MALLOC_CAP_SPIRAM); }
    s_open = s_pic.p && s_rgb && s_copy;
    s_zoom = s_to = 1;
    s_drawn = 0;
    s_turnMs = 0;
    s_ms = millis();
  } else s_open = false;
}
bool photoViewIsOpen() { return s_open; }

void photoViewZoom(int steps) {
  if (!s_open) return;
  s_to = constrain(s_to * powf(1.2f, steps), least(), most());
  s_turnMs = millis() | 1;
}

void photoViewRender() {
  if (!s_open) return;
  takeOver();
  const uint32_t now = millis();
  const float k = min(1.0f, (now - s_ms) / 120.0f);             // glides there, does not jump
  s_ms = now;
  s_zoom += (s_to - s_zoom) * k;
  if (fabsf(s_to - s_zoom) < s_to * .004f) s_zoom = s_to;
  if (s_zoom != s_drawn) draw();
  for (int y = 0, i = 0; y < H; y++) for (int x = 0; x < W; x++, i += 3)
    display.drawPixel(x, y, (uint16_t)((s_rgb[i] & 0xF8) << 8 | (s_rgb[i + 1] & 0xFC) << 3 | s_rgb[i + 2] >> 3));
  if (s_turnMs && now - s_turnMs < 1500) {
    char t[12];
    snprintf(t, sizeof t, "x%.1f", s_to);
    const int w = (int)strlen(t) * 6 + 3;
    display.fillRect(W - w, 0, w, 10, 0);
    display.setTextSize(1);
    display.setTextColor(0xFE40);
    display.setCursor(W - w + 2, 1);
    display.print(t);
  }
}
#endif
