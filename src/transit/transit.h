#pragma once
// How one screen turns into the next. A transition is a recipe, not a program: what the picture is cut into, in what order
// the parts go, where they fly, what glows at the edge. Fifty come with the firmware (transit_book.h), the agent and the owner
// add their own. Plain C++ and ArduinoJson: tools/transit draws them all on the Mac. README.md here.
#include <ArduinoJson.h>
#include <stdint.h>

namespace transit {
const int W = 128, H = 64, N = W * H;

enum Kind : uint8_t { PIECES, MASK, WARP, MORPH, FOLD, CUBE, MOSAIC, SCENE, KINDS };
enum Scene : uint8_t { CLOUD, STORM, WAVE, CAMPFIRE, SNOW, BALLOON, RUNS, BUTTERFLY, SMOKE, WAND, CURTAIN, TWISTER, VHOLD, TESTCARD, FILM_RUN, FILM_SPEED, FILM_MELT, FILM_TEAR,
  FOCUS, METEOR, HYPER, UFO, JAWS, SALUTE, KALEIDO, MUNCH, DRAGON };   // scenes.cpp
enum Cut : uint8_t { DUST, GRID, BRICK, TRI, HONEY, JIGSAW, SHARD, COLUMNS, ROWS, RINGS, SECTORS, CUTS };
enum Order : uint8_t { TOGETHER, RANDOM, LEFT, RIGHT, UP, DOWN, CORNER, CENTER, EDGE, SPIRAL, NOISE, CHECKER, BLINDS, CLOCK, DIAMOND, HEART, STAR, DARK, ORDERS };
enum Ease : uint8_t { LINEAR, IN, OUT, INOUT, BACK, BOUNCE, EASES };
enum Who : uint8_t { LEAVES, COMES, BOTH };
enum Mood : uint8_t { AUTO, FIRE, ICE, ACID, SPARK, GLASS, WOOD, SAND, WIND, SLIDE, CARDS, PAPER, MAGIC, WATER, MACHINE, TUBE, CHIME, THUNDER, SEA, STEPS, AIRY, FILM, BOOM, BLIP, THEREMIN, LENS, MOODS };      // what it sounds and glows like

struct Motion {
  float dx, dy, gravity, burst, jitter, lift;        // pixels at the end of the way
  float spin, swirl;                                 // turns: of a piece round itself, of all round the origin
  float scale;                                       // of a piece at the end
  bool  fade, flip, tornado;
  Ease  ease;
};
struct Recipe {
  char     name[32], ru[96];
  Kind     kind;
  Scene    scene;
  bool     rare;                                     // plain ones: only every third round
  Mood     mood;                                     // never AUTO once read
  uint16_t ms;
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
// nullptr, or what is wrong with it, in Russian: the agent reads it and mends.
const char *read(JsonObjectConst in, Recipe &out);

const char *nameOf(Mood m);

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
void sceneBegin(Room &m);
void sceneDraw(const Recipe &r, Room &m, const uint8_t *a, const uint8_t *b, float t, uint8_t *out);
}  // namespace transit
