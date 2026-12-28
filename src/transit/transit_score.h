#pragma once
// The sound and the light of a transition, made up from the two pictures: its mood says of what (fire crackles, glass rings,
// the wind turns), the new picture gives the key and the last chord, the old and the new give the strip its colours, and each
// piece that falls or lands is heard when it does, from its own side. Plain C++, host-tested with the rest.
#include "transit.h"
#include <math.h>
#include <string.h>

namespace transit {
struct Look { uint8_t r, g, b; float light, busy, hue; };          // its strongest colour, pure; how bright; how much there is in it; 0..1
inline Look look(const uint8_t *p) {
  float s[3] = {}, w = 0, light = 0, busy = 0;
  for (int y = 0; y < H; y += 2) for (int x = 0; x < W; x += 2) {
    const uint8_t *c = p + (y * W + x) * 3;
    const int hi = c[0] > c[1] ? (c[0] > c[2] ? c[0] : c[2]) : (c[1] > c[2] ? c[1] : c[2]), lo = c[0] < c[1] ? (c[0] < c[2] ? c[0] : c[2]) : (c[1] < c[2] ? c[1] : c[2]);
    const float k = (hi - lo) * (float)hi / 65025.f + .0004f * hi;
    for (int i = 0; i < 3; i++) s[i] += c[i] * k;
    w += k; light += hi;
    if (x) { const int d = c[0] + c[1] + c[2] - c[-6] - c[-5] - c[-4]; busy += d < 0 ? -d : d; }
  }
  Look l = {0, 0, 0, light / (N / 4) / 255, busy / (N / 4) / 200, 0};
  if (l.busy > 1) l.busy = 1;
  if (w <= 0) { l.r = l.g = l.b = 40; return l; }
  float v[3], hi = 0, lo = 255;
  for (int i = 0; i < 3; i++) { v[i] = s[i] / w; if (v[i] > hi) hi = v[i]; if (v[i] < lo) lo = v[i]; }
  const float d = hi - lo, base = lo * .8f;
  for (int i = 0; i < 3; i++) { const float q = hi > base ? (v[i] - base) / (hi - base) * 255 : 0; (i == 0 ? l.r : i == 1 ? l.g : l.b) = (uint8_t)q; }
  if (d > 1) { float h = hi == v[0] ? (v[1] - v[2]) / d : hi == v[1] ? 2 + (v[2] - v[0]) / d : 4 + (v[0] - v[1]) / d; if (h < 0) h += 6; l.hue = h / 6; }
  return l;
}

// One sound: a note of the synthesizer (program 1..128, 0 a drum; key) or a tone of the panel's own (wave 0 sine 1 triangle 2 square 3 noise).
struct Sound { uint16_t ms; int8_t wave; uint8_t program, key, velocity; float f0, f1, seconds, vol, pan; };
struct Score { Sound s[40]; int n; };

struct Pen {
  Score &o; uint32_t seed; float ms;
  bool put(const Sound &s) { if (o.n >= 40) return false; o.s[o.n++] = s; return true; }
  static uint32_t mixed(uint32_t x) { x ^= x >> 16; x *= 0x7feb352d; x ^= x >> 15; x *= 0x846ca68b; return x ^ x >> 16; }
  float any() { return (mixed(++seed) >> 8) / 16777216.f; }
  uint16_t at(float t) const { return (uint16_t)(ms * (t < 0 ? 0 : t > 1 ? 1 : t)); }
  void note(float t, int program, int key, float loud, float seconds, float pan) { put({at(t), -1, (uint8_t)program, (uint8_t)(key < 24 ? 24 : key > 108 ? 108 : key), (uint8_t)(20 + loud * 70), 0, 0, seconds, 0, pan}); }
  void tone(float t, int wave, float f0, float f1, float seconds, float vol, float pan) { put({at(t), (int8_t)wave, 0, 0, 0, f0, f1, seconds, vol, pan}); }
};
// What the panel knows of a script: its mood, how long it lasts, when it strikes (-1: it did not say), and the pieces if tr.run cuts any.
struct Script { Mood mood; float ms, climax; const Recipe *r; const Room *m; };
inline void score(const Script &a, const uint8_t *b, const Look &from, const Look &to, uint32_t seed, Score &o) {
  static const Recipe kNone = {}; const Recipe &r = a.r ? *a.r : kNone;
  static const uint8_t kMajor[5] = {0, 2, 4, 7, 9}, kMinor[5] = {0, 3, 5, 7, 10};
  o.n = 0;
  Pen p = {o, seed, a.ms};
  const uint8_t *scale = to.light > .28f ? kMajor : kMinor;         // a dark screen comes in a minor key
  const int root = 48 + (int)(to.hue * 11.99f);
  const auto key = [&](int step) { const int oct = step >= 0 ? step / 5 : -((4 - step) / 5); return root + oct * 12 + scale[step - oct * 5]; };
  const float s = a.ms / 1000.f;
  int bell = 12;                                                     // of the last chord: a vibraphone
  // what is heard at each piece's own time
  const bool comes = r.who == COMES, pieces = a.r && a.m && r.kind == PIECES && r.cut != DUST && a.m->pieces > 0;
  const auto each = [&](int most, bool land, void (*hit)(Pen &, const Room::Piece &, float t, int key, float light)) {
    if (!pieces) return;
    const Room &m = *a.m;
    const int every = m.pieces / most + 1, first = every > 1 ? (int)(p.any() * every) : 0;
    for (int i = first; i < m.pieces; i += every) {
      const Room::Piece &q = m.p[i];
      if (q.cx <= 0 && q.cy <= 0) continue;
      float t = q.delay * r.spread + (land ? 1 - r.spread : 0);
      if (r.who == BOTH) t = i & 1 ? t * .5f : .3f + (q.delay * r.spread + 1 - r.spread) * .7f;
      const uint8_t *c = b + (((int)q.cy) * W + (int)q.cx) * 3;
      const float light = (c[0] + c[1] + c[2]) / 765.f;
      hit(p, q, t > .96f ? .96f : t, key(5 + (int)((H - q.cy) / H * 9)), light);
    }
  };
  switch (a.mood) {
  case FIRE:
    p.tone(0, 3, 240, 700, s * .9f, .16f, 0);
    for (int i = 0; i < 22; i++) { const float t = .05f + .85f * p.any(); p.tone(t, 3, 2500 + 7000 * p.any(), 1200, .02f + .04f * p.any(), .10f + .16f * p.any(), p.any() * 1.6f - .8f); }
    bell = 12; break;
  case ICE:
    p.tone(0, 3, 9000, 12000, s * .8f, .03f, 0);
    for (int i = 0; i < 12; i++) p.note(i / 13.f, i % 3 ? 9 : 99, key(15 + (int)(p.any() * 8)), .25f + .2f * p.any(), .5f, p.any() * 1.6f - .8f);
    bell = 9; break;
  case ACID:
    for (int i = 0; i < 16; i++) { const float f = 180 + 700 * p.any(); p.tone(i / 17.f + p.any() * .04f, 0, f, f * 2.4f, .05f + .05f * p.any(), .14f, p.any() * 1.6f - .8f); }
    break;
  case SPARK:
    for (int i = 0; i < 14; i++) { const float t = i / 15.f + p.any() * .05f, f = 900 + 3000 * p.any(); p.tone(t, i & 1 ? 2 : 3, f, f * .3f, .03f + .05f * p.any(), .09f, p.any() * 1.8f - .9f); }
    p.tone(0, 2, 100, 100, s * .5f, .03f, 0);
    bell = 99; break;
  case GLASS:
    if (r.who == LEAVES) { p.tone(0, 3, 12000, 3000, .22f, .28f, 0); p.tone(0, 3, 1500, 300, .09f, .30f, 0); }
    each(14, comes, [](Pen &q, const Room::Piece &c, float t, int k, float light) { const float f = 440 * powf(2, (k + 24 - 69) / 12.f); q.tone(t, 1, f * (1 + .02f * c.r1), f, .16f + .12f * light, .05f + .05f * light, c.cx / W * 1.6f - .8f); });
    bell = 9; break;
  case WOOD:
    each(18, comes, [](Pen &q, const Room::Piece &c, float t, int k, float light) { q.note(t, 13, k, .25f + .5f * light, .2f, c.cx / W * 1.6f - .8f); });
    if (!pieces) p.tone(0, 3, 900, 200, .1f, .2f, 0);
    bell = 13; break;
  case SAND:
    p.tone(0, 3, comes ? 1500 : 6000, comes ? 6000 : 900, s, .13f, r.order == LEFT ? .5f : 0);
    for (int i = 0; i < 8 + (int)(from.busy * 8); i++) p.tone(p.any() * .8f, 0, 2200 + 3600 * p.any(), 1800, .03f, .035f, p.any() * 1.8f - .9f);
    break;
  case WIND:
    for (int i = 0; i < 4; i++) p.tone(i * .22f, 3, i & 1 ? 700 : 350, i & 1 ? 1800 : 1100, s * .42f, .12f + .03f * i, i & 1 ? .8f : -.8f);      // round and round
    for (int i = 0; i < 10; i++) p.note(.1f + i * .075f, 47, key(i + 2), .2f + .02f * i, .35f, sinf(i * 1.3f) * .8f);
    bell = 47; break;
  case SLIDE: {
    const float side = r.shiftx < 0 || r.order == LEFT ? -.7f : r.shiftx > 0 || r.go.dx > 0 ? .7f : 0;
    p.tone(0, 3, 500, 3200, s * .55f, .16f, -side); p.tone(.4f, 3, 3200, 400, s * .4f, .11f, side);
    if (r.ease == BOUNCE) for (int i = 0; i < 3; i++) p.tone(.36f + .27f * i, 0, 130, 55, .12f, .5f / (i + 1), 0);
    else p.tone(.85f, 0, 150, 60, .1f, .22f, side);
    if (pieces) each(8, comes, [](Pen &q, const Room::Piece &c, float t, int k, float light) { q.note(t, 13, k, .15f + .3f * light, .15f, c.cx / W * 1.6f - .8f); });
    break;
  }
  case CARDS:
    each(22, false, [](Pen &q, const Room::Piece &c, float t, int, float light) { q.tone(t, 3, 5200 + 2500 * c.r1, 1400, .025f + .02f * light, .13f, c.cx / W * 1.6f - .8f); });
    break;
  case THUNDER:
    p.tone(0, 3, 5000, 3000, s * .5f, .06f, 0); p.tone(.14f, 3, 500, 90, .9f, .22f, -.5f); p.tone(.38f, 3, 14000, 900, .16f, .42f, 0); p.tone(.39f, 3, 700, 60, 1.6f, .45f, .2f); p.tone(.44f, 0, 70, 32, 1.2f, .35f, 0); p.tone(.6f, 3, 260, 60, 1.f, .25f, .5f);
    bell = 99; break;
  case SEA:
    p.tone(0, 3, 300, 2600, s * .5f, .22f, .7f); p.tone(.25f, 3, 900, 5200, s * .4f, .16f, 0); p.tone(.55f, 3, 5200, 700, s * .45f, .18f, -.7f); p.tone(.1f, 0, 90, 60, s * .5f, .12f, 0);
    for (int i = 0; i < 8; i++) { const float f = 500 + 900 * p.any(); p.tone(.55f + .05f * i, 0, f, f * 1.7f, .05f, .07f, p.any() * 1.6f - .8f); }
    break;
  case STEPS:
    p.tone(.10f, 1, 300, 900, .16f, .18f, -.3f); p.tone(.32f, 0, 420, 1300, .18f, .2f, -.3f);
    for (int i = 0; i < 14; i++) { const float t = .45f + i * .035f; p.tone(t, 0, i & 1 ? 210 : 170, 90, .05f, .28f * (1 - i * .05f), -.3f + i * .08f); if (i % 2) p.note(t, 13, key(6 + i % 5), .3f - i * .012f, .1f, -.3f + i * .08f); }
    bell = 13; break;
  case AIRY:
    p.tone(0, 3, 500, 1500, s * .6f, .10f, -.6f); p.tone(.35f, 3, 1500, 500, s * .6f, .09f, .6f);
    for (int i = 0; i < 8; i++) p.note(.08f + i * .095f, 47, key(4 + i), .24f, .6f, i / 5.f - .7f);
    bell = 12; break;
  case PAPER:
    p.tone(0, 3, 1800, 5200, s * .5f, .13f, .5f); p.tone(.35f, 3, 5000, 1500, s * .45f, .11f, -.4f); p.tone(.88f, 3, 900, 200, .07f, .18f, -.6f);
    break;
  case MAGIC:
    for (int i = 0; i < 18; i++) p.note(i / 20.f, i & 1 ? 47 : 11, key(3 + (i < 9 ? i : 18 - i) + (int)(p.any() * 3)), .22f + .02f * i, .45f, sinf(i * .8f) * .8f);
    bell = 11; break;
  case WATER:
    p.tone(0, 3, 500, 900, s * .8f, .10f, 0);
    for (int i = 0; i < 7; i++) { const float f = 300 + 500 * p.any(); p.tone(i / 8.f, 0, f, f * 1.9f, .09f, .15f, p.any() * 1.4f - .7f); }
    break;
  case MACHINE:
    for (int i = 0; i < 16; i++) p.tone(i / 17.f, 2, 440 * powf(2, (key((int)(p.any() * 12)) - 57) / 12.f), 60 + 400 * p.any(), .04f, .06f, p.any() * 1.8f - .9f);
    break;
  case FILM: {                                                      // the claw pulls the film: a chatter, uneven where the film is
    const float cut = a.climax;
    for (int i = 0; i < 24; i++) { float t = i / 25.f; t += .012f * sinf(i * 1.9f); p.tone(t, 3, i & 1 ? 3600 : 2600, 900, .022f, cut >= 0 && t > cut && t < cut + .4f ? .05f : .15f, .2f); }
    p.tone(0, 0, 96, 104, s * .8f, .07f, 0);
    if (cut >= 0) { p.tone(cut, 3, 13000, 1500, .10f, .42f, 0); for (int i = 0; i < 5; i++) p.tone(cut + .06f + i * .06f, 3, 1500, 400, .05f, .22f, .5f); }      // the end slaps round
    break;
  }
  case BURSTS:
    for (int i = 0; i < 5; i++) { const float t = .20f + i * .115f, q = i & 1 ? .6f : -.6f; p.tone(t - .15f, 0, 700, 2600, s * .15f, .06f, q); p.tone(t, 3, 2400, 90, .5f, .36f, q); p.tone(t, 0, 95, 38, .3f, .3f, q); for (int k = 0; k < 3; k++) p.tone(t + .05f + .03f * k, 3, 9000, 3000, .03f, .12f, q); }
    break;
  case BOOM: case JAWS: case JUMP: {                                // it comes, it strikes at the picture's own moment, it rolls away
    const float at = a.climax >= 0 ? a.climax : .45f; const bool jaws = a.mood == JAWS, jump = a.mood == JUMP;
    p.tone(0, 3, jump ? 300 : 3000, jump ? 9000 : 700, s * at, .2f, .4f); p.tone(0, 0, jaws ? 55 : 900, jaws ? 75 : jump ? 2400 : 160, s * at, .15f, 0);
    if (jaws) for (int i = 0; i < 5; i++) p.tone(i * i * .014f + i * .025f, 0, i & 1 ? 98 : 92, i & 1 ? 98 : 92, .13f, .3f, 0);      // two notes, nearer and nearer
    p.tone(at, 3, 12000, 300, .25f, .5f, 0); p.tone(at, 3, 900, 45, s * .55f, .5f, 0); p.tone(at, 0, 120, 28, s * .4f, .5f, 0);
    for (int i = 0; i < 9; i++) p.tone(at + .06f + .04f * i, 3, 2600 + 4000 * p.any(), 800, .04f, .12f, p.any() * 1.8f - .9f);
    break;
  }
  case BLIP:
    for (int i = 0; i < 24; i++) p.tone(i / 25.f, 1, i & 1 ? 560 : 290, i & 1 ? 290 : 560, .075f, .17f, i < 12 ? i / 7.f - .85f : .85f - (i - 12) / 7.f);
    bell = 81; break;
  case THEREMIN:
    p.tone(0, 0, 340, 620, s * .2f, .12f, -.7f);
    for (int i = 0; i < 12; i++) p.tone(.19f + i * .045f, 0, 620 + (i & 1 ? 90 : -60) + i * 22, 620 + (i & 1 ? -60 : 90) + i * 22, s * .05f, .13f, 0);
    p.tone(.28f, 3, 400, 2400, s * .4f, .08f, 0); p.tone(.73f, 0, 700, 3200, s * .22f, .13f, .7f);
    bell = 99; break;
  case SHUTTER:                                                     // steel over steel, the mirror, the curtain, and steel again
    for (int i = 0; i < 9; i++) p.tone(i * .04f, 3, 5200 + 300 * i, 3800, .03f, .05f + .008f * i, i * .15f - .6f);
    p.tone(.40f, 3, 9000, 900, .035f, .5f, 0); p.tone(.41f, 0, 210, 90, .05f, .35f, 0);
    p.tone(.46f, 3, 7000, 1500, .03f, .42f, .2f); p.tone(.47f, 1, 900, 500, .03f, .15f, 0);
    for (int i = 0; i < 9; i++) p.tone(.56f + i * .035f, 3, 6800 - 250 * i, 3600, .03f, .10f - .007f * i, .6f - i * .15f);
    break;
  case LENS:                                                        // the motor of a lens, and a soft click when it has it
    p.tone(0, 1, 170, 240, s * .4f, .05f, 0); p.tone(.46f, 1, 240, 165, s * .3f, .05f, 0); p.tone(.80f, 1, 200, 230, .12f, .05f, 0);
    for (int i = 0; i < 7; i++) p.note(i * .11f, 90, key(i < 4 ? 6 - i : i - 1), .2f, .9f, 0);
    p.tone(.97f, 3, 7000, 2500, .02f, .2f, 0);
    break;
  case TUBE:
    if (!a.r) {
      p.tone(0, 3, 9000, 11000, .12f * a.ms / 1000, .1f, 0);
      { p.tone(.25f, 3, 6000, 12000, s * .6f, .15f, 0); for (int i = 0; i < 8; i++) p.tone(.08f + i * .1f, 0, 70 + 40 * p.any(), 45, .09f, .24f, 0); }
      break;
    }
    p.tone(0, 0, 1800, 60, s * .45f, .14f, 0); p.tone(.45f, 3, 6000, 300, .05f, .2f, 0); p.tone(.5f, 0, 60, 1600, s * .4f, .08f, 0);
    break;
  default:
    for (int i = 0; i < 6; i++) p.note(.05f + i * .13f, 12, key(5 + i), .2f + .03f * i, .8f, i / 3.f - .8f);
  }
  p.note(.90f, bell, root + 12, .34f, 1.1f, -.3f);                   // it is here
  p.note(.93f, bell, root + 12 + scale[2], .28f, 1.1f, 0);
  p.note(.96f, bell, root + 19, .28f, 1.2f, .3f);
  for (int i = 1; i < o.n; i++) { const Sound x = o.s[i]; int k = i; while (k && o.s[k - 1].ms > x.ms) { o.s[k] = o.s[k - 1]; k--; } o.s[k] = x; }
}

// The strip meanwhile, in the words of src/link/lights.h.
struct Glow { const char *effect; uint32_t a, b; int bright, speed; };
inline Glow glow(const Script &a_, const Look &from, const Look &to) {
  static const Recipe kNone = {}; const Recipe &r = a_.r ? *a_.r : kNone;
  const uint32_t a = (uint32_t)from.r << 16 | from.g << 8 | from.b, b = (uint32_t)to.r << 16 | to.g << 8 | to.b;
  const uint32_t e = r.edges ? r.edge[r.edges / 2] : r.via > 0 ? (uint32_t)r.via : b;
  const int bright = 35 + (int)(30 * (to.light > from.light ? to.light : from.light));
  switch (a_.mood) {
  case FIRE: return {"fireplace", r.edges ? e : 0xFF6000, b, bright, 90};
  case ICE: case GLASS: case SPARK: case SAND: return {"twinkle", r.edges ? e : a, b, bright, a_.mood == SPARK ? 100 : 80};
  case BURSTS: return {"fireworks", 0xFFB060, b, 70, 100};
  case JUMP: return {"comet", 0x80B0FF, b, 75, 100};
  case BOOM: case JAWS: return {"fire", 0xFFB060, b, 70, 100};
  case BLIP: return {"comet", 0xFFD800, b, bright, 100};
  case THEREMIN: return {"wave", 0x30FF90, 0x20A0FF, bright, 100};
  case SHUTTER: return {"breathe", 0xFFFFFF, b, 75, 100};
  case LENS: return {"breathe", a, b, bright, 100};
  case THUNDER: return {"twinkle", 0xC0D8FF, b, 65, 100};
  case SEA: return {"wave", 0x0060FF, 0x30FFE0, bright, 100};
  case STEPS: return {"comet", a, b, bright, 100};
  case AIRY: return {"breathe", r.edges ? e : b, b, bright, 100};
  case WIND: return {"comet", a, b, bright, 100};
  case MAGIC: return {"rainbow", a, b, bright, 100};
  case MACHINE: case TUBE: case FILM: return {"tv", a, b, bright, 100};
  case CHIME: return {"breathe", e, b, bright, 100};
  case ACID: return {"wave", e, b, bright, 100};
  default: return {"wave", a, b, bright, 90};
  }
}
}  // namespace transit
