#pragma once
// ============================================================
// night_layout.h - the bedroom's clock: what it looks like
// ============================================================
// Thin red figures on black, nothing moves: the time, under it the room's temperature and the sky with its own.
// One colour, for two would drift apart where the panel is faintest. Shades are steps of the driver's own light, not
// colours: 0 dark, up to `on`. No Arduino: tools/night/night_preview.cpp draws the same for this computer.
#include <stdint.h>
#include "../weather/weather_icons.h"

namespace nightface {
struct Look {
  uint8_t hour = 0, minute = 0, wasHour = 0, wasMinute = 0;
  float   turn = 1;                              // 0..1: from was to the time now; a figure's strokes fade, none jumps
  bool    room = false, out = false, moon = false;
  int     roomC = 0, outC = 0;
  WeatherIconKind sky = WICON_CLOUD;
};
// Seven strokes: top, upper right, lower right, bottom, lower left, upper left, middle.
static const uint8_t kFigure[10] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F};

// 13 x 13, a row a number, the leftmost dot is bit 12.
static const uint16_t kHouse[13] = {0x0040, 0x00A0, 0x0110, 0x0208, 0x0404, 0x0802, 0x1C07, 0x0404, 0x0404, 0x0404, 0x0404, 0x0404, 0x07FC};
static const uint16_t kSky[7][13] = {
  {0x0040, 0x0040, 0x0802, 0x00E0, 0x0110, 0x0208, 0x1A0B, 0x0208, 0x0110, 0x00E0, 0x0802, 0x0040, 0x0040},      // sun
  {0x0010, 0x0092, 0x0038, 0x0044, 0x0382, 0x0442, 0x082C, 0x1818, 0x1004, 0x1002, 0x1002, 0x0FFC, 0x0000},      // the sun behind a cloud
  {0x0000, 0x0000, 0x0380, 0x0440, 0x0830, 0x1808, 0x1004, 0x1002, 0x1002, 0x0FFC, 0x0000, 0x0000, 0x0000},      // cloud
  {0x0000, 0x0000, 0x0FFC, 0x0000, 0x0000, 0x1FFF, 0x0000, 0x0000, 0x07FF, 0x0000, 0x0000, 0x0FF8, 0x0000},      // fog
  {0x0380, 0x0440, 0x0830, 0x1808, 0x1004, 0x1002, 0x0FFC, 0x0000, 0x0444, 0x0888, 0x0000, 0x0222, 0x0444},      // rain
  {0x0380, 0x0440, 0x0830, 0x1808, 0x1004, 0x1002, 0x0FFC, 0x0000, 0x0404, 0x0040, 0x0000, 0x0208, 0x0802},      // snow
  {0x0380, 0x0440, 0x0830, 0x1808, 0x1004, 0x1002, 0x0FFC, 0x0040, 0x0080, 0x01C0, 0x0040, 0x0080, 0x0100}};     // storm
static const uint16_t kMoon[13] = {0x00E0, 0x0180, 0x0300, 0x0300, 0x0700, 0x0700, 0x0700, 0x0780, 0x07C0, 0x03F1, 0x03FE, 0x01FC, 0x0070};
static const uint16_t kMoonCloud[13] = {0x001C, 0x0030, 0x0060, 0x0062, 0x03BC, 0x0440, 0x0830, 0x1808, 0x1004, 0x1002, 0x1002, 0x0FFC, 0x0000};

template <class Dot> void box(Dot &dot, int x, int y, int w, int h, int shade) {
  if (shade > 0) for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) dot(x + i, y + j, shade);
}
// The strokes of a figure, w x h, `t` thick, their ends open.
template <class Dot> void strokes(Dot &dot, int x, int y, int w, int h, int t, uint8_t mask, int shade) {
  const int half = h / 2, side = half - t / 2 - t, low = y + half + (t + 1) / 2;
  if (mask & 1)    box(dot, x + t, y, w - 2 * t, t, shade);
  if (mask & 2)    box(dot, x + w - t, y + t, t, side, shade);
  if (mask & 4)    box(dot, x + w - t, low, t, h - t - (low - y), shade);
  if (mask & 8)    box(dot, x + t, y + h - t, w - 2 * t, t, shade);
  if (mask & 16)   box(dot, x, low, t, h - t - (low - y), shade);
  if (mask & 32)   box(dot, x, y + t, t, side, shade);
  if (mask & 64)   box(dot, x + t, y + half - t / 2, w - 2 * t, t, shade);
}
template <class Dot> void icon(Dot &dot, int x, int y, const uint16_t *rows, int shade) {
  for (int j = 0; j < 13; j++) for (int i = 0; i < 13; i++) if (rows[j] >> (12 - i) & 1) dot(x + i, y + j, shade);
}
inline int degreesWidth(int v) { const int a = v < 0 ? -v : v; return (v < 0 ? 7 : 0) + (a > 9 ? 20 : 10) + 3; }
template <class Dot> void temperature(Dot &dot, int x, int y, int v, int shade) {
  if (v < 0) { box(dot, x, y + 6, 4, 1, shade); x += 7; v = -v; }
  if (v > 9) { strokes(dot, x, y, 8, 13, 1, kFigure[v / 10 % 10], shade); x += 10; }
  strokes(dot, x, y, 8, 13, 1, kFigure[v % 10], shade);
  x += 10;
  box(dot, x + 1, y, 1, 1, shade); box(dot, x, y + 1, 1, 1, shade); box(dot, x + 2, y + 1, 1, 1, shade); box(dot, x + 1, y + 2, 1, 1, shade);
}
template <class Dot> void draw(Dot &dot, const Look &l, int on) {
  const uint8_t now[4] = {(uint8_t)(l.hour / 10), (uint8_t)(l.hour % 10), (uint8_t)(l.minute / 10), (uint8_t)(l.minute % 10)};
  const uint8_t was[4] = {(uint8_t)(l.wasHour / 10), (uint8_t)(l.wasHour % 10), (uint8_t)(l.wasMinute / 10), (uint8_t)(l.wasMinute % 10)};
  static const uint8_t at[4] = {11, 35, 70, 94};
  const float t = l.turn < 0 ? 0 : l.turn > 1 ? 1 : l.turn;
  for (int k = 0; k < 4; k++) {
    const uint8_t a = kFigure[was[k] % 10], b = kFigure[now[k] % 10];
    strokes(dot, at[k], 3, 20, 37, 2, a & b, on);
    if (t < 1) strokes(dot, at[k], 3, 20, 37, 2, a & ~b, (int)(on * (1 - t) + 0.5f));
    strokes(dot, at[k], 3, 20, 37, 2, b & ~a, t < 1 ? (int)(on * t + 0.5f) : on);
  }
  box(dot, 61, 14, 2, 2, on); box(dot, 61, 27, 2, 2, on);
  const int low = on > 1 ? on - 1 : 1;           // the second line is a step quieter
  if (l.room) { icon(dot, 9, 48, kHouse, low); temperature(dot, 26, 48, l.roomC, low); }
  if (l.out) {
    const int w = degreesWidth(l.outC), x = 119 - w;
    icon(dot, x - 17, 48, l.moon && l.sky == WICON_SUN ? kMoon : l.moon && l.sky == WICON_PARTCLOUD ? kMoonCloud : kSky[l.sky < 7 ? l.sky : 2], low);
    temperature(dot, x, 48, l.outC, low);
  }
}
}  // namespace nightface
