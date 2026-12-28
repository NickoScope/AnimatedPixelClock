#include "tr_lua.h"
#if defined(TRANSIT_ENABLED) || !defined(ARDUINO)
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "../lua/lua_fx.h"
#include "../lua/lua_px.h"
extern "C" {
#include "../lua/vendor/lua/lauxlib.h"
#include "../lua/vendor/lua/lua.h"
}
#include "fast.h"                                                      // last: it takes the names of the library's

using namespace transit;
namespace {
LuaPxCanvas *canvasOf(lua_State *L) { return static_cast<LuaPxCanvas *>(lua_touserdata(L, lua_upvalueindex(1))); }
TransitStage &stage(lua_State *L) { return *static_cast<TransitStage *>(canvasOf(L)->transit); }
inline float clamp(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
float number(lua_State *L, int i, float def, float lo, float hi) { const lua_Number v = luaL_optnumber(L, i, def); return v == v ? clamp((float)v, lo, hi) : def; }

// A table of the script, read by names.
struct O {
  lua_State *L; int i;
  bool has(const char *k, int n = 0) const {
    bool yes; lua_getfield(L, i, k); yes = !lua_isnil(L, -1);
    if (yes && n) { yes = lua_istable(L, -1); if (yes) { lua_rawgeti(L, -1, n); yes = !lua_isnil(L, -1); lua_pop(L, 1); } }
    lua_pop(L, 1); return yes;
  }
  float num(const char *k, float def) const { lua_getfield(L, i, k); const float v = lua_isnumber(L, -1) ? (float)lua_tonumber(L, -1) : def; lua_pop(L, 1); return v == v ? v : def; }
  bool yes(const char *k) const { lua_getfield(L, i, k); const bool v = lua_toboolean(L, -1); lua_pop(L, 1); return v; }
  void text(const char *k, int n, char *o, size_t cap) const {
    lua_getfield(L, i, k); int d = 1;
    if (n && lua_istable(L, -1)) { lua_rawgeti(L, -1, n); d = 2; }
    snprintf(o, cap, "%s", lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "?"); lua_pop(L, d);
  }
  O sub(const char *k) const { lua_getfield(L, i, k); if (lua_istable(L, -1)) return {L, lua_gettop(L)}; lua_pop(L, 1); return *this; }      // stays on the stack: a call's end clears it
};
const char *const kKind[] = {"pieces", "mask", "warp", "morph", "fold", "cube", "mosaic", "scene", nullptr};
const char *const kCut[] = {"dust", "grid", "brick", "tri", "hex", "jigsaw", "shard", "columns", "rows", "rings", "sectors", nullptr};
const char *const kOrder[] = {"together", "random", "left", "right", "up", "down", "corner", "center", "edge", "spiral", "noise", "checker", "blinds", "clock", "diamond", "heart", "star", "dark", nullptr};
const char *const kEase[] = {"linear", "in", "out", "inout", "back", "bounce", nullptr};
const char *const kWho[] = {"out", "in", "both", nullptr};
const char *const kBy[] = {"light", "hue", "random", nullptr};
int word(const O &o, const char *k, const char *const *list, int def) {
  if (!o.has(k)) return def;
  char s[16]; o.text(k, 0, s, sizeof s);
  for (int i = 0; list[i]; i++) if (!strcmp(list[i], s)) return i;
  return -1;
}
float num(const O &o, const char *k, float def, float lo, float hi) { return clamp(o.num(k, def), lo, hi); }
int32_t colour(const O &o, const char *k, int at) {
  char t[12]; o.text(k, at, t, sizeof t);
  const char *s = t; if (*s == '#') s++;
  uint32_t c = 0; int n = 0;
  for (; s[n]; n++) { const char q = s[n] | 32; const int d = q >= '0' && q <= '9' ? q - '0' : q >= 'a' && q <= 'f' ? q - 'a' + 10 : -1; if (d < 0) return -2; c = c << 4 | d; }
  return n == 6 ? (int32_t)c : -2;
}
const char *motion(const O &o, Motion &g) {
  g.dx = num(o, "dx", 0, -300, 300); g.dy = num(o, "dy", 0, -300, 300); g.gravity = num(o, "gravity", 0, -400, 400); g.burst = num(o, "burst", 0, -200, 300);
  g.jitter = num(o, "jitter", 0, 0, 200); g.lift = num(o, "lift", 0, -80, 80); g.spin = num(o, "spin", 0, -6, 6); g.swirl = num(o, "swirl", 0, -6, 6); g.scale = num(o, "scale", 1, 0, 6);
  g.fade = o.yes("fade"); g.flip = o.yes("flip"); g.tornado = o.yes("tornado");
  const int e = word(o, "ease", kEase, IN);
  if (e < 0) return "ease: linear, in, out, inout, back или bounce";
  g.ease = (Ease)e;
  return nullptr;
}
const char *readRecipe(const O &o, Recipe &r) {
  memset(&r, 0, sizeof r);
  int k;
  if ((k = word(o, "kind", kKind, -1)) < 0) return "kind: pieces, mask, warp, morph, fold, cube или mosaic";
  r.kind = (Kind)k;
  if ((k = word(o, "order", kOrder, r.kind == MASK ? LEFT : TOGETHER)) < 0) return "order: together, random, left, right, up, down, corner, center, edge, spiral, noise, checker, blinds, clock, diamond, heart, star, dark";
  r.order = (Order)k;
  r.ox = num(o, "ox", .5f, -.5f, 1.5f); r.oy = num(o, "oy", .5f, -.5f, 1.5f);
  r.spread = num(o, "spread", r.order == TOGETHER ? 0 : .5f, 0, .92f);
  r.noise = num(o, "noise", 0, 0, 1);
  r.via = -1;
  if (o.has("via") && (r.via = colour(o, "via", 0)) < 0) return "via: цвет вида #FFFFFF";
  if ((k = word(o, "ease", kEase, r.kind == PIECES ? IN : INOUT)) < 0) return "ease: linear, in, out, inout, back или bounce";
  r.ease = (Ease)k;
  if (r.kind == PIECES) {
    if ((k = word(o, "cut", kCut, GRID)) < 0) return "cut: dust, grid, brick, tri, hex, jigsaw, shard, columns, rows, rings, sectors";
    r.cut = (Cut)k;
    r.size = (uint8_t)num(o, "size", r.cut == DUST ? 1 : 16, r.cut == DUST ? 1 : r.cut == COLUMNS || r.cut == ROWS || r.cut == RINGS ? 1 : 6, 64);
    if (r.cut == TRI && r.size < 8) r.size = 8;
    if (r.cut == DUST && r.size > 4) r.size = 4;
    if ((k = word(o, "who", kWho, LEAVES)) < 0) return "who: out, in или both";
    r.who = (Who)k;
    if (const char *e = motion(o, r.go)) return e;
    if (const char *e = motion(o.sub("then"), r.come)) return e;
    const Motion &g = r.who == COMES ? r.come : r.go;
    if (!g.flip && !g.tornado && !g.fade && !g.dx && !g.dy && !g.gravity && !g.burst && !g.jitter && !g.swirl && g.scale > .1f) return "куски никуда не деваются: нужен dx, dy, gravity, burst, swirl, scale 0, fade, flip или tornado";
  }
  if (r.kind == MOSAIC) r.size = num(o, "size", 16, 1, 64) <= 8 ? 8 : 16;
  r.soft = num(o, "soft", .06f, 0, 1); r.lens = num(o, "lens", 0, -30, 30); r.count = (uint8_t)num(o, "count", 8, 1, 32); r.edgeWidth = num(o, "edgewidth", .1f, .01f, .4f);
  for (int i = 1; i <= 5 && o.has("edge", i); i++) { const int32_t v = colour(o, "edge", i); if (v < 0) return "edge: до пяти цветов вида #FF8800"; if (r.edges < 5) r.edge[r.edges++] = (uint32_t)v; }
  if (r.kind == MASK && r.order == TOGETHER) r.soft = 1;
  r.swirl = num(o, "swirl", 0, -4, 4); r.zoom = num(o, "zoom", 0, -8, 8); r.shiftx = num(o, "shiftx", 0, -1, 1); r.shifty = num(o, "shifty", 0, -1, 1);
  r.wave = num(o, "wave", 0, 0, 24); r.freq = num(o, "freq", .2f, .02f, 1.5f); r.glitch = num(o, "glitch", 0, 0, 90); r.split = num(o, "split", 0, 0, 20); r.pixel = num(o, "pixel", 0, 0, 31);
  r.squash = (o.yes("squash")) ? 1 : 0;
  r.angle = num(o, "angle", 0, -180, 180); r.arc = num(o, "arc", 0, -60, 60);
  if ((k = word(o, "by", kBy, 0)) < 0) return "by: light, hue или random";
  r.by = (uint8_t)k;
  return nullptr;
}

const uint8_t *cloud(TransitStage &s) { if (!s.clouded) { cloudOf(s.cloud, s.seed); s.clouded = true; } return s.cloud; }

int whole(lua_State *L, const uint8_t *p) {
  uint8_t *o = canvasOf(L)->rgb; const int a = (int)(number(L, 1, 1, 0, 1) * 256);
  if (a >= 256) memcpy(o, p, N * 3); else if (a > 0) for (int i = 0; i < N * 3; i++) o[i] = (uint8_t)(o[i] + ((p[i] - o[i]) * a >> 8));
  LuaFx::charge(L, 1500);
  return 0;
}
int l_old(lua_State *L) { return whole(L, stage(L).a); }
int l_new(lua_State *L) { return whole(L, stage(L).b); }
const uint8_t *which(lua_State *L, int i) { static const char *const k[] = {"old", "new", nullptr}; TransitStage &s = stage(L); return luaL_checkoption(L, i, nullptr, k) ? s.b : s.a; }
int l_get(lua_State *L) {
  const uint8_t *p = which(L, 1); const int x = (int)number(L, 2, 0, -9999, 9999), y = (int)number(L, 3, 0, -9999, 9999);
  const bool in = x >= 0 && y >= 0 && x < W && y < H;
  for (int k = 0; k < 3; k++) lua_pushinteger(L, in ? p[(y * W + x) * 3 + k] : 0);
  return 3;
}
int l_noise(lua_State *L) { TransitStage &s = stage(L); lua_pushnumber(L, cloud(s)[((int)number(L, 2, 0, -1e6f, 1e6f) & 63) << 7 | ((int)number(L, 1, 0, -1e6f, 1e6f) & 127)] / 255.f); return 1; }
int l_rnd(lua_State *L) { uint32_t x = (uint32_t)(int32_t)number(L, 1, 0, -1e9f, 1e9f) * 2654435761u ^ stage(L).seed; x ^= x >> 16; x *= 0x7feb352d; x ^= x >> 15; x *= 0x846ca68b; x ^= x >> 16; lua_pushnumber(L, (x >> 8) / 16777216.0); return 1; }

// A part of a picture as a card: of any size, turned, leaning, rounded to a ball.
#if defined(__XTENSA__)
#define QUICK __attribute__((optimize("O2")))
#else
#define QUICK
#endif
struct Card { const uint8_t *p; float cx, cy, hw, hh, round, lean, shine, light, alpha, sx, sy, sw, sh, c, s, edge; bool flip; };
void __attribute__((noinline)) QUICK cardRow(const Card &k, uint8_t *d, int y, int x0, int x1) {      // quick by itself: with -O2 on the whole file this compiler breaks down
  const float dy = y - k.cy;
  for (int x = x0; x < x1; x++, d += 3) {
    const float dx = x - k.cx, v = (dy * k.c - dx * k.s) / k.hh, u = (dx * k.c + dy * k.s + k.lean * v) / k.hw, au = u < 0 ? -u : u, av = v < 0 ? -v : v, far = au > av ? au : av;
    float in = far, q = 0, z = 1, l = k.light, spot = 0;
    if (k.round > 0 || k.shine > 0) {
      q = sqrtf(u * u + v * v); in = far + (q - far) * k.round; z = 1 - k.round * .35f * (1 - q * q);
      if (k.shine > 0) { const float hx = u + .38f, hy = v + .42f; l *= 1 - k.shine * .55f * q * q; spot = 1 - (hx * hx + hy * hy) * 9; spot = spot > 0 ? spot * k.shine * 200 : 0; }
    }
    if (in >= 1) continue;
    const int px = (int)clamp(k.sx + ((k.flip ? -u : u) * z * .5f + .5f) * k.sw, 0, W - 1), py = (int)clamp(k.sy + (v * z * .5f + .5f) * k.sh, 0, H - 1);
    const uint8_t *g = k.p + (py * W + px) * 3;
    float a = (1 - in) * k.edge; if (a > 1) a = 1;
    a *= k.alpha;
    d[0] = (uint8_t)clamp(d[0] + (g[0] * l + spot - d[0]) * a, 0, 255);
    d[1] = (uint8_t)clamp(d[1] + (g[1] * l + spot - d[1]) * a, 0, 255);
    d[2] = (uint8_t)clamp(d[2] + (g[2] * l + spot - d[2]) * a, 0, 255);
  }
}
int l_card(lua_State *L) {
  Card k; k.p = which(L, 1); luaL_checktype(L, 2, LUA_TTABLE);
  const O o = {L, 2};
  k.cx = num(o, "x", 63.5f, -999, 999); k.cy = num(o, "y", 31.5f, -999, 999); k.hw = num(o, "w", 128, .5f, 999) / 2; k.hh = num(o, "h", 64, .5f, 999) / 2;
  k.round = num(o, "round", 0, 0, 1); k.lean = num(o, "lean", 0, -99, 99); k.shine = num(o, "shine", 0, 0, 1); k.light = num(o, "light", 1, 0, 4); k.alpha = num(o, "a", 1, 0, 1);
  k.sx = num(o, "sx", 0, 0, 127); k.sy = num(o, "sy", 0, 0, 63); k.sw = num(o, "sw", 128, 1, 128); k.sh = num(o, "sh", 64, 1, 64); k.flip = o.yes("flip");
  const float g = num(o, "turn", 0, -99, 99) * 6.2831853f; k.c = cosf(g); k.s = sinf(g); k.edge = k.hw < k.hh ? k.hw : k.hh;
  const float wide = k.hw + fabsf(k.lean), ex = fabsf(k.c) * wide + fabsf(k.s) * k.hh + 1, ey = fabsf(k.s) * wide + fabsf(k.c) * k.hh + 1;
  const int x0 = (int)clamp(k.cx - ex, 0, W), x1 = (int)clamp(k.cx + ex + 2, 0, W), y0 = (int)clamp(k.cy - ey, 0, H), y1 = (int)clamp(k.cy + ey + 2, 0, H);
  uint8_t *rgb = canvasOf(L)->rgb;
  LuaFx::charge(L, 200 + (x1 - x0) * (y1 - y0) / 2);
  for (int y = y0; y < y1; y++) cardRow(k, rgb + (y * W + x0) * 3, y, x0, x1);
  return 0;
}
// A round spot between the points, its edge soft: tr.disc(x, y, radius, r, g, b[, a])
int l_disc(lua_State *L) {
  const float cx = number(L, 1, 0, -999, 999), cy = number(L, 2, 0, -999, 999), q = number(L, 3, 1, 0, 200), c[3] = {number(L, 4, 255, 0, 999), number(L, 5, 255, 0, 999), number(L, 6, 255, 0, 999)}, alpha = number(L, 7, 1, 0, 1);
  uint8_t *rgb = canvasOf(L)->rgb;
  const int x0 = (int)clamp(cx - q, 0, W), x1 = (int)clamp(cx + q + 2, 0, W), y0 = (int)clamp(cy - q, 0, H), y1 = (int)clamp(cy + q + 2, 0, H);
  for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) {
    const float d = q - hypotf(x - cx, y - cy) + .35f; if (d <= 0) continue;
    const float a = d < 1 ? d * alpha : alpha; uint8_t *z = rgb + (y * W + x) * 3;
    for (int k = 0; k < 3; k++) z[k] = (uint8_t)clamp(z[k] + (c[k] - z[k]) * a, 0, 255);
  }
  LuaFx::charge(L, 20 + (x1 - x0) * (y1 - y0) / 4);
  return 0;
}

int l_field(lua_State *L) {
  size_t n; const char *code = luaL_checklstring(L, 1, &n); TransitStage &s = stage(L);
  const bool vars = lua_istable(L, 2);
  uint32_t sum = 2166136261u; for (size_t i = 0; i < n; i++) sum = (sum ^ (uint8_t)code[i]) * 16777619u;
  TransitStage::Prog *p = nullptr;
  for (int i = 0; i < s.progs; i++) if (s.prog[i].sum == sum) p = &s.prog[i];
  if (!p) {
    if (s.progs == 5) return luaL_error(L, "tr.field: не больше пяти формул в одной смене");
    p = &s.prog[s.progs]; p->sum = sum; p->givens = 0;
    if (vars) for (lua_pushnil(L); lua_next(L, 2); lua_pop(L, 1)) {
      if (lua_type(L, -2) != LUA_TSTRING || p->givens == Shader::GIVEN) return luaL_error(L, "tr.field: до 12 чисел по именам: {R=5}");
      snprintf(p->given[p->givens++], 12, "%s", lua_tostring(L, -2));
    }
    if (const char *e = p->s.compile(code, p->given, p->givens)) return luaL_error(L, "tr.field, %s", e);
    s.progs++;
  }
  float g[Shader::GIVEN] = {};
  if (vars) { const O o = {L, 2}; for (int i = 0; i < p->givens; i++) g[i] = o.num(p->given[i], 0); }
  LuaFx::charge(L, 1000 + p->s.heavy() * 700);
  const LuaPxCanvas *c = canvasOf(L);
  lua_getglobal(L, "PERIOD"); const float sec = lua_isnumber(L, -1) ? (float)lua_tonumber(L, -1) : 1; lua_pop(L, 1);
  p->s.draw(s.rows, g, s.a, s.b, cloud(s), (float)c->clock.phase, (float)c->clock.phase * sec, (float)(s.seed & 0xFFFFFF), c->rgb);
  return 0;
}

int l_run(lua_State *L) {
  luaL_checktype(L, 1, LUA_TTABLE); TransitStage &s = stage(L);
  const void *t = lua_topointer(L, 1);
  if (!s.begun || t != s.table) {
    if (s.begun) return luaL_error(L, "tr.run: одна таблица на смену, сделай её один раз, до draw()");
    const O o = {L, 1};
    if (const char *e = readRecipe(o, s.recipe)) return luaL_error(L, "tr.run: %s", e);
    lua_settop(L, 2);
    begin(s.recipe, s.room, s.a, s.b, s.seed); s.table = t; s.begun = true;
  }
  LuaFx::charge(L, 20000);
  draw(s.recipe, s.room, s.a, s.b, number(L, 2, (float)canvasOf(L)->clock.phase, 0, 1), canvasOf(L)->rgb);
  return 0;
}

// A lens: whole numbers, the light squared before and rooted after, so that a bright point spreads into a disc of its own.
uint8_t rooted(uint32_t v) { uint32_t r = 0, b = 1u << 14; while (b > v) b >>= 2; while (b) { if (v >= r + b) { v -= r + b; r = (r >> 1) + b; } else r >>= 1; b >>= 2; } return (uint8_t)(r > 255 ? 255 : r); }
void boxed(const uint16_t *v, uint16_t *o, int n, int q) {
  uint32_t s = v[0] * (uint32_t)(q + 1); for (int i = 1; i <= q; i++) s += v[i < n ? i : n - 1];
  const uint32_t k = 65536 / (2 * q + 1);
  for (int i = 0; i < n; i++) { o[i] = (uint16_t)((s >> 4) * k >> 12); s += v[i + q + 1 < n ? i + q + 1 : n - 1]; s -= v[i - q > 0 ? i - q : 0]; }
}
int l_blur(lua_State *L) {
  const int n = (int)(number(L, 1, 0, 0, 14) + .5f); if (n < 1) return 0;
  uint8_t *out = canvasOf(L)->rgb; uint16_t v[W], w[W]; const int q2 = (n + 1) / 2;
  const auto line = [&](uint8_t *o, int len, int step) { for (int i = 0; i < len; i++) v[i] = o[i * step] * o[i * step]; boxed(v, w, len, n); boxed(w, v, len, q2); for (int i = 0; i < len; i++) o[i * step] = rooted(v[i]); };
  for (int y = 0; y < H; y++) for (int c = 0; c < 3; c++) line(out + y * W * 3 + c, W, 3);
  for (int x = 0; x < W; x++) for (int c = 0; c < 3; c++) line(out + x * 3 + c, H, W * 3);
  LuaFx::charge(L, 60000);
  return 0;
}
const luaL_Reg kFuncs[] = {{"old", l_old}, {"new", l_new}, {"get", l_get}, {"card", l_card}, {"disc", l_disc}, {"field", l_field}, {"run", l_run}, {"blur", l_blur}, {"noise", l_noise}, {"rnd", l_rnd}, {nullptr, nullptr}};
}  // namespace

void transitStageReset(TransitStage *s, uint32_t seed) { s->seed = seed; s->clouded = s->begun = false; s->table = nullptr; s->progs = 0; }
void transitLuaOpen(lua_State *L, LuaPxCanvas *canvas) {
  if (!canvas->transit) return;
  lua_newtable(L);
  for (const luaL_Reg *f = kFuncs; f->name; f++) { lua_pushlightuserdata(L, canvas); lua_pushcclosure(L, f->func, 1); lua_setfield(L, -2, f->name); }
  lua_setglobal(L, "tr");
}
#endif
