// ============================================================
// px_path.h - smooth outlines: strokes, fills, morphs, and large lettering
// ============================================================
// Any shape with a smooth edge: a signature that writes itself, a gauge's arc,
// a silhouette, a logo out of an SVG, one icon turning into another, a clock's
// digits at any height.
//
//   P = px.path("M8 40C20 8 34 8 40 34S60 58 72 30Z")
//   P = px.path{"M",8,40, "L",20,8, "O",64,32,20}
//       SVG's path letters, capitals absolute and small ones relative:
//       M L H V C S Q T Z; and one of its own, O cx cy r: a circle, from its top
//       clockwise. No A (arcs): O with px.stroke's from and to makes them.
//   P:len() -> its length    P:at(u) -> x, y, angle (radians) at u = 0..1 along it
//   P:box() -> x0, y0, x1, y1
//   Q = px.morph(A, B, u [, Q])   between two paths, u = 0..1; Q is reused if given
//   px.stroke(P, {r=,g=,b=, a=1, pal=, w=1, w1=w, from=0, to=1, x=0,y=0,
//                 scale=1, sx=1, sy=1, rot=0, cx=0, cy=0})
//       w px wide, w1 at its end; the part from..to of its length (a closed path
//       goes round: from=.9, to=1.2); pal colours it along the drawn part
//   px.fill(P, {r=,g=,b=, a=1, pal=, ang=pi/2, even=false, and x .. cy as above})
//       pal is a gradient across the shape in the direction ang (default down);
//       even = true: the even-odd rule instead of nonzero
//       Both: the point (cx, cy) of the path lands on (x, y), turned and scaled.
//   px.big(x, y, s, {h=24, w=h/8 rounded, r=,g=,b=, a=1, pal=, outline={r,g,b}, ow=1.5,
//                    align="l"|"c"|"r"}) -> width
//       digits (all as wide), Latin and Russian capitals (small letters become
//       capitals), . , : ! ? - + = / % ( ) ' and the degree and euro signs; y is the top, h the
//       height of the ink, pal runs from the top to the bottom
//   px.bigwidth(s, {h=, w=}) -> the width without drawing
//
// Geometry: pixel (3, 5) is the square 3..4, 5..6, as px.tri and px.glow have
// it, so a crisp 1 px stroke runs through .5. A stroke is one shape, the union
// of its segments and round joins: nothing doubles where it crosses itself.
// Coverage: four lines a pixel row, exact across. px.mode("add") is followed.
//
// Integers only: path coordinates Q12, the screen Q8, turns from px_layer.h's
// cosine table. Curves are cut by a loop into at most 48 pieces; big arrays
// live in two registry buffers, not on the effect task's stack.
// px_raster.h, px_layer.h, px_field.h and px_draw.h must be included first.
// ============================================================
#ifndef PX_PATH_H
#define PX_PATH_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define PXV_META "px.path"
#define PXV_MAXPT 1024
#define PXV_MAXSUB 64

// ---- options shared by stroke, fill, big and stamp ----
static lua_Number pxo_num(lua_State *L, const char *who, int t, const char *k, lua_Number def, lua_Number lo, lua_Number hi) {
  if (!t) return def;
  lua_pushstring(L, k);
  lua_rawget(L, t);
  lua_Number v = def;
  if (lua_type(L, -1) == LUA_TNUMBER) { v = lua_tonumber(L, -1); if (!(v == v)) v = def; }
  else if (!lua_isnil(L, -1)) return luaL_error(L, "%s: %s wants a number", who, k);
  lua_pop(L, 1);
  return v < lo ? lo : v > hi ? hi : v;
}
// Radians to a phase, rounded, and its cosine in Q15 with whole ones at the
// quarters: a turn of math.pi is exactly a half turn.
static unsigned pxo_phase(lua_Number r) {
  if (!(r == r)) return 0;
  r = r > 1000 ? 1000 : r < -1000 ? -1000 : r;
  return (unsigned)(int32_t)(r * (lua_Number)10430.378 + (r < 0 ? (lua_Number)-0.5 : (lua_Number)0.5)) & 0xFFFF;
}
static int pxo_cos(unsigned ph) {
  const int c = pxl_cosq(ph & 0xFFFF);
  return c == 32767 ? 32768 : c == -32767 ? -32768 : c;
}
static int pxo_bool(lua_State *L, int t, const char *k) {
  if (!t) return 0;
  lua_pushstring(L, k);
  lua_rawget(L, t);
  const int v = lua_toboolean(L, -1);
  lua_pop(L, 1);
  return v;
}
// A palette in the options; it stays alive in the table, which is on the stack.
static const unsigned char *pxo_pal(lua_State *L, const char *who, int t) {
  if (!t) return NULL;
  lua_pushliteral(L, "pal");
  lua_rawget(L, t);
  size_t n = 0;
  const char *s = lua_type(L, -1) == LUA_TSTRING ? lua_tolstring(L, -1, &n) : NULL;
  if (!lua_isnil(L, -1) && n != 768) return (const unsigned char *)(intptr_t)luaL_error(L, "%s: pal is what px.palette makes", who);
  lua_pop(L, 1);
  return (const unsigned char *)s;
}
static int pxo_table(lua_State *L, int arg) {
  if (lua_isnoneornil(L, arg)) return 0;
  luaL_checktype(L, arg, LUA_TTABLE);
  return arg;
}

// Two buffers that grow and stay: 0 holds edges and points, 1 the crossings.
static char pxv_key[2];
static void *pxv_buf(lua_State *L, int which, size_t bytes) {
  lua_rawgetp(L, LUA_REGISTRYINDEX, &pxv_key[which]);
  void *b = lua_touserdata(L, -1);
  const size_t have = b ? lua_rawlen(L, -1) : 0;
  lua_pop(L, 1);
  if (b && have >= bytes) return b;
  b = lua_newuserdatauv(L, bytes + bytes / 4, 0);          // raises on no memory, as any allocation
  lua_rawsetp(L, LUA_REGISTRYINDEX, &pxv_key[which]);
  return b;
}

// The length of (dx, dy) in its own unit, and its direction as a Q12 unit
// vector: scaled first so that short and long ones are equally exact.
static int32_t pxv_norm(int64_t dx, int64_t dy, int32_t *ux, int32_t *uy) {
  int64_t m = dx < 0 ? -dx : dx;
  const int64_t ay = dy < 0 ? -dy : dy;
  if (ay > m) m = ay;
  if (m == 0) { *ux = 4096; *uy = 0; return 0; }
  int up = 0, down = 0;
  while ((m << up) < 16384) up++;
  while ((m >> down) >= 32768) down++;
  const int64_t x = down ? dx / ((int64_t)1 << down) : dx * ((int64_t)1 << up);
  const int64_t y = down ? dy / ((int64_t)1 << down) : dy * ((int64_t)1 << up);
  const int32_t l = (int32_t)pxr_isqrt((unsigned)(x * x + y * y));
  *ux = (int32_t)(x * 4096 / l); *uy = (int32_t)(y * 4096 / l);
  return down ? (int32_t)((int64_t)l << down) : (l + (up ? 1 << (up - 1) : 0)) >> up;
}

// ---- the path itself: polylines, a closed one ends on its first point ----
typedef struct {
  int n, ns, cap;            // points, subpaths, room for points
  int32_t len;               // Q12, all of it
  int32_t *x, *y, *s;        // Q12; s: the length up to the point
  int16_t sub[PXV_MAXSUB + 1];
  unsigned char closed[PXV_MAXSUB];
  int32_t data[1];
} PxPath;

static void pxv_point(PxPath *p, int32_t x, int32_t y) { // *p with x == NULL only counts
  if (p->x && p->n < p->cap) { p->x[p->n] = x; p->y[p->n] = y; }
  p->n++;
}

typedef struct {
  lua_State *L;
  const char *who;
  const char *s, *e;         // a string, or
  int t, i, n;               // a table and the place in it
  int letter;                // the token: a letter, or 0 and a number in v
  int32_t v;                 // Q12
  int have;                  // a token is waiting
} PxvSrc;

static int32_t pxv_q12(lua_Number v) {
  if (!(v == v)) return 0;
  if (v > 8192) v = 8192;
  if (v < -8192) v = -8192;
  return (int32_t)(v * 4096);
}

// A decimal in a string, in integers: the same on every libc.
static int32_t pxv_decimal(PxvSrc *q) {
  const char *s = q->s;
  int neg = 0, digits = 0, exp = 0;
  if (s < q->e && (*s == '-' || *s == '+')) neg = *s++ == '-';
  int64_t m = 0;
  for (; s < q->e && *s >= '0' && *s <= '9'; s++, digits++) if (m < 100000000000LL) m = m * 10 + (*s - '0'); else exp++;
  if (s < q->e && *s == '.')
    for (s++; s < q->e && *s >= '0' && *s <= '9'; s++, digits++) if (m < 100000000000LL) { m = m * 10 + (*s - '0'); exp--; }
  if (!digits) return luaL_error(q->L, "%s: no number at '%s'", q->who, lua_pushlstring(q->L, q->s, (size_t)(q->e - q->s > 12 ? 12 : q->e - q->s)));
  if (s < q->e && (*s == 'e' || *s == 'E')) {
    const char *k = s + 1;
    int en = 0, ev = 0, ed = 0;
    if (k < q->e && (*k == '-' || *k == '+')) en = *k++ == '-';
    for (; k < q->e && *k >= '0' && *k <= '9'; k++, ed++) if (ev < 100) ev = ev * 10 + (*k - '0');
    if (ed) { exp += en ? -ev : ev; s = k; }
  }
  q->s = s;
  m *= 4096;                                              // under 2^53
  for (; exp < 0 && m; exp++) m /= 10;
  for (; exp > 0 && m <= 8192LL * 4096; exp--) m *= 10;
  if (m > 8192LL * 4096) m = 8192LL * 4096;
  return (int32_t)(neg ? -m : m);
}

// The next token into q; 0 at the end.
static int pxv_peek(PxvSrc *q) {
  if (q->have) return 1;
  if (q->t) {
    if (q->i > q->n) return 0;
    lua_rawgeti(q->L, q->t, q->i++);
    if (lua_type(q->L, -1) == LUA_TNUMBER) { q->letter = 0; q->v = pxv_q12(lua_tonumber(q->L, -1)); }
    else {
      size_t l = 0;
      const char *s = lua_type(q->L, -1) == LUA_TSTRING ? lua_tolstring(q->L, -1, &l) : NULL;
      if (l != 1) return luaL_error(q->L, "%s: item %d is neither a number nor a letter", q->who, q->i - 1);
      q->letter = (unsigned char)s[0];
    }
    lua_pop(q->L, 1);
  } else {
    while (q->s < q->e && (*q->s == ' ' || *q->s == ',' || *q->s == '\n' || *q->s == '\t' || *q->s == '\r')) q->s++;
    if (q->s >= q->e) return 0;
    const char c = *q->s;
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) { q->letter = (unsigned char)c; q->s++; }
    else { q->letter = 0; q->v = pxv_decimal(q); }
  }
  q->have = 1;
  return 1;
}
static int32_t pxv_take(PxvSrc *q, int cmd) {
  if (!pxv_peek(q) || q->letter) return luaL_error(q->L, "%s: %c wants more numbers", q->who, cmd);
  q->have = 0;
  return q->v;
}

// Room for the pen: +-16384 units, so relative steps cannot run away.
static int32_t pxv_hold(int64_t v) {
  const int64_t m = 16384LL * 4096;
  return (int32_t)(v > m ? m : v < -m ? -m : v);
}

typedef struct { PxPath *p; int open; int32_t sx, sy, x, y; } PxvPen;

static void pxv_begin(PxvSrc *q, PxvPen *k) {
  if (k->open) return;
  if (k->p->ns >= PXV_MAXSUB) { luaL_error(q->L, "%s: at most %d separate lines", q->who, PXV_MAXSUB); return; }
  k->p->sub[k->p->ns] = (int16_t)k->p->n;
  k->p->closed[k->p->ns] = 0;
  k->p->ns++;
  pxv_point(k->p, k->x, k->y);
  k->sx = k->x; k->sy = k->y;
  k->open = 1;
}
static void pxv_to(PxvSrc *q, PxvPen *k, int32_t x, int32_t y) {
  pxv_begin(q, k);
  if (x != k->x || y != k->y) pxv_point(k->p, x, y);
  k->x = x; k->y = y;
  if (k->p->n > PXV_MAXPT) luaL_error(q->L, "%s: more than %d points", q->who, PXV_MAXPT);
}
static void pxv_close(PxvSrc *q, PxvPen *k) {
  pxv_begin(q, k);
  pxv_to(q, k, k->sx, k->sy);
  k->p->closed[k->p->ns - 1] = 1;
  k->open = 0;
}
static void pxv_cubic(PxvSrc *q, PxvPen *k, int32_t x1, int32_t y1, int32_t x2, int32_t y2, int32_t x3, int32_t y3) {
  const int64_t x0 = k->x, y0 = k->y;
  // how far the curve bends off its chord sets the number of pieces: within
  // about 0.04 of a unit, and within 1/250 of the curve's own size, so that a
  // small shape drawn at a big scale stays round
  int64_t d = 0;
  const int64_t e[4] = {x0 - 2 * (int64_t)x1 + x2, y0 - 2 * (int64_t)y1 + y2,
                        x1 - 2 * (int64_t)x2 + x3, y1 - 2 * (int64_t)y2 + y3};
  for (int i = 0; i < 4; i++) { const int64_t a = e[i] < 0 ? -e[i] : e[i]; if (a > d) d = a; }
  int64_t size = 0;
  const int64_t c[4] = {x3 - x0, y3 - y0, x2 - x0, y2 - y0};
  for (int i = 0; i < 4; i++) { const int64_t a = c[i] < 0 ? -c[i] : c[i]; if (a > size) size = a; }
  size /= 250;
  d = d * 3 / 4 / (size < 1 ? 1 : size > 164 ? 164 : size);
  int n = (int)pxr_isqrt((unsigned)(d > 1000000 ? 1000000 : d)) + 1;
  if (n > 48) n = 48;
  for (int i = 1; i < n; i++) {
    const int64_t t = i * 4096 / n, u = 4096 - t;
    const int64_t a = u * u * u >> 12, b = 3 * u * u * t >> 12, c = 3 * u * t * t >> 12, f = t * t * t >> 12;   // Q24
    const int64_t one = a + b + c + f;                    // not quite 2^24: divided out
    pxv_to(q, k, (int32_t)((a * x0 + b * x1 + c * x2 + f * x3) / one),
           (int32_t)((a * y0 + b * y1 + c * y2 + f * y3) / one));
  }
  pxv_to(q, k, x3, y3);
}

// The whole of a path's description into *p (which only counts when p->x is NULL).
static void pxv_parse(PxvSrc *q, PxPath *p) {
  PxvPen k;
  memset(&k, 0, sizeof k);
  k.p = p;
  int cmd = 0, last = 0;
  int32_t hx = 0, hy = 0;                                  // the last control point, for S and T
  while (pxv_peek(q)) {
    if (q->letter) { cmd = q->letter; q->have = 0; }
    else if (!cmd) { luaL_error(q->L, "%s: begin with M", q->who); return; }
    else if (cmd == 'Z' || cmd == 'z') { luaL_error(q->L, "%s: a number after Z", q->who); return; }
    const int rel = cmd >= 'a', up = rel ? cmd - 32 : cmd;
    const int64_t bx = rel ? k.x : 0, by = rel ? k.y : 0;
    int32_t v[6];
    const int need = up == 'M' || up == 'L' || up == 'T' ? 2 : up == 'H' || up == 'V' ? 1 : up == 'C' ? 6 :
                     up == 'S' || up == 'Q' ? 4 : up == 'O' ? 3 : 0;
    if (!need && up != 'Z') { luaL_error(q->L, "%s: '%c' is not one of M L H V C S Q T O Z", q->who, cmd); return; }
    if (!last && up != 'M' && up != 'O') { luaL_error(q->L, "%s: begin with M", q->who); return; }
    for (int i = 0; i < need; i++) v[i] = pxv_take(q, cmd);
    for (int i = 0; i + 1 < need && up != 'O'; i += 2) { v[i] = pxv_hold(bx + v[i]); v[i + 1] = pxv_hold(by + v[i + 1]); }
    switch (up) {
      case 'M': k.open = 0; k.x = v[0]; k.y = v[1]; cmd = rel ? 'l' : 'L'; break;   // more pairs are lines
      case 'L': pxv_to(q, &k, v[0], v[1]); break;
      case 'H': pxv_to(q, &k, pxv_hold(bx + v[0]), k.y); break;
      case 'V': pxv_to(q, &k, k.x, pxv_hold(by + v[0])); break;
      case 'C': pxv_cubic(q, &k, v[0], v[1], v[2], v[3], v[4], v[5]); hx = v[2]; hy = v[3]; break;
      case 'S': {
        const int32_t cx = last == 'C' ? pxv_hold(2 * (int64_t)k.x - hx) : k.x, cy = last == 'C' ? pxv_hold(2 * (int64_t)k.y - hy) : k.y;
        pxv_cubic(q, &k, cx, cy, v[0], v[1], v[2], v[3]); hx = v[0]; hy = v[1];
        break;
      }
      case 'Q': case 'T': {
        const int32_t x = up == 'Q' ? v[2] : v[0], y = up == 'Q' ? v[3] : v[1];
        if (up == 'Q') { hx = v[0]; hy = v[1]; }
        else { hx = last == 'Q' ? pxv_hold(2 * (int64_t)k.x - hx) : k.x; hy = last == 'Q' ? pxv_hold(2 * (int64_t)k.y - hy) : k.y; }
        const int64_t x0 = k.x, y0 = k.y;
        pxv_cubic(q, &k, (int32_t)((x0 + 2 * (int64_t)hx) / 3), (int32_t)((y0 + 2 * (int64_t)hy) / 3),
                  (int32_t)((x + 2 * (int64_t)hx) / 3), (int32_t)((y + 2 * (int64_t)hy) / 3), x, y);
        break;
      }
      case 'O': {
        const int32_t cx = pxv_hold(bx + v[0]), cy = pxv_hold(by + v[1]), r = v[2] < 0 ? -v[2] : v[2];
        const int32_t c = (int32_t)((int64_t)r * 36195 >> 16);   // 0.5523: a quarter circle as a cubic
        k.open = 0; k.x = cx; k.y = cy - r;
        pxv_cubic(q, &k, cx + c, cy - r, cx + r, cy - c, cx + r, cy);
        pxv_cubic(q, &k, cx + r, cy + c, cx + c, cy + r, cx, cy + r);
        pxv_cubic(q, &k, cx - c, cy + r, cx - r, cy + c, cx - r, cy);
        pxv_cubic(q, &k, cx - r, cy - c, cx - c, cy - r, cx, cy - r);
        pxv_close(q, &k);
        break;
      }
      default: pxv_close(q, &k);                           // Z
    }
    last = up == 'S' ? 'C' : up == 'T' ? 'Q' : up;
  }
  p->sub[p->ns] = (int16_t)p->n;
}

static void pxv_measure(PxPath *p) {
  int64_t s = 0;
  for (int k = 0; k < p->ns; k++)
    for (int i = p->sub[k]; i < p->sub[k + 1]; i++) {
      int32_t a, b;
      if (i > p->sub[k]) s += pxv_norm((int64_t)p->x[i] - p->x[i - 1], (int64_t)p->y[i] - p->y[i - 1], &a, &b);
      p->s[i] = (int32_t)(s > 0x7FFFFFFF ? 0x7FFFFFFF : s);
    }
  p->len = (int32_t)(s > 0x7FFFFFFF ? 0x7FFFFFFF : s);
}

static PxPath *pxv_check(lua_State *L, int arg) { return (PxPath *)luaL_checkudata(L, arg, PXV_META); }

static int pxv_len(lua_State *L) { lua_pushnumber(L, (lua_Number)pxv_check(L, 1)->len / 4096); return 1; }
static int pxv_box(lua_State *L) {
  const PxPath *p = pxv_check(L, 1);
  int32_t b[4] = {0, 0, 0, 0};
  for (int i = 0; i < p->n; i++) {
    if (!i || p->x[i] < b[0]) b[0] = p->x[i];
    if (!i || p->y[i] < b[1]) b[1] = p->y[i];
    if (!i || p->x[i] > b[2]) b[2] = p->x[i];
    if (!i || p->y[i] > b[3]) b[3] = p->y[i];
  }
  for (int i = 0; i < 4; i++) lua_pushnumber(L, (lua_Number)b[i] / 4096);
  return 4;
}
// 0..1 to Q16; closed paths go round, others stop at their ends.
static int32_t pxv_frac(lua_Number u) {
  if (!(u == u)) return 0;
  if (u > 1000) u = 1000;
  if (u < -1000) u = -1000;
  return (int32_t)(u * 65536);
}
// The segment that holds the length d: its first point's index.
static int pxv_find(const PxPath *p, int32_t d) {
  int lo = 0, hi = p->n - 1;
  while (lo < hi) { const int m = (lo + hi + 1) / 2; if (p->s[m] <= d) lo = m; else hi = m - 1; }
  return lo;
}
static int pxv_at(lua_State *L) {
  const PxPath *p = pxv_check(L, 1);
  int32_t u = pxv_frac(luaL_checknumber(L, 2));
  if (p->ns == 1 && p->closed[0]) { if (u != 65536) u &= 0xFFFF; }
  else u = u < 0 ? 0 : u > 65536 ? 65536 : u;
  const int32_t d = (int32_t)((int64_t)p->len * u >> 16);
  int i = pxv_find(p, d);
  while (i > 0 && (i + 1 >= p->n || p->s[i + 1] == p->s[i])) i--;   // a segment with a length, before the end or a jump
  const int j = i + 1 < p->n ? i + 1 : i;
  const int64_t w = p->s[j] - p->s[i], f = d - p->s[i];
  const int64_t dx = (int64_t)p->x[j] - p->x[i], dy = (int64_t)p->y[j] - p->y[i];
  lua_pushnumber(L, (lua_Number)(p->x[i] + (w ? dx * f / w : 0)) / 4096);
  lua_pushnumber(L, (lua_Number)(p->y[i] + (w ? dy * f / w : 0)) / 4096);
  int32_t ux, uy;
  pxv_norm(dx, dy, &ux, &uy);
  int32_t a = pxn_atan2(uy, ux);
  if (a > 32768) a -= 65536;
  lua_pushnumber(L, (lua_Number)a * (lua_Number)9.5873799e-5);          // 2pi / 65536
  return 3;
}

static PxPath *pxv_new(lua_State *L, int cap) {
  PxPath *p = (PxPath *)lua_newuserdatauv(L, offsetof(PxPath, data) + (size_t)(cap ? cap : 1) * 12, 0);
  memset(p, 0, offsetof(PxPath, data));
  p->cap = cap;
  p->x = p->data; p->y = p->x + cap; p->s = p->y + cap;
  if (luaL_newmetatable(L, PXV_META)) {
    static const luaL_Reg m[] = {{"len", pxv_len}, {"at", pxv_at}, {"box", pxv_box}, {NULL, NULL}};
    luaL_newlib(L, m);
    lua_setfield(L, -2, "__index");
    lua_pushliteral(L, "px.path");
    lua_setfield(L, -2, "__metatable");
  }
  lua_setmetatable(L, -2);
  return p;
}

// px.path(string or table) -> P
static int px_path_lua(lua_State *L, PxdCharge charge) {
  PxvSrc q;
  memset(&q, 0, sizeof q);
  q.L = L; q.who = "px.path";
  size_t l = 0;
  if (lua_type(L, 1) == LUA_TTABLE) { q.t = 1; q.i = 1; q.n = (int)lua_rawlen(L, 1); if (charge) charge(L, (unsigned long)q.n * 2); }
  else { q.s = luaL_checklstring(L, 1, &l); q.e = q.s + l; if (charge) charge(L, (unsigned long)l); }
  const PxvSrc again = q;
  PxPath *count = (PxPath *)pxv_buf(L, 0, sizeof(PxPath));  // not on the stack: 200 bytes
  memset(count, 0, sizeof(PxPath));
  pxv_parse(&q, count);
  if (!count->n) return luaL_error(L, "px.path: nothing is drawn");
  if (charge) charge(L, (unsigned long)count->n * 8);
  PxPath *p = pxv_new(L, count->n);
  q = again;
  pxv_parse(&q, p);
  pxv_measure(p);
  return 1;
}

// ---- the filler: edges in Q8 screen pixels, four lines a row ----
typedef struct { int32_t x0, y0, x1, y1; } PxvEdge;
typedef struct { PxvEdge *e; int n, cap; } PxvEdges;
typedef struct {
  int r, g, b, a, add;
  const unsigned char *pal;
  const unsigned char *umap; // a palette index a pixel, or
  int64_t gx, gy, g0;        // Q16 palette index: g0 + gx * x + gy * y
} PxvInk;

static void pxv_edge(PxvEdges *E, int32_t x0, int32_t y0, int32_t x1, int32_t y1) {
  if (y0 == y1 || E->n >= E->cap) return;
  PxvEdge *e = &E->e[E->n++];
  e->x0 = x0; e->y0 = y0; e->x1 = x1; e->y1 = y1;
}

static void pxv_lines(const PxvEdge *e, int h, int *k0, int *k1) {   // the sample lines an edge crosses
  const int32_t a = e->y0 < e->y1 ? e->y0 : e->y1, b = e->y0 < e->y1 ? e->y1 : e->y0;
  *k0 = (a + 31) >> 6; *k1 = ((b + 31) >> 6) - 1;          // samples at 64k + 32
  if (*k0 < 0) *k0 = 0;
  if (*k1 > h * 4 - 1) *k1 = h * 4 - 1;
}

static void pxv_fill(lua_State *L, unsigned char *fb, int w, int h, const PxvEdges *E, int even, const PxvInk *ink, PxdCharge charge) {
  const int nl = h * 4;
  if (charge) charge(L, (unsigned long)E->n);
  int32_t *start = (int32_t *)pxv_buf(L, 1, ((size_t)nl + 1 + (size_t)w + 2) * 4);
  memset(start, 0, ((size_t)nl + 1) * 4);
  for (int i = 0; i < E->n; i++) {
    int k0, k1;
    pxv_lines(&E->e[i], h, &k0, &k1);
    for (int k = k0; k <= k1; k++) start[k]++;
  }
  // the work is known now, sorting included, and charged before it is done
  unsigned long total = 0, cost = 0;
  for (int k = 0; k < nl; k++) { const unsigned long c = (unsigned long)start[k]; total += c; cost += c + c * c / 32; }
  if (!total) return;
  if (charge) charge(L, cost);
  const size_t head = (size_t)nl + 1 + (size_t)w + 2;
  int32_t *buf = (int32_t *)pxv_buf(L, 1, (head + total) * 4);
  // (a bigger buffer is a new one: the counts are made again)
  start = buf;
  int32_t *cov = buf + nl + 1, *cross = buf + head;
  memset(start, 0, ((size_t)nl + 1) * 4);
  for (int i = 0; i < E->n; i++) {
    int k0, k1;
    pxv_lines(&E->e[i], h, &k0, &k1);
    for (int k = k0; k <= k1; k++) start[k]++;
  }
  int32_t at = 0;
  for (int k = 0; k <= nl; k++) { const int32_t c = k < nl ? start[k] : 0; start[k] = at; at += c; }
  for (int i = 0; i < E->n; i++) {
    const PxvEdge *e = &E->e[i];
    int k0, k1;
    pxv_lines(e, h, &k0, &k1);
    if (k0 > k1) continue;
    const int64_t slope = ((int64_t)(e->x1 - e->x0) * 65536) / (e->y1 - e->y0);   // Q16
    int64_t x = (int64_t)e->x0 * 65536 + slope * (k0 * 64 + 32 - e->y0);
    const int down = e->y1 > e->y0;
    for (int k = k0; k <= k1; k++, x += slope * 64) {
      int64_t xq = x >> 16;
      xq = xq < 0 ? 0 : xq > w * 256 ? w * 256 : xq;
      cross[start[k]++] = ((int32_t)xq << 1) | down;       // start[k] walks to the next line's start
    }
  }
  for (int k = nl; k > 0; k--) start[k] = start[k - 1];    // and back
  start[0] = 0;
  unsigned long touched = 0;
  for (int y = 0; y < h; y++) {
    if (start[y * 4] == start[y * 4 + 4]) continue;
    memset(cov, 0, ((size_t)w + 2) * 4);
    int lo = w, hi = -1;
    for (int k = y * 4; k < y * 4 + 4; k++) {
      int32_t *c = &cross[start[k]];
      const int n = start[k + 1] - start[k];
      for (int i = 1; i < n; i++) {
        const int32_t v = c[i];
        int j = i;
        while (j > 0 && c[j - 1] > v) { c[j] = c[j - 1]; j--; }
        c[j] = v;
      }
      int wind = 0;
      for (int i = 0; i + 1 < n; i++) {
        wind += even ? 1 : (c[i] & 1) ? 1 : -1;
        if (even ? !(wind & 1) : !wind) continue;
        const int32_t xa = c[i] >> 1, xb = c[i + 1] >> 1;
        if (xa >= xb) continue;
        // cov holds differences: a run of full pixels costs its two ends
        const int pa = xa >> 8, pb = xb >> 8, fa = xa & 255, fb2 = xb & 255;
        cov[pa] += 256 - fa; cov[pa + 1] += fa;
        cov[pb] -= 256 - fb2; cov[pb + 1] -= fb2;
        if (pa < lo) lo = pa;
        if (pb > hi) hi = pb;
      }
    }
    if (hi > w - 1) hi = w - 1;
    int32_t sum = 0;
    int64_t gi = ink->g0 + ink->gy * y + ink->gx * lo;
    for (int x = lo; x <= hi; x++, gi += ink->gx) {
      sum += cov[x];
      if (sum <= 0) continue;
      const int c = (int)((sum >> 2) * ink->a) >> 8;       // 0..256
      if (ink->pal) {
        const int64_t gq = gi >> 16;
        const int id = ink->umap ? ink->umap[y * w + x] : gq < 0 ? 0 : gq > 255 ? 255 : (int)gq;
        const unsigned char *q = &ink->pal[id * 3];
        pxd_plot(fb, w, h, x, y, q[0], q[1], q[2], c, ink->add);
      } else pxd_plot(fb, w, h, x, y, ink->r, ink->g, ink->b, c, ink->add);
      touched++;
    }
  }
  if (charge) charge(L, touched / 2);
}

// ---- strokes: a polyline with a half-width at each point, to edges ----
typedef struct { int32_t x, y, h; } PxvNode;               // Q8

// The same way round as a stroke's body, so that nonzero unites them; a little
// over the radius, to have the circle's area.
static void pxv_disc(PxvEdges *E, int32_t x, int32_t y, int32_t r) {
  const int n = r < 384 ? 8 : r < 1024 ? 12 : 20;
  r = (int32_t)((int64_t)r * (n == 8 ? 1079 : n == 12 ? 1048 : 1032) >> 10);
  int32_t px = x + r, py = y;
  for (int i = 1; i <= n; i++) {
    const unsigned ph = (unsigned)(65536 - i * 65536 / n) & 0xFFFF;
    const int32_t qx = x + (int32_t)(((int64_t)r * pxl_cosq(ph)) >> 15), qy = y + (int32_t)(((int64_t)r * pxl_cosq((ph - 16384u) & 0xFFFF)) >> 15);
    const int32_t ex = i == n ? x + r : qx, ey = i == n ? y : qy;
    pxv_edge(E, px, py, ex, ey);
    px = ex; py = ey;
  }
}

static void pxv_run(PxvEdges *E, const PxvNode *p, int m, int closed) {
  if (m < 1) return;
  if (m == 1) { pxv_disc(E, p[0].x, p[0].y, p[0].h); return; }
  int32_t ux, uy, vx = 0, vy = 0;                          // this segment's direction, the next one's
  pxv_norm((int64_t)p[1].x - p[0].x, (int64_t)p[1].y - p[0].y, &ux, &uy);
  // the offset at the start of a segment, Q12 times the half-width
  int32_t ox = -uy, oy = ux;
  int joinSeam = 0;
  if (closed) {
    int32_t lx, ly;
    pxv_norm((int64_t)p[m - 1].x - p[m - 2].x, (int64_t)p[m - 1].y - p[m - 2].y, &lx, &ly);
    const int32_t dot = (int32_t)(((int64_t)lx * ux + (int64_t)ly * uy) >> 12);
    if (dot > 3547) {                                      // under 30 degrees: one shared corner
      joinSeam = 1;
      ox = (int32_t)(-((int64_t)ly + uy) * 4096 / (4096 + dot)); oy = (int32_t)(((int64_t)lx + ux) * 4096 / (4096 + dot));
    }
  }
  const int32_t sx = ox, sy = oy;
#define PXV_OFF(o, h) ((int32_t)(((int64_t)(o) * (h)) >> 12))
  int32_t lx0 = p[0].x + PXV_OFF(ox, p[0].h), ly0 = p[0].y + PXV_OFF(oy, p[0].h);
  int32_t rx0 = p[0].x - PXV_OFF(ox, p[0].h), ry0 = p[0].y - PXV_OFF(oy, p[0].h);
  if (!joinSeam) {
    pxv_edge(E, rx0, ry0, lx0, ly0);
    if (closed || p[0].h >= 192) pxv_disc(E, p[0].x, p[0].y, p[0].h);
  }
  for (int i = 1; i < m; i++) {
    int shared = 0, end = i == m - 1;
    int32_t ex = -uy, ey = ux;                             // this segment's own offset at its end
    if (!end) {
      pxv_norm((int64_t)p[i + 1].x - p[i].x, (int64_t)p[i + 1].y - p[i].y, &vx, &vy);
      const int32_t dot = (int32_t)(((int64_t)ux * vx + (int64_t)uy * vy) >> 12);
      if (dot > 3547) {
        shared = 1;
        ex = (int32_t)(-((int64_t)uy + vy) * 4096 / (4096 + dot)); ey = (int32_t)(((int64_t)ux + vx) * 4096 / (4096 + dot));
      }
    } else if (joinSeam) { shared = 1; ex = sx; ey = sy; }
    const int32_t lx1 = p[i].x + PXV_OFF(ex, p[i].h), ly1 = p[i].y + PXV_OFF(ey, p[i].h);
    const int32_t rx1 = p[i].x - PXV_OFF(ex, p[i].h), ry1 = p[i].y - PXV_OFF(ey, p[i].h);
    pxv_edge(E, lx0, ly0, lx1, ly1);
    pxv_edge(E, rx1, ry1, rx0, ry0);
    lx0 = lx1; ly0 = ly1; rx0 = rx1; ry0 = ry1;
    if (!shared) {
      pxv_edge(E, lx1, ly1, rx1, ry1);
      if (!end || p[i].h >= 192) pxv_disc(E, p[i].x, p[i].y, p[i].h);
      if (!end) {                                          // the next one starts with its own corner
        lx0 = p[i].x + PXV_OFF(-vy, p[i].h); ly0 = p[i].y + PXV_OFF(vx, p[i].h);
        rx0 = p[i].x - PXV_OFF(-vy, p[i].h); ry0 = p[i].y - PXV_OFF(vx, p[i].h);
        pxv_edge(E, rx0, ry0, lx0, ly0);
      }
    }
    ux = vx; uy = vy;
  }
#undef PXV_OFF
}
// Edges that a run of m points can make: two sides and, at worst, a disc and two ends each.
static size_t pxv_room(int m) { return (size_t)(m + 2) * 24; }

// ---- where a path lands: Q12 units to Q8 pixels ----
typedef struct { int64_t a, b, c, d; int32_t cx, cy, x, y; } PxvMap;   // a..d Q12
static void pxv_map_read(lua_State *L, const char *who, int t, PxvMap *m) {
  const int64_t sc = (int64_t)(pxo_num(L, who, t, "scale", 1, -256, 256) * 4096);
  const int64_t sx = sc * (int64_t)(pxo_num(L, who, t, "sx", 1, -256, 256) * 4096) >> 12;
  const int64_t sy = sc * (int64_t)(pxo_num(L, who, t, "sy", 1, -256, 256) * 4096) >> 12;
  const unsigned ph = pxo_phase(pxo_num(L, who, t, "rot", 0, -1000, 1000));
  const int64_t cs = pxo_cos(ph), sn = pxo_cos(ph - 16384u);
  m->a = sx * cs >> 15; m->b = -(sy * sn >> 15); m->c = sx * sn >> 15; m->d = sy * cs >> 15;
  m->cx = pxv_q12(pxo_num(L, who, t, "cx", 0, -8192, 8192)); m->cy = pxv_q12(pxo_num(L, who, t, "cy", 0, -8192, 8192));
  m->x = pxd_q8(pxo_num(L, who, t, "x", 0, -8192, 8192)); m->y = pxd_q8(pxo_num(L, who, t, "y", 0, -8192, 8192));
}
static int32_t pxv_lim(int64_t v) { const int64_t m = 8192 * 256; return (int32_t)(v > m ? m : v < -m ? -m : v); }
static void pxv_map(const PxvMap *m, int32_t px, int32_t py, int32_t *x, int32_t *y) {
  const int64_t u = (int64_t)px - m->cx, v = (int64_t)py - m->cy;
  *x = pxv_lim(m->x + ((m->a * u + m->b * v + 32768) >> 16));
  *y = pxv_lim(m->y + ((m->c * u + m->d * v + 32768) >> 16));
}

static void pxv_ink_read(lua_State *L, const char *who, int t, int add, PxvInk *k) {
  memset(k, 0, sizeof *k);
  k->pal = pxo_pal(L, who, t);
  k->r = pxl_num255(pxo_num(L, who, t, "r", 255, 0, 255)); k->g = pxl_num255(pxo_num(L, who, t, "g", 255, 0, 255));
  k->b = pxl_num255(pxo_num(L, who, t, "b", 255, 0, 255));
  k->a = pxr_q8(pxo_num(L, who, t, "a", 1, 0, 1));
  k->add = add;
}

// px.fill(P, opts)
static int px_fill_lua(lua_State *L, unsigned char *fb, int w, int h, int add, PxdCharge charge) {
  static const char who[] = "px.fill";
  const PxPath *p = pxv_check(L, 1);
  const int t = pxo_table(L, 2);
  PxvMap m;
  PxvInk ink;
  pxv_map_read(L, who, t, &m);
  pxv_ink_read(L, who, t, add, &ink);
  const int even = pxo_bool(L, t, "even");
  const unsigned ang = pxo_phase(pxo_num(L, who, t, "ang", (lua_Number)1.5707963, -1000, 1000));
  if (!ink.a) return 0;
  if (charge) charge(L, (unsigned long)p->n);
  PxvEdges E;
  E.n = 0; E.cap = p->n + p->ns;
  E.e = (PxvEdge *)pxv_buf(L, 0, (size_t)E.cap * sizeof(PxvEdge));
  const int64_t gc = pxo_cos(ang), gs = pxo_cos(ang - 16384u);
  int64_t lo = 0, hi = 0;
  int first = 1;
  for (int k = 0; k < p->ns; k++) {
    int32_t x0 = 0, y0 = 0, xs = 0, ys = 0;
    for (int i = p->sub[k]; i < p->sub[k + 1]; i++) {
      int32_t x, y;
      pxv_map(&m, p->x[i], p->y[i], &x, &y);
      const int64_t v = (gc * x + gs * y) >> 15;           // along the gradient, Q8 px
      if (first || v < lo) lo = v;
      if (first || v > hi) hi = v;
      first = 0;
      if (i == p->sub[k]) { xs = x; ys = y; } else pxv_edge(&E, x0, y0, x, y);
      x0 = x; y0 = y;
    }
    pxv_edge(&E, x0, y0, xs, ys);                          // an open line is closed to be filled
  }
  if (ink.pal) {
    const int64_t span = hi - lo > 0 ? hi - lo : 1;        // index = 255 * (v - lo) / span, Q16 a pixel
    ink.gx = gc * 256 * 255 * 2 / span; ink.gy = gs * 256 * 255 * 2 / span;
    ink.g0 = (((gc * 128 + gs * 128) >> 15) - lo) * 255 * 65536 / span;
  }
  pxv_fill(L, fb, w, h, &E, even, &ink, charge);
  return 0;
}

// px.stroke(P, opts)
static int px_stroke_lua(lua_State *L, unsigned char *fb, int w, int h, int add, PxdCharge charge) {
  static const char who[] = "px.stroke";
  const PxPath *p = pxv_check(L, 1);
  const int t = pxo_table(L, 2);
  PxvMap m;
  PxvInk ink;
  pxv_map_read(L, who, t, &m);
  pxv_ink_read(L, who, t, add, &ink);
  const lua_Number wn = pxo_num(L, who, t, "w", 1, 0, 256);
  const int64_t h0 = (int64_t)(wn * 128), h1 = (int64_t)(pxo_num(L, who, t, "w1", wn, 0, 256) * 128);   // half-widths, Q8
  int64_t f = pxv_frac(pxo_num(L, who, t, "from", 0, -1000, 1000)), g = pxv_frac(pxo_num(L, who, t, "to", 1, -1000, 1000));
  const int ring = p->ns == 1 && p->closed[0];
  if (g < f || !ink.a) return 0;
  if (ring) {
    if (g - f >= 65536) { f &= 0xFFFF; g = f + 65536; }
    else { const int64_t turn = f >> 16; f -= turn * 65536; g -= turn * 65536; }
  } else { f = f < 0 ? 0 : f; g = g > 65536 ? 65536 : g; if (g < f) return 0; }
  const int64_t span = g - f;
  const int whole = f == 0 && g == 65536;
  if (charge) charge(L, (unsigned long)p->n * 6);
  // the nodes of one run, then the edges, then the palette's map, in one buffer
  const size_t cap = pxv_room(p->n * 2 + 4 + p->ns * 4), nodes = (size_t)p->n + 4;
  unsigned char *buf = (unsigned char *)pxv_buf(L, 0, cap * sizeof(PxvEdge) + nodes * sizeof(PxvNode) + (ink.pal ? (size_t)w * h : 0));
  PxvEdges E;
  E.e = (PxvEdge *)buf; E.n = 0; E.cap = (int)cap;
  PxvNode *nd = (PxvNode *)(buf + cap * sizeof(PxvEdge));
  unsigned char *umap = (unsigned char *)(nd + nodes);
  if (ink.pal) memset(umap, 0, (size_t)w * h);
  unsigned long stamps = 0;
  const int64_t len = p->len > 0 ? p->len : 1;
  for (int piece = 0; piece < (g > 65536 ? 2 : 1); piece++) {
    const int64_t shift = piece ? 65536 : 0;
    const int64_t a = piece ? 0 : f, b = piece ? g - 65536 : g > 65536 ? 65536 : g;    // Q16 of the path
    const int64_t la = len * a >> 16, lb = b >= 65536 ? p->len : len * b >> 16;
    for (int k = 0; k < p->ns; k++) {
      const int i0 = p->sub[k], i1 = p->sub[k + 1];
      if (p->s[i1 - 1] < la || p->s[i0] > lb) continue;
      if (p->s[i1 - 1] == la && la > 0 && p->s[i0] < la) continue;    // it only touches
      if (p->s[i0] == lb && lb < p->len && i1 - i0 > 1) continue;
      int n = 0;
      for (int i = i0; i < i1; i++) {
        // the point itself, or the cut on the segment that leads to it
        for (int cut = 0; cut < 3; cut++) {
          int32_t x, y;
          int64_t s;
          if (cut < 2) {
            s = cut ? lb : la;
            if (i == i0 || !(p->s[i - 1] < s && s < p->s[i])) continue;
            const int64_t wd = p->s[i] - p->s[i - 1], fr = s - p->s[i - 1];
            x = p->x[i - 1] + (int32_t)(((int64_t)p->x[i] - p->x[i - 1]) * fr / wd);
            y = p->y[i - 1] + (int32_t)(((int64_t)p->y[i] - p->y[i - 1]) * fr / wd);
          } else {
            s = p->s[i];
            if (s < la || s > lb) continue;
            x = p->x[i]; y = p->y[i];
          }
          // la's cut comes before lb's, and both before the point: in order
          int64_t u = (s * 65536 / len) + shift - f;       // along the drawn part, Q16 of the path
          u = u < 0 ? 0 : u > span ? span : u;
          PxvNode q;
          pxv_map(&m, x, y, &q.x, &q.y);
          q.h = (int32_t)(h0 + (span ? (h1 - h0) * u / span : 0));
          if (n && nd[n - 1].x == q.x && nd[n - 1].y == q.y) continue;
          if (ink.pal) {                                   // the palette's index round this step of the line
            const PxvNode from = n ? nd[n - 1] : q;
            int32_t ux, uy;
            const int32_t dl = pxv_norm((int64_t)q.x - from.x, (int64_t)q.y - from.y, &ux, &uy);
            int64_t du = n ? (int64_t)dl * 65536 / 256 : 0;   // px, Q16
            const int steps = (int)(du >> 16) > 512 ? 512 : (int)(du >> 16) + 1;
            const int64_t u1 = span ? u * 255 / span : 0;
            static int64_t uPrev;                          // the index at `from`
            if (!n) uPrev = u1;
            const int R = (q.h >> 8) + 2;
            stamps += (unsigned long)steps * (2 * R + 1);
            if (charge && stamps > 512) { charge(L, stamps); stamps = 0; }
            for (int j = 1; j <= steps; j++) {
              const int cx = (int)((from.x + ((int64_t)q.x - from.x) * j / steps) >> 8), cy = (int)((from.y + ((int64_t)q.y - from.y) * j / steps) >> 8);
              const int id = (int)(uPrev + (u1 - uPrev) * j / steps);
              int xa = cx - R, xb = cx + R;
              xa = xa < 0 ? 0 : xa; xb = xb > w - 1 ? w - 1 : xb;
              if (xa > xb) continue;
              for (int yy = cy - R < 0 ? 0 : cy - R; yy <= cy + R && yy < h; yy++) memset(&umap[yy * w + xa], id, (size_t)(xb - xa + 1));
            }
            uPrev = u1;
          }
          nd[n++] = q;
        }
      }
      if (n) pxv_run(&E, nd, n, whole && p->closed[k] && n > 2);
    }
  }
  if (ink.pal) ink.umap = umap;
  pxv_fill(L, fb, w, h, &E, 0, &ink, charge);
  return 0;
}

// ---- px.morph(A, B, u [, Q]) ----
#define PXV_MORPH 128         // points a line, evenly along it
static void pxv_even(const PxPath *p, int k, int32_t *x, int32_t *y) {
  const int i0 = p->sub[k], i1 = p->sub[k + 1];
  const int64_t s0 = p->s[i0], L = p->s[i1 - 1] - s0;
  int i = i0;
  const int parts = p->closed[k] ? PXV_MORPH : PXV_MORPH - 1;
  for (int j = 0; j < PXV_MORPH; j++) {
    const int64_t d = s0 + L * j / parts;
    while (i + 2 < i1 && p->s[i + 1] <= d) i++;
    const int n = i + 1 < i1 ? i + 1 : i;
    const int64_t wd = p->s[n] - p->s[i], f = d - p->s[i];
    x[j] = p->x[i] + (int32_t)(wd ? ((int64_t)p->x[n] - p->x[i]) * f / wd : 0);
    y[j] = p->y[i] + (int32_t)(wd ? ((int64_t)p->y[n] - p->y[i]) * f / wd : 0);
  }
}
static int64_t pxv_area(const int32_t *x, const int32_t *y) {
  int64_t a = 0;
  for (int i = 0; i < PXV_MORPH; i++) {
    const int j = (i + 1) % PXV_MORPH;
    a += ((int64_t)x[i] * y[j] - (int64_t)x[j] * y[i]) >> 12;
  }
  return a;
}
static int px_morph_lua(lua_State *L, PxdCharge charge) {
  const PxPath *A = pxv_check(L, 1), *B = pxv_check(L, 2);
  int64_t u = pxv_frac(luaL_checknumber(L, 3));
  u = u < 0 ? 0 : u > 65536 ? 65536 : u;
  const int ns = A->ns > B->ns ? A->ns : B->ns;
  if (ns * (PXV_MORPH + 1) > PXV_MAXPT) return luaL_error(L, "px.morph: at most %d separate lines", PXV_MAXPT / (PXV_MORPH + 1));
  const int room = ns * (PXV_MORPH + 1);
  if (charge) charge(L, (unsigned long)room * 12);
  PxPath *Q = lua_isnoneornil(L, 4) ? NULL : pxv_check(L, 4);
  if (Q == A || Q == B) return luaL_error(L, "px.morph: the result cannot be one of the two");
  if (Q && Q->cap >= room) lua_pushvalue(L, 4);
  else Q = pxv_new(L, room);
  Q->n = 0; Q->ns = ns;
  int32_t *ax = (int32_t *)pxv_buf(L, 0, PXV_MORPH * 4 * sizeof(int32_t)), *ay = ax + PXV_MORPH, *bx = ay + PXV_MORPH, *by = bx + PXV_MORPH;
  for (int k = 0; k < ns; k++) {
    const int inA = k < A->ns, inB = k < B->ns;
    if (inA) pxv_even(A, k, ax, ay);
    if (inB) pxv_even(B, k, bx, by);
    if (!inA || !inB) {                                    // no partner: it shrinks to its middle
      const int32_t *sx = inA ? ax : bx, *sy = inA ? ay : by;
      int32_t *dx = inA ? bx : ax, *dy = inA ? by : ay;
      int64_t mx = 0, my = 0;
      for (int i = 0; i < PXV_MORPH; i++) { mx += sx[i]; my += sy[i]; }
      for (int i = 0; i < PXV_MORPH; i++) { dx[i] = (int32_t)(mx / PXV_MORPH); dy[i] = (int32_t)(my / PXV_MORPH); }
    }
    const int closed = (!inA || A->closed[k]) && (!inB || B->closed[k]);
    int off = 0, dir = 1;
    if (closed && inA && inB) {
      // the same way round, and from the start that moves the points least, or
      // the shape turns inside out on its way
      if ((pxv_area(ax, ay) < 0) != (pxv_area(bx, by) < 0)) dir = -1;
      int64_t acx = 0, acy = 0, bcx = 0, bcy = 0, best = -1;
      for (int i = 0; i < PXV_MORPH; i++) { acx += ax[i]; acy += ay[i]; bcx += bx[i]; bcy += by[i]; }
      acx /= PXV_MORPH; acy /= PXV_MORPH; bcx /= PXV_MORPH; bcy /= PXV_MORPH;
      for (int o = 0; o < PXV_MORPH; o += 4) {
        int64_t d = 0;
        for (int i = 0; i < PXV_MORPH; i += 8) {
          const int j = (o + dir * i + 4 * PXV_MORPH) % PXV_MORPH;
          const int64_t ex = (ax[i] - acx - bx[j] + bcx) >> 4, ey = (ay[i] - acy - by[j] + bcy) >> 4;
          d += ex * ex + ey * ey;
        }
        if (best < 0 || d < best) { best = d; off = o; }
      }
    }
    Q->sub[k] = (int16_t)Q->n;
    Q->closed[k] = (unsigned char)closed;
    for (int i = 0; i < PXV_MORPH; i++) {
      const int j = (off + dir * i + 4 * PXV_MORPH) % PXV_MORPH;
      Q->x[Q->n] = ax[i] + (int32_t)(((int64_t)bx[j] - ax[i]) * u >> 16);
      Q->y[Q->n] = ay[i] + (int32_t)(((int64_t)by[j] - ay[i]) * u >> 16);
      Q->n++;
    }
    if (closed) { Q->x[Q->n] = Q->x[Q->sub[k]]; Q->y[Q->n] = Q->y[Q->sub[k]]; Q->n++; }
  }
  Q->sub[ns] = (int16_t)Q->n;
  pxv_measure(Q);
  return 1;
}

// ---- px.big: lettering drawn as strokes, so of any height and weight ----
// The shapes are this project's own, on a grid 12 high; the width in tenths.
typedef struct { unsigned short code, w10; const char *d; } PxbGlyph;
#define PXB_O "M4 0C6.6 0 8 2.2 8 6S6.6 12 4 12 0 9.8 0 6 1.4 0 4 0Z"
#define PXB_P "M0 12V0H3.6C5.8 0 7 1.3 7 3.4S5.8 6.8 3.6 6.8H0"
#define PXB_3 "M.4 1.8C1 .6 2.1 0 3.4 0 5.4 0 6.6 1.2 6.6 2.9 6.6 4.7 5.3 5.7 3 5.7 5.6 5.7 7 6.9 7 8.9 7 10.8 5.6 12 3.5 12 1.8 12 .6 11.3 0 9.9"
static const PxbGlyph pxb_glyphs[] = {
  {'0', 70, "M3.5 0C6 0 7 2 7 6S6 12 3.5 12 0 10 0 6 1 0 3.5 0Z"},
  {'1', 70, "M1.2 2.8L4.2 0V12"},
  {'2', 70, "M.2 3.3C.2 1.2 1.6 0 3.5 0S6.8 1.2 6.8 3.2C6.8 5.6 4.5 7.3 0 12H7"},
  {'3', 70, PXB_3},
  {'4', 70, "M5.2 12V0L0 8.4H7"},
  {'5', 70, "M6.4 0H1L.5 5.3C1.3 4.7 2.3 4.4 3.4 4.4 5.6 4.4 7 5.9 7 8.1 7 10.4 5.6 12 3.4 12 1.8 12 .6 11.3 0 10"},
  {'6', 70, "M6.3 1.4C5.6 .5 4.7 0 3.7 0 1.3 0 0 2.4 0 6.4 0 10.2 1.3 12 3.5 12 5.6 12 7 10.5 7 8.3S5.6 4.7 3.6 4.7C1.6 4.7 .2 6.1 0 7.8"},
  {'7', 70, "M0 0H7L2.6 12"},
  {'8', 70, "M3.5 5.6C1.7 5.6 .5 4.5 .5 2.8S1.7 0 3.5 0 6.5 1.1 6.5 2.8 5.3 5.6 3.5 5.6C1.4 5.6 0 6.9 0 8.8S1.4 12 3.5 12 7 10.7 7 8.8 5.6 5.6 3.5 5.6Z"},
  {'9', 70, "M.7 10.6C1.4 11.5 2.3 12 3.3 12 5.7 12 7 9.6 7 5.6 7 1.8 5.7 0 3.5 0 1.4 0 0 1.5 0 3.7S1.4 7.3 3.4 7.3C5.4 7.3 6.8 5.9 7 4.2"},
  {':', 0, "M0 3.6ZM0 9Z"}, {'.', 0, "M0 12Z"}, {',', 8, "M.8 11L0 13"}, {'!', 0, "M0 0V7.8M0 12Z"},
  {'?', 62, "M0 2.8C.2 1 1.4 0 3.1 0 5 0 6.2 1.1 6.2 2.9 6.2 5.2 3.2 5.4 3.2 8.2M3.2 12Z"},
  {'-', 44, "M0 6.4H4.4"}, {'+', 60, "M0 6.4H6M3 3.4V9.4"}, {'=', 56, "M0 4.6H5.6M0 8H5.6"}, {'/', 46, "M4.6 0L0 12"},
  {'\'', 0, "M0 0V2.4"}, {'(', 22, "M2.2 0C.7 1.8 0 3.8 0 6S.7 10.2 2.2 12"}, {')', 22, "M0 0C1.5 1.8 2.2 3.8 2.2 6S1.5 10.2 0 12"},
  {'%', 80, "M7.4 0L.6 12M1.6 .2C2.6 .2 3.2 1 3.2 2.2S2.6 4.2 1.6 4.2 0 3.4 0 2.2 .6 .2 1.6 .2ZM6.4 7.8C7.4 7.8 8 8.6 8 9.8S7.4 11.8 6.4 11.8 4.8 11 4.8 9.8 5.4 7.8 6.4 7.8Z"},
  {0xB0, 32, "M1.6 0C2.6 0 3.2 .7 3.2 1.6S2.6 3.2 1.6 3.2 0 2.5 0 1.6 .6 0 1.6 0Z"},
  {0x20AC, 70, "M7 2.2C6.4 .8 5.4 0 4.2 0 2.2 0 1.2 2.3 1.2 6S2.2 12 4.2 12C5.4 12 6.4 11.2 7 9.8M0 4.6H5M0 7.4H4.6"},
  {'A', 70, "M0 12L3.5 0L7 12M1.2 8H5.8"},
  {'B', 70, "M0 0V12H3.6C5.8 12 7 10.8 7 8.8S5.8 5.6 3.6 5.6H0M3.4 5.6C5.3 5.6 6.4 4.6 6.4 2.8S5.3 0 3.4 0H0"},
  {'C', 70, "M7 2.4C6.3 .9 5.2 0 3.8 0 1.4 0 0 2.3 0 6S1.4 12 3.8 12C5.2 12 6.3 11.1 7 9.6"},
  {'D', 70, "M0 0V12H2.8C5.6 12 7 9.8 7 6S5.6 0 2.8 0Z"},
  {'E', 62, "M6.2 0H0V12H6.2M0 5.8H5.4"}, {'F', 62, "M6.2 0H0V12M0 5.9H5.2"},
  {'G', 70, "M6.8 2.3C6.1 .8 5.1 0 3.8 0 1.4 0 0 2.3 0 6S1.4 12 3.8 12C5.8 12 7 10.6 7 8.4V6.6H4"},
  {'H', 70, "M0 0V12M7 0V12M0 5.8H7"}, {'I', 0, "M0 0V12"},
  {'J', 54, "M5.4 0V8.6C5.4 10.8 4.5 12 2.8 12 1.2 12 .2 11 0 9.4"},
  {'K', 70, "M0 0V12M6.6 0L0 7M2.4 4.6L7 12"}, {'L', 60, "M0 0V12H6"},
  {'M', 90, "M0 12V0L4.5 7.6L9 0V12"}, {'N', 70, "M0 12V0L7 12V0"}, {'O', 80, PXB_O}, {'P', 70, PXB_P},
  {'Q', 80, PXB_O "M5 8.8L8 12"}, {'R', 70, PXB_P "M3.6 6.8L7 12"},
  {'S', 70, "M6.6 2.2C6 .8 4.9 0 3.5 0 1.6 0 .4 1.1 .4 2.9 .4 4.8 1.8 5.4 3.6 5.9 5.6 6.5 7 7.1 7 9 7 10.8 5.6 12 3.6 12 1.8 12 .5 11.1 0 9.6"},
  {'T', 70, "M0 0H7M3.5 0V12"}, {'U', 70, "M0 0V7.8C0 10.6 1.3 12 3.5 12S7 10.6 7 7.8V0"}, {'V', 70, "M0 0L3.5 12L7 0"},
  {'W', 100, "M0 0L2.5 12L5 3L7.5 12L10 0"}, {'X', 70, "M0 0L7 12M7 0L0 12"}, {'Y', 70, "M0 0L3.5 5.8L7 0M3.5 5.8V12"},
  {'Z', 70, "M0 0H7L0 12H7"},
  {0x401, 62, "M6.2 3.4H0V12H6.2M0 7.6H5.4M1.6 .2ZM4.6 .2Z"},
  {0x411, 70, "M6.2 0H0V12H3.6C5.8 12 7 10.7 7 8.6S5.8 5.2 3.6 5.2H0"}, {0x413, 60, "M6 0H0V12"},
  {0x414, 80, "M0 12V9.8H8V12M1.1 9.8C2.1 7.6 2.3 4.6 2.3 0H6.9V9.8"},
  {0x416, 100, "M5 0V12M0 0L5 6.2L10 0M0 12L5 6.2L10 12"}, {0x417, 70, PXB_3}, {0x418, 70, "M0 0V12L7 0V12"},
  {0x419, 70, "M0 3.4V12L7 3.4V12M1.8 0C2.2 1.2 4.8 1.2 5.2 0"},
  {0x41B, 70, "M0 12C1.8 12 2 8 2 0H7V12"}, {0x41F, 70, "M0 12V0H7V12"},
  {0x423, 70, "M0 0L3.7 7.4M7 0L3 9.4C2.3 11.2 1.6 12 .4 12"},
  {0x424, 90, "M4.5 0V12M4.5 1.8C1.6 1.8 0 3.4 0 5.9S1.6 10 4.5 10 9 8.4 9 5.9 7.4 1.8 4.5 1.8Z"},
  {0x426, 78, "M0 0V10.2H7.8V12M6.4 0V10.2"}, {0x427, 70, "M0 0V3.8C0 5.8 1.1 6.8 3.2 6.8 4.8 6.8 6 6.4 7 5.8M7 0V12"},
  {0x428, 90, "M0 0V12H9V0M4.5 0V12"}, {0x429, 100, "M0 0V10.2H10V12M4.3 0V10.2M8.6 0V10.2"},
  {0x42A, 80, "M0 0H2.2V12H4.8C6.9 12 8 10.8 8 8.7S6.9 5.4 4.8 5.4H2.2"},
  {0x42B, 86, "M0 0V12H2.6C4.7 12 5.8 10.8 5.8 8.7S4.7 5.4 2.6 5.4H0M8.6 0V12"},
  {0x42C, 70, "M0 0V12H3.6C5.8 12 7 10.8 7 8.7S5.8 5.4 3.6 5.4H0"},
  {0x42D, 70, "M0 2.4C.7 .9 1.8 0 3.2 0 5.6 0 7 2.3 7 6S5.6 12 3.2 12C1.8 12 .7 11.1 0 9.6M7 5.8H2.6"},
  {0x42E, 100, "M0 0V12M0 6H3M6.5 0C8.9 0 10 2.2 10 6S8.9 12 6.5 12 3 9.8 3 6 4.1 0 6.5 0Z"},
  {0x42F, 70, "M7 12V0H3.4C1.2 0 0 1.3 0 3.4S1.2 6.8 3.4 6.8H7M3.4 6.8L0 12"},
};
#undef PXB_O
#undef PXB_P
#undef PXB_3

// The next letter of a UTF-8 string as a capital, Cyrillic look-alikes as Latin.
static unsigned pxb_next(const unsigned char **s) {
  const unsigned char *p = *s;
  unsigned c = *p++;
  if (c >= 0xC0) {
    int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1;
    c &= 0x3Fu >> more;
    while (more-- && (*p & 0xC0) == 0x80) c = (c << 6) | (*p++ & 0x3F);
  }
  *s = p;
  if (c >= 'a' && c <= 'z') c -= 32;
  if (c >= 0x430 && c <= 0x44F) c -= 32;
  if (c == 0x451) c = 0x401;
  if (c == 0x2013 || c == 0x2014 || c == 0x2212) c = '-';
  static const unsigned short twin[][2] = {{0x410, 'A'}, {0x412, 'B'}, {0x415, 'E'}, {0x41A, 'K'}, {0x41C, 'M'}, {0x41D, 'H'},
    {0x41E, 'O'}, {0x420, 'P'}, {0x421, 'C'}, {0x422, 'T'}, {0x425, 'X'}};
  for (size_t i = 0; i < sizeof twin / sizeof twin[0]; i++) if (twin[i][0] == c) return twin[i][1];
  return c;
}
static const PxbGlyph *pxb_find(unsigned c) {
  for (size_t i = 0; i < sizeof pxb_glyphs / sizeof pxb_glyphs[0]; i++) if (pxb_glyphs[i].code == c) return &pxb_glyphs[i];
  return NULL;
}
typedef struct { int64_t unit; int32_t hw, gap; } PxbSize;  // Q12 px a grid unit; Q8 half-weight, gap
static PxbSize pxb_size(lua_State *L, const char *who, int t) {
  const lua_Number hn = pxo_num(L, who, t, "h", 24, 6, 128);
  // by default a whole number of pixels, so upright stems stay sharp
  const int whole = (int)((hn * 100 + 392) / 800);
  lua_Number wn = pxo_num(L, who, t, "w", (lua_Number)(whole < 1 ? 1 : whole), (lua_Number)0.5, 32);
  if (wn > hn / 3) wn = hn / 3;
  PxbSize z;
  z.hw = (int32_t)(wn * 128);
  z.unit = (int64_t)((hn - wn) * 4096) / 12;
  z.gap = (((int32_t)(hn * 256) / 11 + 256) >> 8) * 256;
  return z;
}
// The distance between a letter's outer strokes, in whole pixels: the last
// stem falls on the grid as the first one does.
static int32_t pxb_span(const PxbSize *z, const PxbGlyph *g) {
  return (int32_t)((z->unit * g->w10 / 160 + 128) >> 8) * 256;
}
static int32_t pxb_width(const char *s, const PxbSize *z, int *letters) {
  int32_t x = 0;
  int n = 0;
  for (const unsigned char *p = (const unsigned char *)s; *p; n++) {
    const PxbGlyph *g = pxb_find(pxb_next(&p));
    x += (g ? pxb_span(z, g) + 2 * z->hw : (int32_t)(z->unit * 40 / 160)) + z->gap;
  }
  *letters = n;
  return n ? x - z->gap : 0;
}
static int px_bigwidth_lua(lua_State *L) {
  int n;
  const char *s = luaL_checkstring(L, 1);
  const PxbSize z = pxb_size(L, "px.bigwidth", pxo_table(L, 2));
  lua_pushnumber(L, (lua_Number)pxb_width(s, &z, &n) / 256);
  return 1;
}
static const char *const pxb_aligns[] = {"l", "c", "r", NULL};
static int px_big_lua(lua_State *L, unsigned char *fb, int w, int h, int add, PxdCharge charge) {
  static const char who[] = "px.big";
  int32_t x = pxd_q8(luaL_checknumber(L, 1));
  const int32_t y = pxd_q8(luaL_checknumber(L, 2));
  const char *s = luaL_checkstring(L, 3);
  const int t = pxo_table(L, 4);
  PxvInk ink;
  pxv_ink_read(L, who, t, add, &ink);
  const PxbSize z = pxb_size(L, who, t);
  const int32_t ow = (int32_t)(pxo_num(L, who, t, "ow", (lua_Number)1.5, 0, 16) * 256);
  int align = 0, rim = 0, rc[3] = {0, 0, 0};
  if (t) {
    lua_pushliteral(L, "align");
    lua_rawget(L, t);
    if (!lua_isnil(L, -1)) {
      const char *a = lua_tostring(L, -1);
      for (align = 0; a && pxb_aligns[align] && strcmp(pxb_aligns[align], a) != 0; align++) {}
      if (!a || !pxb_aligns[align]) return luaL_error(L, "px.big: align is \"l\", \"c\" or \"r\"");
    }
    lua_pop(L, 1);
    lua_pushliteral(L, "outline");
    lua_rawget(L, t);
    if (lua_istable(L, -1)) {
      rim = 1;
      for (int i = 0; i < 3; i++) { lua_Number v = 0; pxl_rawnum(L, -1, i + 1, &v); rc[i] = pxl_num255(v); }
    } else if (!lua_isnil(L, -1)) return luaL_error(L, "px.big: outline is {r, g, b}");
    lua_pop(L, 1);
  }
  int letters;
  const int32_t width = pxb_width(s, &z, &letters);
  if (letters > 64) return luaL_error(L, "px.big: at most 64 letters");
  if (align) x -= (align == 1 ? width / 2 : width) / 256 * 256;
  if (ink.pal) {                                           // from the top of the ink to its bottom
    const int64_t hq = (z.unit * 12 >> 4) + 2 * z.hw;      // Q8
    ink.gy = (int64_t)255 * 256 * 65536 / (hq ? hq : 1);
    ink.g0 = ink.gy / 2 - (int64_t)y * ink.gy / 256;
  }
  // The letters that touch the canvas, each parsed into one spare path.
  const size_t pathBytes = sizeof(PxPath) + 128 * 12;
  for (int pass = rim ? 0 : 1; pass < 2 && ink.a; pass++) {
    const size_t cap = pxv_room(100) * (size_t)(letters < 24 ? letters + 1 : 24);
    unsigned char *buf = (unsigned char *)pxv_buf(L, 0, pathBytes + 132 * sizeof(PxvNode) + cap * sizeof(PxvEdge));
    PxPath *g = (PxPath *)buf;
    PxvNode *nd = (PxvNode *)(buf + pathBytes);
    PxvEdges E;
    E.e = (PxvEdge *)(nd + 132); E.n = 0; E.cap = (int)cap;
    int32_t cx = x + z.hw;
    const int32_t grow = pass ? 0 : ow;
    for (const unsigned char *p = (const unsigned char *)s; *p;) {
      const PxbGlyph *q = pxb_find(pxb_next(&p));
      if (!q) { cx += (int32_t)(z.unit * 40 / 160) + z.gap; continue; }
      const int32_t span = pxb_span(&z, q), adv = span + 2 * z.hw + z.gap;
      if (cx + adv + ow > 0 && cx - z.hw - ow < w * 256) {
        if (charge) charge(L, 120);                        // its text read, its curves cut
        memset(g, 0, offsetof(PxPath, data));
        g->cap = 128; g->x = g->data; g->y = g->x + 128; g->s = g->y + 128;
        PxvSrc src;
        memset(&src, 0, sizeof src);
        src.L = L; src.who = who; src.s = q->d; src.e = q->d + strlen(q->d);
        pxv_parse(&src, g);
        if (g->n > 128) return luaL_error(L, "px.big: a letter of %d points", g->n);   // big_check.lua draws them all
        for (int k = 0; k < g->ns; k++) {
          int n = 0;
          for (int i = g->sub[k]; i < g->sub[k + 1]; i++, n++) {
            nd[n].x = cx + (int32_t)(q->w10 ? (int64_t)g->x[i] * 10 * span / ((int64_t)q->w10 * 4096) : 0);
            nd[n].y = y + z.hw + (int32_t)(z.unit * g->y[i] >> 16);
            nd[n].h = z.hw + grow;
          }
          pxv_run(&E, nd, n, g->closed[k] && n > 2);
        }
      }
      cx += adv;
    }
    if (pass) pxv_fill(L, fb, w, h, &E, 0, &ink, charge);
    else {
      PxvInk o;
      memset(&o, 0, sizeof o);
      o.r = rc[0]; o.g = rc[1]; o.b = rc[2]; o.a = ink.a;   // a rim covers whatever the mode
      pxv_fill(L, fb, w, h, &E, 0, &o, charge);
    }
  }
  lua_pushnumber(L, (lua_Number)width / 256);
  return 1;
}

#endif
