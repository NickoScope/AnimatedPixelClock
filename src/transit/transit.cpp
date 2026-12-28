#include "transit.h"
#include <math.h>
#include <string.h>
#include "fast.h"                                                      // last: it takes the names of the library's
#if defined(__XTENSA__)
#pragma GCC optimize("O3")
#endif

namespace transit {
namespace {
const float PI2 = 6.2831853f;
inline float clamp(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
inline float mix(float a, float b, float k) { return a + (b - a) * k; }
inline uint32_t hash(uint32_t x) { x ^= x >> 16; x *= 0x7feb352d; x ^= x >> 15; x *= 0x846ca68b; return x ^ x >> 16; }
inline float rnd(uint32_t x) { return (float)(hash(x) >> 8) / 16777216.f; }
float smooth(float x) { return x * x * (3 - 2 * x); }
float noise1(float x, float y, uint32_t s) {
  const int xi = (int)floorf(x), yi = (int)floorf(y);
  const float fx = smooth(x - xi), fy = smooth(y - yi);
#define AT(i, j) rnd((uint32_t)((xi + i) * 374761 + (yi + j) * 668265) ^ s)
  return mix(mix(AT(0, 0), AT(1, 0), fx), mix(AT(0, 1), AT(1, 1), fx), fy);
#undef AT
}
float cloud(float x, float y, uint32_t s) { return noise1(x * .06f, y * .06f, s) * .6f + noise1(x * .15f, y * .15f, s + 7) * .28f + noise1(x * .4f, y * .4f, s + 13) * .12f; }

float eased(Ease e, float x) {
  x = clamp(x, 0, 1);
  switch (e) {
  case IN: return x * x;
  case OUT: return 1 - (1 - x) * (1 - x);
  case INOUT: return smooth(x);
  case BACK: { const float c = 1.9f; const float y = x - 1; return 1 + (c + 1) * y * y * y + c * y * y; }
  case BOUNCE: {
    float y = x; const float n = 7.5625f, d = 2.75f;
    if (y < 1 / d) return n * y * y;
    if (y < 2 / d) { y -= 1.5f / d; return n * y * y + .75f; }
    if (y < 2.5f / d) { y -= 2.25f / d; return n * y * y + .9375f; }
    y -= 2.625f / d; return n * y * y + .984375f;
  }
  default: return x;
  }
}

// When a place has its turn, 0..1.
float turnOf(const Recipe &r, float x, float y, uint32_t s) {
  const float nx = x / (W - 1), ny = y / (H - 1), px = x - r.ox * (W - 1), py = y - r.oy * (H - 1);
  const float far = hypotf(fmaxf(r.ox, 1 - r.ox) * W, fmaxf(r.oy, 1 - r.oy) * H);
  float v;
  switch (r.order) {
  case RANDOM:  v = rnd((uint32_t)(x * 7.3f) * 8191 + (uint32_t)(y * 5.1f) * 131 + s); break;
  case LEFT:    v = nx; break;
  case RIGHT:   v = 1 - nx; break;
  case UP:      v = ny; break;
  case DOWN:    v = 1 - ny; break;
  case CORNER:  v = (fabsf(px) + fabsf(py) * 1.4f) / (fmaxf(r.ox, 1 - r.ox) * W + fmaxf(r.oy, 1 - r.oy) * H * 1.4f); break;
  case CENTER:  v = hypotf(px, py) / far; break;
  case EDGE:    v = 1 - hypotf(px, py) / far; break;
  case SPIRAL:  v = fmodf(hypotf(px, py) / far * 2 + (atan2f(py, px) / PI2 + .5f), 1.f) * .45f + hypotf(px, py) / far * .55f; break;
  case NOISE:   v = clamp((cloud(x, y, s) - .12f) * 1.3f, 0, 1); break;
  case CHECKER: v = (((int)(x / 16) + (int)(y / 16)) & 1) * .5f + .5f * nx; break;
  case BLINDS:  { const float k = nx * (r.count ? r.count : 8); v = k - floorf(k); break; }
  case CLOCK:   v = atan2f(px, -py) / PI2; if (v < 0) v += 1; break;
  case DIAMOND: v = (fabsf(px) + fabsf(py) * 1.6f) / (W * .5f + H * .8f); break;
  case HEART: { const float hx = px / 30, hy = -py / 28 + .25f, q = hypotf(hx, hy) + 1e-3f, a = atan2f(hx, hy); const float aa = fabsf(a) / 3.14159f;
                const float edge = (13 * aa - 22 * aa * aa + 10 * aa * aa * aa) / (6 - 5 * aa); v = clamp(q / (edge + .25f) * .17f, 0, 1); break; }
  case STAR:  { const float q = hypotf(px, py), a = atan2f(px, -py), k = fabsf(fmodf(a + PI2, PI2 / 5) / (PI2 / 5) - .5f) * 2; v = clamp(q / (40 + 62 * k) * .56f, 0, 1); break; }
  default:      v = 0;
  }
  if (r.noise > 0 && r.order != NOISE) v = v * (1 - r.noise) + cloud(x, y, s) * r.noise;
  return clamp(v, 0, 1);
}

inline void put(uint8_t *o, const uint8_t *c, int a) {              // a 0..256
  if (a >= 256) { o[0] = c[0]; o[1] = c[1]; o[2] = c[2]; return; }
  for (int k = 0; k < 3; k++) o[k] = (uint8_t)(o[k] + ((c[k] - o[k]) * a >> 8));
}
inline void lit(uint8_t *o, const uint8_t *c, int light) { for (int k = 0; k < 3; k++) { const int v = c[k] * light >> 8; o[k] = (uint8_t)(v > 255 ? 255 : v); } }
void fill(uint8_t *o, int32_t rgb) { if (rgb < 0) rgb = 0; for (int i = 0; i < N; i++) { o[i * 3] = rgb >> 16; o[i * 3 + 1] = rgb >> 8; o[i * 3 + 2] = rgb; } }
inline const uint8_t *at(const uint8_t *p, int x, int y) { return p + (y * W + x) * 3; }
const uint8_t kBlack[3] = {0, 0, 0};

// ---------------------------------------------------------------- cutting
int jig(int i, int j, uint32_t s) { return hash(i * 92821 + j * 68917 + s) & 1 ? 1 : -1; }      // which way a tab goes
void cutUp(const Recipe &r, Room &m) {
  const int z = r.size;
  const uint32_t s = m.seed;
  const int cols = (W + z - 1) / z, rows = (H + z - 1) / z;
  int n = 0;
  struct Seed { uint8_t x, y; } sd[160];
  int seeds = 0;
  if (r.cut == SHARD) { seeds = N / (z * z) + 1; if (seeds > 160) seeds = 160; for (int i = 0; i < seeds; i++) sd[i] = {(uint8_t)(rnd(s + i * 2) * W), (uint8_t)(rnd(s + i * 2 + 1) * H)}; }
  for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
    int id = 0;
    switch (r.cut) {
    case GRID: id = y / z * cols + x / z; break;
    case BRICK: { const int h = z / 2 > 1 ? z / 2 : 2, row = y / h; id = row * (cols + 1) + (x + (row & 1 ? z / 2 : 0)) / z; break; }
    case TRI: { const int cx = x / z, cy = y / z, u = x % z, v = y % z; const bool a = (cx + cy) & 1 ? u > v : u + v >= z; id = (cy * cols + cx) * 2 + a; break; }
    case HONEY: {
      const float q = (float)x / (z * .75f); const int c0 = (int)q; float best = 1e9f;
      for (int c = c0 - 1; c <= c0 + 1; c++) for (int rr = -1; rr <= 1; rr++) {
        const int k = (int)floorf((y - (c & 1 ? z * .43f : 0)) / (z * .87f)) + rr;
        const float hx = c * z * .75f, hy = k * z * .87f + (c & 1 ? z * .43f : 0), d = (x - hx) * (x - hx) + (y - hy) * (y - hy);
        if (d < best) { best = d; id = (k + 1 < 0 ? 0 : k + 1) * ((int)(W / (z * .75f)) + 3) + c + 1; }
      }
      break;
    }
    case JIGSAW: {                                                  // squares with round tabs, out or in by chance
      int cx = x / z, cy = y / z; const float u = (x % z + .5f) / z - .5f, v = (y % z + .5f) / z - .5f, q = .17f, in = .10f;
      // the tab on the border to the right, left, below, above
      if (u > 0) { const int g = jig(cx, cy, s); const float d = hypotf(u - .5f + g * -in * -1, v); if (g < 0 && d < q && cx < cols - 1) cx++; }
      else { const int g = jig(cx - 1, cy, s); const float d = hypotf(u + .5f - in, v); if (g > 0 && d < q && cx > 0) cx--; }
      if (cx == x / z) {
        if (v > 0) { const int g = jig(cx, cy + 999, s); const float d = hypotf(v - .5f + in, u); if (g < 0 && d < q && cy < rows - 1) cy++; }
        else { const int g = jig(cx, cy + 998, s); const float d = hypotf(v + .5f - in, u); if (g > 0 && d < q && cy > 0) cy--; }
      }
      id = cy * cols + cx;
      break;
    }
    case SHARD: { int best = 1 << 30; for (int i = 0; i < seeds; i++) { const int dx = x - sd[i].x, dy = y - sd[i].y, d = dx * dx + dy * dy; if (d < best) { best = d; id = i; } } break; }
    case COLUMNS: id = x / z; break;
    case ROWS: id = y / z; break;
    case RINGS: id = (int)(hypotf(x - r.ox * W, y - r.oy * H) / z); break;
    case SECTORS: { float a = atan2f(y - r.oy * H, x - r.ox * W) / PI2 + .5f; id = (int)(a * z) % z; break; }
    default: id = y * W + x;
    }
    if (id >= (int)(sizeof m.p / sizeof m.p[0])) id %= (int)(sizeof m.p / sizeof m.p[0]);
    m.piece[y * W + x] = (uint16_t)id;
    if (id >= n) n = id + 1;
  }
  m.pieces = n;
  // the middle of each, and its turn
  memset(m.p, 0, sizeof(Room::Piece) * n);
  for (int i = 0; i < N; i++) { Room::Piece &p = m.p[m.piece[i]]; p.cx += i % W; p.cy += i / W; p.r1 += 1; }
  for (int i = 0; i < n; i++) {
    Room::Piece &p = m.p[i];
    if (p.r1 > 0) { p.cx /= p.r1; p.cy /= p.r1; }
    p.delay = turnOf(r, p.cx, p.cy, s);
    p.r1 = rnd(s + i * 3 + 1) * 2 - 1; p.r2 = rnd(s + i * 3 + 2) * 2 - 1; p.r3 = rnd(s + i * 3 + 3) * 2 - 1;
  }
}

// ---------------------------------------------------------------- flying
typedef Room::Way Way;
// Where a piece is, u of the way out: 0 in its place, 1 gone.
void wayOf(const Recipe &r, const Motion &g, const Room::Piece &p, float u, Way &w) {
  const float e = eased(g.ease, u), ox = r.ox * W, oy = r.oy * H;
  float x = p.cx, y = p.cy, vx = x - ox, vy = y - oy, light = 1;
  const float d = hypotf(vx, vy) + .001f;
  if (g.tornado) {                                                  // up a funnel: narrow below, wide above, the near side bright
    const float turn = atan2f(vy, vx) + PI2 * (g.swirl != 0 ? g.swirl : 3) * e * (1 + .4f * p.r1), up = e * (H + 26 + 14 * p.r2), top = clamp((oy + 26 - (y - up)) / 90, 0, 1);
    const float rad = mix(d, 3 + 34 * top, clamp(e * 2.2f, 0, 1));
    x = ox + cosf(turn) * rad; y = y - up + sinf(turn) * rad * .22f; light = 1 + .35f * sinf(turn) * clamp(e * 3, 0, 1);
  } else {
    if (g.swirl != 0) {
      const float a = PI2 * g.swirl * e, c = cosf(a), s = sinf(a), k = 1 + g.burst * e / d;
      x = ox + (vx * c - vy * s) * k; y = oy + (vx * s + vy * c) * k;
    } else if (g.burst != 0) { x += vx / d * g.burst * e * (1 + .35f * p.r3); y += vy / d * g.burst * e * (1 + .35f * p.r3); }
    x += g.dx * e + g.jitter * p.r1 * e;
    y += g.dy * e + g.jitter * p.r2 * e + g.gravity * e * e - g.lift * 4 * e * (1 - e) * (.6f + .4f * p.r3);
  }
  const float a = PI2 * g.spin * e * (g.spin < 0 ? 1 : (p.r1 > 0 ? 1 : -1)) * (.5f + .5f * fabsf(p.r2)), k = mix(1, g.scale, e);
  w.x = x; w.y = y; w.c = cosf(a) * k; w.s = sinf(a) * k; w.light = light;
  w.a = g.fade ? (int)(256 * (1 - e)) : 256;
  w.seen = u < 1 && k > .02f && w.a > 3;
}
// Pictures of `from` in pieces over what stands in `out`. come: they gather instead of leaving.
void fly(const Recipe &r, Room &m, const Motion &g, const uint8_t *from, float t, bool come, uint8_t *out) {
  const float span = 1 - r.spread;
  if (r.cut == DUST) {                                              // each point by itself: no turning, its turn from the table
    const int z = r.size;
    for (int y = 0; y < H; y += z) for (int x = 0; x < W; x += z) {
      const int i = y * W + x;
      float u = clamp((t - m.delay[i] / 255.f * r.spread) / span, 0, 1);
      if (come) u = 1 - u;
      if (u >= 1) continue;
      if (u <= 0) { for (int v = 0; v < z && y + v < H; v++) for (int h = 0; h < z && x + h < W; h++) memcpy(out + (i + v * W + h) * 3, from + (i + v * W + h) * 3, 3); continue; }
      Room::Piece p = {(float)x, (float)y, 0, rnd(m.seed + i * 3) * 2 - 1, rnd(m.seed + i * 3 + 1) * 2 - 1, rnd(m.seed + i * 3 + 2) * 2 - 1};
      Way w;
      wayOf(r, g, p, u, w);
      const int nx = (int)(w.x + .5f), ny = (int)(w.y + .5f);
      if (!w.seen || nx < 0 || ny < 0 || nx >= W || ny >= H) continue;
      uint8_t c[3];
      lit(c, from + i * 3, (int)(w.light * 256));
      for (int v = 0; v < z && ny + v < H; v++) for (int h = 0; h < z && nx + h < W; h++) put(out + ((ny + v) * W + nx + h) * 3, c, w.a);
    }
    return;
  }
  Way *way = m.way;
  const int n = m.pieces;
  for (int i = 0; i < n; i++) {
    float u = clamp((t - m.p[i].delay * r.spread) / span, 0, 1);
    if (come) u = 1 - u;
    wayOf(r, g, m.p[i], u, way[i]);
    way[i].still = u <= 0;                                          // in its place: copied as it is
  }
  for (int i = 0; i < N; i++) if (way[m.piece[i]].still) memcpy(out + i * 3, from + i * 3, 3);
  for (int i = 0; i < N; i++) {
    const int id = m.piece[i];
    const Way &w = way[id];
    if (w.still || !w.seen) continue;
    const float dx = i % W - m.p[id].cx, dy = i / W - m.p[id].cy;
    uint8_t c[3];
    const uint8_t *q = from + i * 3;
    if (w.light != 1) { lit(c, q, (int)(w.light * 256)); q = c; }
    const float x = w.x + dx * w.c - dy * w.s, y = w.y + dx * w.s + dy * w.c;
    const int nx = (int)floorf(x + .5f), ny = (int)floorf(y + .5f);
    if (nx >= 0 && ny >= 0 && nx < W && ny < H) put(out + (ny * W + nx) * 3, q, w.a);
    if (w.s != 0) {                                                 // turned: a second mark half a point on closes the holes
      const int hx = (int)floorf(x + (w.c - w.s) * .5f + .5f), hy = (int)floorf(y + (w.s + w.c) * .5f + .5f);
      if ((hx != nx || hy != ny) && hx >= 0 && hy >= 0 && hx < W && hy < H) put(out + (hy * W + hx) * 3, q, w.a);
    }
  }
}
// Cards that turn over: each piece narrows, and is the other picture when it widens.
void cards(const Recipe &r, Room &m, const uint8_t *a, const uint8_t *b, float t, uint8_t *out) {
  const float span = 1 - r.spread;
  Way *card = m.way;                                                // c: how much narrower, 0 edge on; still: turned over
  const int n = m.pieces;
  for (int i = 0; i < n; i++) {
    const float u = eased(r.go.ease, clamp((t - m.p[i].delay * r.spread) / span, 0, 1)), c = cosf(u * 3.14159f);
    card[i].still = c < 0; card[i].c = fabsf(c) < .04f ? 0 : 1 / fabsf(c);
  }
  const bool down = r.cut == ROWS;
  for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
    const int i = y * W + x, id = m.piece[i];
    const Way &c = card[id];
    uint8_t *o = out + i * 3;
    const float mx = m.p[id].cx, my = m.p[id].cy;
    const int sx = down ? x : (int)floorf(mx + (x - mx) * c.c + .5f), sy = down ? (int)floorf(my + (y - my) * c.c + .5f) : y;
    if (!c.c || sx < 0 || sy < 0 || sx >= W || sy >= H || m.piece[sy * W + sx] != m.piece[i]) { memcpy(o, kBlack, 3); continue; }
    lit(o, at(c.still ? b : a, sx, sy), (int)(256 / (c.c > 3 ? 3 : c.c) * .65f + 90));
  }
}

// ---------------------------------------------------------------- a front that goes over the picture
void front(const Recipe &r, Room &m, const uint8_t *a, const uint8_t *b, float t, uint8_t *out) {
  const float soft = r.soft < .004f ? .004f : r.soft, wide = r.edges ? r.edgeWidth : 0, go = eased(r.ease, t) * (1 + soft + wide * 2) - wide;
  const float ox = r.ox * W, oy = r.oy * H;
  for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
    const int i = y * W + x;
    const float d = go - m.delay[i] / 255.f;                        // > 0: the front has been here
    uint8_t *o = out + i * 3;
    int sx = x, sy = y;
    if (r.lens != 0 && fabsf(d) < .16f) {                           // glass at the front
      const float k = (1 - fabsf(d) / .16f) * r.lens, vx = x - ox, vy = y - oy, q = hypotf(vx, vy) + .01f;
      sx = (int)clamp(x + vx / q * k, 0, W - 1); sy = (int)clamp(y + vy / q * k, 0, H - 1);
    }
    const float in = clamp(d / soft, 0, 1);
    if (r.via >= 0) {                                               // through a colour: first the old into it, then the new out of it
      const uint8_t c[3] = {(uint8_t)(r.via >> 16), (uint8_t)(r.via >> 8), (uint8_t)r.via};
      if (in < .5f) { memcpy(o, at(a, sx, sy), 3); put(o, c, (int)(in * 512)); } else { memcpy(o, c, 3); put(o, at(b, sx, sy), (int)((in - .5f) * 512)); }
    } else if (in <= 0) memcpy(o, at(a, sx, sy), 3);
    else if (in >= 1) memcpy(o, at(b, sx, sy), 3);
    else { memcpy(o, at(a, sx, sy), 3); put(o, at(b, sx, sy), (int)(in * 256)); }
    if (r.edges && d > -wide && d < wide) {                         // from the first colour, ahead of the front, to the last behind it
      const float k = (d + wide) / (2 * wide) * (r.edges + 1) - 1;
      const int j = (int)floorf(k);
      const float f = k - j;
      const uint32_t c0 = r.edge[j < 0 ? 0 : j >= r.edges ? r.edges - 1 : j], c1 = r.edge[j + 1 >= r.edges ? r.edges - 1 : j + 1];
      const uint8_t c[3] = {(uint8_t)mix(c0 >> 16 & 255, c1 >> 16 & 255, f), (uint8_t)mix(c0 >> 8 & 255, c1 >> 8 & 255, f), (uint8_t)mix(c0 & 255, c1 & 255, f)};
      put(o, c, (int)(256 * (k < 0 ? k + 1 : k > r.edges - 1 ? r.edges - k : 1)));
    }
  }
}

// ---------------------------------------------------------------- the picture itself bent
void bend(const Recipe &r, Room &m, const uint8_t *a, const uint8_t *b, float t, uint8_t *out) {
  const float e = eased(r.ease, t), ox = r.ox * W, oy = r.oy * H;
  const bool slides = r.shiftx != 0 || r.shifty != 0;
  const float mid = slides ? 0 : clamp((e - .35f) / .3f, 0, 1);     // the two change over in the middle
  const float hump = sinf(e * 3.14159f), wave = r.wave * hump, block = 1 + r.pixel * hump;
  const float white = r.squash != 0 ? clamp(1 - fabsf(t - .5f) * 5, 0, 1) : 0;
  for (int y = 0; y < H; y++) {
    const float jump = r.glitch != 0 && rnd(m.seed + (y / 3) * 31 + (int)(t * 22) * 977) < hump * .7f ? (rnd(m.seed + y / 3 * 17 + (int)(t * 22) * 71) * 2 - 1) * r.glitch * hump : 0;
    for (int x = 0; x < W; x++) {
      uint8_t *o = out + (y * W + x) * 3;
      float px = x, py = y;
      if (block > 1.5f) { px = (floorf(px / block) + .5f) * block; py = (floorf(py / block) + .5f) * block; if (px > W - 1) px = W - 1; if (py > H - 1) py = H - 1; }
      px += jump;
      if (wave != 0) { px += sinf(py * r.freq + t * 14) * wave; py += cosf(px * r.freq * .7f + t * 11) * wave * .5f; }
      uint8_t c[2][3];
      for (int k = mid >= 1 ? 1 : 0; k < (mid > 0 || slides ? 2 : 1); k++) {        // the old one goes out bent, the new one comes in unbending
        const float u = k ? 1 - e : e;
        float qx = px, qy = py;
        if (slides) { qx -= (k ? r.shiftx * (e - 1) : r.shiftx * e) * W; qy -= (k ? r.shifty * (e - 1) : r.shifty * e) * H; }
        float vx = qx - ox, vy = qy - oy;
        if (r.squash != 0) { const float s1 = clamp(1 - u * 2.2f, .02f, 1), s2 = clamp(1 - (u * 2.2f - 1) * 1.2f, .01f, 1); vy /= s1; vx /= u * 2.2f > 1 ? s2 : 1; }
        if (r.zoom != 0) { const float z = r.zoom > 0 ? 1 + r.zoom * u : 1 / (1 - r.zoom * u); const float zz = k && r.zoom > 0 ? 1 / z : z; vx /= zz; vy /= zz; }
        if (r.swirl != 0) { const float q = hypotf(vx, vy) / (W * .5f), g = PI2 * r.swirl * u * (q < 1 ? (1 - q) * (1 - q) + .15f : .15f) * (k ? -1 : 1), cc = cosf(g), ss = sinf(g), w = vx * cc - vy * ss; vy = vx * ss + vy * cc; vx = w; }
        const int ix = (int)floorf(vx + ox + .5f), iy = (int)floorf(vy + oy + .5f);
        const uint8_t *s = k ? b : a;
        const bool there = ix >= 0 && iy >= 0 && ix < W && iy < H;
        if (r.split != 0 && there) {
          const int d = (int)(r.split * hump), l = ix - d < 0 ? 0 : ix - d, h = ix + d >= W ? W - 1 : ix + d;
          c[k][0] = at(s, l, iy)[0]; c[k][1] = at(s, ix, iy)[1]; c[k][2] = at(s, h, iy)[2];
        } else memcpy(c[k], there ? at(s, ix, iy) : kBlack, 3);
        if (slides && k && there) { memcpy(o, c[1], 3); goto done; }
      }
      if (slides) { memcpy(o, c[0], 3); }
      else if (mid <= 0) memcpy(o, c[0], 3);
      else if (mid >= 1) memcpy(o, c[1], 3);
      else { memcpy(o, c[0], 3); put(o, c[1], (int)(mid * 256)); }
    done:
      if (white > 0 && (o[0] | o[1] | o[2])) { static const uint8_t w[3] = {235, 245, 255}; put(o, w, (int)(white * 230)); }
    }
  }
}

// ---------------------------------------------------------------- a leaf turned over, a cube
void leaf(const Recipe &r, const uint8_t *a, const uint8_t *b, float t, uint8_t *out) {
  const float g = r.angle * PI2 / 360, nx = cosf(g), ny = sinf(g), e = eased(r.ease, t);
  const float lo = fminf(0, nx * W) + fminf(0, ny * H), hi = fmaxf(0, nx * W) + fmaxf(0, ny * H), len = hi - lo, line = hi - e * len * 1.02f;
  for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
    const float s = x * nx + y * ny;
    uint8_t *o = out + (y * W + x) * 3;
    if (s > line) { const float sh = clamp((s - line) / 14, 0, 1); lit(o, at(b, x, y), (int)(110 + 146 * sh)); continue; }     // the flap's shadow
    const int fx = (int)(x + 2 * (line - s) * nx + .5f), fy = (int)(y + 2 * (line - s) * ny + .5f);
    if (fx >= 0 && fy >= 0 && fx < W && fy < H) {                   // the back of the leaf: pale, brighter where it bends
      const uint8_t *q = at(a, fx, fy);
      const float k = clamp((line - s) / 16, 0, 1);
      for (int c = 0; c < 3; c++) o[c] = (uint8_t)clamp((q[c] * .35f + 70) * (1.5f - .7f * k), 0, 255);
    } else memcpy(o, at(a, x, y), 3);
  }
}
void cube(const Recipe &r, const uint8_t *a, const uint8_t *b, float t, uint8_t *out) {
  const bool down = fabsf(r.angle) >= 45 && fabsf(r.angle) <= 135;
  const float dir = r.angle < 0 || r.angle > 135 ? -1 : 1, g = eased(r.ease, t) * 1.5708f, L = down ? H : W, M = down ? W : H, z0 = L * 1.6f;
  for (int u = 0; u < (int)L; u++) {
    // the eye's ray through column u meets one of the two faces, half L from the axis
    const float s = (u - L / 2 + .5f) * dir, h = L / 2;
    float best = 1e9f, su = 0; int face = -1;
    for (int k = 0; k < 2; k++) {
      const float q = k ? g - 1.5708f : g, c = cosf(q), n = sinf(q);        // the face's normal is turned by q
      // a point on the face: axis + normal*h + along*w; the eye stands z0 before the nearest face
      const float den = c * z0 + 0 * n, ex = s / z0;                        // x = ex * z, z the distance from the eye
      const float ax = -n * h, az = z0 + h - c * h, bx = c, bz = -n * 1.f;  // the point w: (ax + bx w, az - bz w)
      const float w = (ex * az - ax) / (bx + ex * bz);
      const float z = az - bz * w;
      (void)den;
      if (fabsf(w) <= h && z > 0 && z < best) { best = z; su = w * dir + L / 2; face = k; }
    }
    const float grow = face < 0 ? 0 : best / z0;
    const int light = face < 0 ? 0 : (int)(256 * clamp(1.75f - .75f * grow, .3f, 1));
    for (int v = 0; v < (int)M; v++) {
      const int sv = (int)floorf((v - M / 2 + .5f) * grow + M / 2);
      const int iu = (int)su, x = down ? v : u, y = down ? u : v;
      uint8_t *o = out + (y * W + x) * 3;
      if (face < 0 || sv < 0 || sv >= (int)M || iu < 0 || iu >= (int)L) { memcpy(o, kBlack, 3); continue; }
      lit(o, down ? at(face ? b : a, sv, iu) : at(face ? b : a, iu, sv), light);
    }
  }
}

// ---------------------------------------------------------------- pixels grow, change their colours by magic, and break up into the new picture
void mosaic(const Recipe &r, Room &m, const uint8_t *a, const uint8_t *b, float t, uint8_t *out) {
  const float span = 1 - r.spread;
  for (int cy = 0; cy < H; cy += 16) for (int cx = 0; cx < W; cx += 16) {
    const float u = clamp((t - m.delay[(cy + 8) * W + cx + 8] / 255.f * r.spread) / span, 0, 1), far = 1 - fabsf(2 * u - 1);      // 0 at both ends, 1 in the middle
    const int s = far < .12f ? 1 : far < .30f ? 2 : far < .48f ? 4 : far < .72f || r.size <= 8 ? 8 : 16;
    for (int y = cy; y < cy + 16; y += s) for (int x = cx; x < cx + 16; x += s) {
      const uint32_t id = (uint32_t)(y * W + x) + m.seed;
      const float k = smooth(clamp((u - .36f - .12f * rnd(id)) / .16f, 0, 1)), spark = k > 0 && k < 1 ? 1 - fabsf(2 * k - 1) : 0;    // each turns in its own moment, with a flash
      int sum[2][3] = {};
      for (int v = y; v < y + s; v++) for (int h = x; h < x + s; h++) for (int c = 0; c < 3; c++) { if (k < 1) sum[0][c] += at(a, h, v)[c]; if (k > 0) sum[1][c] += at(b, h, v)[c]; }
      const float hue = rnd(id + 99) * PI2 + t * 9;
      uint8_t q[3];
      for (int c = 0; c < 3; c++) q[c] = (uint8_t)clamp(mix(sum[0][c], sum[1][c], k) / (s * s) + spark * (110 + 110 * cosf(hue + c * 2.094f)), 0, 255);
      const float lit_ = 1 + .25f * far * sinf(t * 25 + rnd(id + 7) * PI2);                 // they shimmer while they are big
      for (int c = 0; c < 3; c++) q[c] = (uint8_t)clamp(q[c] * lit_, 0, 255);
      for (int v = y; v < y + s; v++) for (int h = x; h < x + s; h++) memcpy(out + (v * W + h) * 3, q, 3);
    }
  }
}

// ---------------------------------------------------------------- the points of one picture become the other's
int keyOf(const uint8_t *c, uint8_t by, uint32_t i) {
  const int l = (c[0] * 3 + c[1] * 6 + c[2]) / 10;
  if (by == 2) return (int)(hash(i) & 1023);
  if (by == 0) return l * 4;
  const int hi = c[0] > c[1] ? (c[0] > c[2] ? c[0] : c[2]) : (c[1] > c[2] ? c[1] : c[2]), lo = c[0] < c[1] ? (c[0] < c[2] ? c[0] : c[2]) : (c[1] < c[2] ? c[1] : c[2]), d = hi - lo;
  if (d < 14) return l / 2;
  const float h = hi == c[0] ? (float)(c[1] - c[2]) / d : hi == c[1] ? 2 + (float)(c[2] - c[0]) / d : 4 + (float)(c[0] - c[1]) / d;
  return 128 + (int)((h < 0 ? h + 6 : h) * 149);
}
void sortInto(const uint8_t *p, uint16_t *out, uint8_t by, uint32_t seed, uint16_t *many) {       // points in the order of their key; a step of 7 breaks the rows up
  memset(many, 0, 1025 * sizeof *many);
  for (int i = 0; i < N; i++) many[keyOf(p + i * 3, by, i + seed) + 1]++;
  for (int k = 0; k < 1024; k++) many[k + 1] += many[k];
  for (int j = 0; j < N; j++) { const int i = j * 3079 % N; out[many[keyOf(p + i * 3, by, i + seed)]++] = (uint16_t)i; }
}
void change(const Recipe &r, Room &m, const uint8_t *a, const uint8_t *b, float t, uint8_t *out) {
  fill(out, r.via);
  const float span = 1 - r.spread;
  for (int k = 0; k < N; k++) {
    const int i = m.piece[k], j = m.to[k];
    const float u = eased(r.ease, clamp((t - m.delay[i] / 255.f * r.spread) / span, 0, 1));
    const float x0 = i % W, y0 = i / W, x1 = j % W, y1 = j / W, lift = r.arc * 4 * u * (1 - u);
    const float dx = x1 - x0, dy = y1 - y0, q = hypotf(dx, dy) + .01f;
    const int x = (int)(x0 + dx * u - dy / q * lift + .5f), y = (int)(y0 + dy * u + dx / q * lift * .6f + .5f);
    if (x < 0 || y < 0 || x >= W || y >= H) continue;
    uint8_t c[3];
    memcpy(c, a + i * 3, 3);
    put(c, b + j * 3, (int)(u * 256));
    uint8_t *o = out + (y * W + x) * 3;
    for (int n = 0; n < 3; n++) if (c[n] > o[n]) o[n] = c[n];
  }
}
}  // namespace

void begin(const Recipe &r, Room &m, const uint8_t *a, const uint8_t *b, uint32_t seed) {
  m.seed = seed;
  m.pieces = 0;
  if (r.kind == SCENE) sceneBegin(m);
  else if (r.kind == PIECES && r.cut != DUST) cutUp(r, m);
  else for (int i = 0; i < N; i++) {
    float v = r.order == DARK ? 1 - (a[i * 3] * 3 + a[i * 3 + 1] * 6 + a[i * 3 + 2]) / 2550.f : turnOf(r, i % W, i / W, seed);
    m.delay[i] = (uint8_t)(clamp(v, 0, 1) * 255);
  }
  if (r.kind == MASK) {     // spread over the whole time, whatever the chance made
    int lo = 255, hi = 0;
    for (int i = 0; i < N; i++) { if (m.delay[i] < lo) lo = m.delay[i]; if (m.delay[i] > hi) hi = m.delay[i]; }
    if (hi > lo) for (int i = 0; i < N; i++) m.delay[i] = (uint8_t)((m.delay[i] - lo) * 255 / (hi - lo));
  }
  if (r.kind == MORPH) { sortInto(a, m.piece, r.by, seed, m.many); sortInto(b, m.to, r.by, seed + 5, m.many); }
}

void draw(const Recipe &r, Room &m, const uint8_t *a, const uint8_t *b, float t, uint8_t *out) {
  if (t <= 0) { memcpy(out, a, N * 3); return; }
  if (t >= 1) { memcpy(out, b, N * 3); return; }
  switch (r.kind) {
  case PIECES:
    if (r.go.flip && r.cut != DUST) { cards(r, m, a, b, t, out); break; }
    if (r.who == LEAVES) { memcpy(out, b, N * 3); fly(r, m, r.go, a, t, false, out); }
    else if (r.who == COMES) { memcpy(out, a, N * 3); fly(r, m, r.come, b, t, true, out); }
    else { fill(out, r.via); if (t < .64f) fly(r, m, r.go, a, t / .64f, false, out); if (t > .3f) fly(r, m, r.come, b, (t - .3f) / .7f, true, out); }      // the new ones are on their way before the last have left
    break;
  case MASK: front(r, m, a, b, t, out); break;
  case WARP: bend(r, m, a, b, t, out); break;
  case MORPH: change(r, m, a, b, t, out); break;
  case FOLD: leaf(r, a, b, t, out); break;
  case SCENE: sceneDraw(r, m, a, b, t, out); break;
  case MOSAIC: mosaic(r, m, a, b, t, out); break;
  default: cube(r, a, b, t, out);
  }
}

// ================================================================ a recipe from its text
namespace {
const char *const kKind[] = {"pieces", "mask", "warp", "morph", "fold", "cube", "mosaic", "scene", nullptr};
const char *const kCut[] = {"dust", "grid", "brick", "tri", "hex", "jigsaw", "shard", "columns", "rows", "rings", "sectors", nullptr};
const char *const kOrder[] = {"together", "random", "left", "right", "up", "down", "corner", "center", "edge", "spiral", "noise", "checker", "blinds", "clock", "diamond", "heart", "star", "dark", nullptr};
const char *const kEase[] = {"linear", "in", "out", "inout", "back", "bounce", nullptr};
const char *const kWho[] = {"out", "in", "both", nullptr};
const char *const kMood[] = {"auto", "fire", "ice", "acid", "spark", "glass", "wood", "sand", "wind", "slide", "cards", "paper", "magic", "water", "machine", "tube", "chime", "thunder", "sea", "steps", "airy", "film", "boom", "blip", "theremin", "lens", nullptr};
const char *const kScene[] = {"cloud", "storm", "wave", "campfire", "snow", "balloon", "runs", "butterfly", "smoke", "wand", "curtain", "twister", "vhold", "testcard", "film_run", "film_speed", "film_melt", "film_tear", "focus", "meteor", "hyper", "ufo", "jaws", "salute", "kaleido", "munch", "dragon", nullptr};
const char *const kBy[] = {"light", "hue", "random", nullptr};
int word(JsonVariantConst v, const char *const *list, int def) {
  if (v.isNull()) return def;
  const char *s = v | "";
  for (int i = 0; list[i]; i++) if (!strcmp(list[i], s)) return i;
  return -1;
}
float num(JsonObjectConst o, const char *k, float def, float lo, float hi) { return clamp(o[k] | def, lo, hi); }
int32_t colour(JsonVariantConst v) {
  const char *s = v | "";
  if (*s == '#') s++;
  uint32_t c = 0; int n = 0;
  for (; s[n]; n++) { const char q = s[n] | 32; const int d = q >= '0' && q <= '9' ? q - '0' : q >= 'a' && q <= 'f' ? q - 'a' + 10 : -1; if (d < 0) return -2; c = c << 4 | d; }
  return n == 6 ? (int32_t)c : -2;
}
// What it is like, by what it does: how it sounds and what the strip shows (transit_score.h).
Mood moodOf(const Recipe &r) {
  const Motion &g = r.who == COMES ? r.come : r.go;
  switch (r.kind) {
  case MASK: {
    if (r.lens != 0) return WATER;
    if (!r.edges) return r.order == NOISE ? SAND : CHIME;
    if (r.noise < .2f && r.order != NOISE) return CHIME;
    const uint32_t c = r.edge[r.edges / 2]; const int R = c >> 16 & 255, G = c >> 8 & 255, B = c & 255;
    if (R > B + 60 && R + 20 >= G) return FIRE;
    if (G > B + 60) return ACID;
    return r.order == EDGE || r.soft > .08f ? ICE : SPARK;
  }
  case PIECES:
    if (g.flip && r.cut != DUST) return CARDS;
    if (g.tornado || fabsf(g.swirl) > .5f) return WIND;
    if (r.cut == DUST) return SAND;
    if (r.cut == SHARD) return GLASS;
    return r.cut == COLUMNS || r.cut == ROWS ? SLIDE : WOOD;
  case WARP:
    if (r.squash != 0) return TUBE;
    if (r.shiftx != 0 || r.shifty != 0) return SLIDE;
    if (r.glitch != 0 || r.pixel != 0) return MACHINE;
    return r.wave != 0 ? WATER : WIND;
  case MORPH: case MOSAIC: return MAGIC;
  case SCENE: {
    static const Mood kOf[] = {AIRY, THUNDER, SEA, FIRE, ICE, AIRY, STEPS, MAGIC, SAND, MAGIC, PAPER, WIND, TUBE, TUBE, FILM, FILM, FILM, FILM, LENS, BOOM, BOOM, THEREMIN, BOOM, BOOM, MAGIC, BLIP, FIRE};
    return kOf[r.scene];
  }
  case FOLD: return PAPER;
  default: return SLIDE;
  }
}
const char *motion(JsonObjectConst o, Motion &g) {
  g.dx = num(o, "dx", 0, -300, 300); g.dy = num(o, "dy", 0, -300, 300); g.gravity = num(o, "gravity", 0, -400, 400); g.burst = num(o, "burst", 0, -200, 300);
  g.jitter = num(o, "jitter", 0, 0, 200); g.lift = num(o, "lift", 0, -80, 80); g.spin = num(o, "spin", 0, -6, 6); g.swirl = num(o, "swirl", 0, -6, 6); g.scale = num(o, "scale", 1, 0, 6);
  g.fade = o["fade"] | false; g.flip = o["flip"] | false; g.tornado = o["tornado"] | false;
  const int e = word(o["ease"], kEase, IN);
  if (e < 0) return "ease: linear, in, out, inout, back или bounce";
  g.ease = (Ease)e;
  return nullptr;
}
}  // namespace

const char *read(JsonObjectConst o, Recipe &r) {
  memset(&r, 0, sizeof r);
  const char *n = o["name"] | "";
  if (strlen(n) < 2 || strlen(n) >= sizeof r.name) return "name: от 2 до 31 знака";
  strcpy(r.name, n);
  const char *ru = o["ru"] | n;
  size_t len = strlen(ru);
  if (len >= sizeof r.ru) { len = sizeof r.ru - 1; while (len && (ru[len] & 0xC0) == 0x80) len--; }      // on a letter's border
  memcpy(r.ru, ru, len);
  int k;
  if ((k = word(o["kind"], kKind, -1)) < 0) return "kind: pieces, mask, warp, morph, fold, cube, mosaic или scene";
  r.kind = (Kind)k;
  r.ms = (uint16_t)num(o, "ms", 1300, 300, 4000);
  if ((k = word(o["order"], kOrder, r.kind == MASK ? LEFT : TOGETHER)) < 0) return "order: together, random, left, right, up, down, corner, center, edge, spiral, noise, checker, blinds, clock, diamond, heart, star, dark";
  r.order = (Order)k;
  r.ox = num(o, "ox", .5f, -.5f, 1.5f); r.oy = num(o, "oy", .5f, -.5f, 1.5f);
  r.spread = num(o, "spread", r.order == TOGETHER ? 0 : .5f, 0, .92f);
  r.noise = num(o, "noise", 0, 0, 1);
  r.via = -1;
  if (!o["via"].isNull() && (r.via = colour(o["via"])) < 0) return "via: цвет вида #FFFFFF";
  if ((k = word(o["ease"], kEase, r.kind == PIECES ? IN : INOUT)) < 0) return "ease: linear, in, out, inout, back или bounce";
  r.ease = (Ease)k;
  if (r.kind == PIECES) {
    if ((k = word(o["cut"], kCut, GRID)) < 0) return "cut: dust, grid, brick, tri, hex, jigsaw, shard, columns, rows, rings, sectors";
    r.cut = (Cut)k;
    r.size = (uint8_t)num(o, "size", r.cut == DUST ? 1 : 16, r.cut == DUST ? 1 : r.cut == COLUMNS || r.cut == ROWS || r.cut == RINGS ? 1 : 6, 64);
    if (r.cut == TRI && r.size < 8) r.size = 8;
    if (r.cut == DUST && r.size > 4) r.size = 4;
    if ((k = word(o["who"], kWho, LEAVES)) < 0) return "who: out, in или both";
    r.who = (Who)k;
    if (const char *e = motion(o, r.go)) return e;
    if (const char *e = motion(o["then"].is<JsonObjectConst>() ? o["then"].as<JsonObjectConst>() : o, r.come)) return e;
    const Motion &g = r.who == COMES ? r.come : r.go;
    if (!g.flip && !g.tornado && !g.fade && !g.dx && !g.dy && !g.gravity && !g.burst && !g.jitter && !g.swirl && g.scale > .1f) return "куски никуда не деваются: нужен dx, dy, gravity, burst, swirl, scale 0, fade, flip или tornado";
  }
  if ((k = word(o["scene"], kScene, 0)) < 0) return "scene: cloud, storm, wave, campfire, snow, balloon, runs, butterfly, smoke, wand, curtain, twister, vhold, testcard, film_run, film_speed, film_melt, film_tear"
    ", focus, meteor, hyper, ufo, jaws, salute, kaleido, munch, dragon";
  r.scene = (Scene)k; r.rare = o["rare"] | false;
  if (r.kind == MOSAIC) r.size = (o["size"] | 16) <= 8 ? 8 : 16;
  r.soft = num(o, "soft", .06f, 0, 1); r.lens = num(o, "lens", 0, -30, 30); r.count = (uint8_t)num(o, "count", 8, 1, 32); r.edgeWidth = num(o, "edgewidth", .1f, .01f, .4f);
  for (JsonVariantConst c : o["edge"].as<JsonArrayConst>()) { const int32_t v = colour(c); if (v < 0) return "edge: до пяти цветов вида #FF8800"; if (r.edges < 5) r.edge[r.edges++] = (uint32_t)v; }
  if (r.kind == MASK && r.order == TOGETHER) r.soft = 1;
  r.swirl = num(o, "swirl", 0, -4, 4); r.zoom = num(o, "zoom", 0, -8, 8); r.shiftx = num(o, "shiftx", 0, -1, 1); r.shifty = num(o, "shifty", 0, -1, 1);
  r.wave = num(o, "wave", 0, 0, 24); r.freq = num(o, "freq", .2f, .02f, 1.5f); r.glitch = num(o, "glitch", 0, 0, 90); r.split = num(o, "split", 0, 0, 20); r.pixel = num(o, "pixel", 0, 0, 31);
  r.squash = (o["squash"] | false) ? 1 : 0;
  r.angle = num(o, "angle", 0, -180, 180); r.arc = num(o, "arc", 0, -60, 60);
  if ((k = word(o["by"], kBy, 0)) < 0) return "by: light, hue или random";
  r.by = (uint8_t)k;
  if ((k = word(o["mood"], kMood, AUTO)) < 0) return "mood: auto, fire, ice, acid, spark, glass, wood, sand, wind, slide, cards, paper, magic, water, machine, tube, chime, thunder, sea, steps, airy, film, boom, blip, theremin, lens";
  r.mood = k == AUTO ? moodOf(r) : (Mood)k;
  return nullptr;
}
const char *nameOf(Mood m) { return m < MOODS ? kMood[m] : "?"; }
}  // namespace transit
