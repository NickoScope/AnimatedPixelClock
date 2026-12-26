// The night clock as PPM pictures, every sky and a few odd numbers: night_preview DIR; night_preview.py joins them.
#include "../../src/night/night_layout.h"
#include <stdio.h>
#include <string.h>
#include <string>
static uint8_t px[64][128]; static int outside = 0, most = 0;
struct Dot { void operator()(int x, int y, int s) { if (x < 0 || y < 0 || x > 127 || y > 63) outside++; else px[y][x] = (uint8_t)s; } };
int main(int c, char **v) {
  using namespace nightface;
  struct { int h, m, room, out, sky; bool moon, r, o; float turn; } T[] = {{3, 27, 25, -4, WICON_SNOW, 1, 1, 1, 1}, {23, 58, 23, 6, WICON_RAIN, 1, 1, 1, 1}, {0, 8, 19, -12, WICON_SUN, 1, 1, 1, 1}, {5, 46, 21, 11, WICON_PARTCLOUD, 1, 1, 1, 1},
    {6, 50, 22, 0, WICON_SUN, 0, 1, 1, 1}, {7, 0, 24, 18, WICON_PARTCLOUD, 0, 1, 1, .5f}, {1, 11, 8, 3, WICON_FOG, 1, 1, 1, 1}, {2, 34, -10, -28, WICON_STORM, 1, 1, 1, 1}, {4, 19, 25, 9, WICON_CLOUD, 1, 1, 1, 1}, {4, 20, 0, 0, 0, 1, 0, 0, 1}};
  int n = 0;
  for (auto &t : T) {
    memset(px, 0, sizeof px); Look l; l.hour = l.wasHour = t.h; l.minute = l.wasMinute = t.m; if (t.turn < 1) { l.wasHour = 6; l.wasMinute = 59; }
    l.turn = t.turn; l.room = t.r; l.out = t.o; l.moon = t.moon; l.roomC = t.room; l.outC = t.out; l.sky = (WeatherIconKind)t.sky; Dot d; draw(d, l, 7);
    int lit = 0; FILE *f = fopen((std::string(c > 1 ? v[1] : ".") + "/n" + std::to_string(n++) + ".pgm").c_str(), "wb"); fprintf(f, "P5 128 64 7\n"); fwrite(px, 1, sizeof px, f); fclose(f);
    for (auto &r : px) for (uint8_t p : r) lit += p > 0; if (lit > most) most = lit;
  }
  printf("outside %d, at most %d dots lit of 8192\n", outside, most); return outside != 0;
}
