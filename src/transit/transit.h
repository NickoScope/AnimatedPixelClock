#pragma once
// The changes of a picture that are quicker done here than in a script: cut it into pieces and let them fly, send a front over it,
// bend it, let its points become another picture's. A script (tr_lua.h) says which and when: tr.run{...}. Plain C++, README.md here.
#include <stdint.h>

namespace transit {
const int W = 128, H = 64, N = W * H;

enum Kind : uint8_t { PIECES, MASK, WARP, MORPH, FOLD, CUBE, MOSAIC, KINDS };
enum Cut : uint8_t { DUST, GRID, BRICK, TRI, HONEY, JIGSAW, SHARD, COLUMNS, ROWS, RINGS, SECTORS, CUTS };
enum Order : uint8_t { TOGETHER, RANDOM, LEFT, RIGHT, UP, DOWN, CORNER, CENTER, EDGE, SPIRAL, NOISE, CHECKER, BLINDS, CLOCK, DIAMOND, HEART, STAR, DARK, ORDERS };
enum Ease : uint8_t { LINEAR, IN, OUT, INOUT, BACK, BOUNCE, EASES };
enum Who : uint8_t { LEAVES, COMES, BOTH };
enum Mood : uint8_t { AUTO, FIRE, ICE, ACID, SPARK, GLASS, WOOD, SAND, WIND, SLIDE, CARDS, PAPER, MAGIC, WATER, MACHINE, TUBE, CHIME, THUNDER, SEA, STEPS, AIRY, FILM, BOOM, BLIP, THEREMIN, LENS, SHUTTER, BURSTS, JAWS, JUMP, MOODS };      // what it sounds and glows like

struct Motion {
  float dx, dy, gravity, burst, jitter, lift;        // pixels at the end of the way
  float spin, swirl;                                 // turns: of a piece round itself, of all round the origin
  float scale;                                       // of a piece at the end
  bool  fade, flip, tornado;
  Ease  ease;
};
struct Recipe {
  Kind     kind;
  Order    order;
  float    ox, oy;                                   // the origin, 0..1 of the screen
  float    spread;                                   // 0: all at once, .9: one after another
  float    noise;
  int32_t  via;                                      // the colour between the two, -1 none
  Ease     ease;
  // pieces
  Cut      cut; uint8_t size; Who who; Motion go, come;
  // mask
  float    soft, lens; uint8_t count, edges; uint32_t edge[5]; float edgeWidth;
  // warp
  float    swirl, zoom, shiftx, shifty, wave, freq, glitch, split, pixel, squash;
  // fold, cube
  float    angle;
  // morph
  float    arc; uint8_t by;                          // 0 by light, 1 by hue, 2 at random
};

const char *nameOf(Mood m);
Mood moodNamed(const char *s);                       // AUTO: no such
Mood moodOf(const Recipe &r);                        // what it is like, by what it does

// What a run needs besides the pictures: 80 KB, PSRAM.
struct Room {
  uint16_t piece[N];                                 // which piece a pixel belongs to; for a morph where it comes from
  uint16_t to[N];
  struct Piece { float cx, cy, delay, r1, r2, r3; } p[512];
  struct Way { float x, y, c, s, light; int a; bool still, seen; } way[512];
  uint16_t many[1025];
  uint8_t  delay[N];                                 // of a mask, 0..255; of dust
  uint8_t  hit[N];
  int      pieces;
  uint32_t seed;
};
// a, b: the old picture and the new, r g b; t 0..1. begin() once, with the first new picture; then draw() with the newest b.
void begin(const Recipe &r, Room &m, const uint8_t *a, const uint8_t *b, uint32_t seed);
void draw(const Recipe &r, Room &m, const uint8_t *a, const uint8_t *b, float t, uint8_t *out);
// A cloud of noise 128 x 64, 0..255, that joins with itself on every side.
void cloudOf(uint8_t *out, uint32_t seed);
}  // namespace transit
