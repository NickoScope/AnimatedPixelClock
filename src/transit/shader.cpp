#include "shader.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fast.h"                                                      // last: it takes the names of the library's

namespace transit {
namespace {
enum Op : uint8_t { NUM, MOV, ADD, SUB, MUL, DIV, MOD, NEG, LT, LE, EQ, AND, OR, NOT, SEL, SIN, COS, ABS, FLOOR, FRACT, SQRT, MIN, MAX, CLAMP, MIX, SMOOTH, STEP, HYPOT, ATAN, POW, EXP, RND, NOISE, OLD, NEW, HSV, PICK, X, Y, T, S, U, V, R, ANG, SEED, GIVEN };
inline uint32_t hash(uint32_t x) { x ^= x >> 16; x *= 0x7feb352d; x ^= x >> 15; x *= 0x846ca68b; return x ^ x >> 16; }
inline float atan01(float y, float x) {                                // turns, -0.5..0.5
  const float ax = x < 0 ? -x : x, ay = y < 0 ? -y : y, m = (ax < ay ? ax : ay) / ((ax > ay ? ax : ay) + 1e-9f), s = m * m;
  float a = ((-.0464964749f * s + .15931422f) * s - .327622764f) * s * m + m;
  if (ay > ax) a = 1.5707963f - a;
  if (x < 0) a = 3.1415927f - a;
  return (y < 0 ? -a : a) * .15915494f;
}
inline float bound(float v) { return v > -1e6f && v < 1e6f ? v : 0; }  // no endless numbers go on, nor what is no number
}  // namespace

void Shader::space() {
  for (;; p_++) {
    if (*p_ == '\n') line_++;
    if (*p_ == '/' && p_[1] == '/') { while (*p_ && *p_ != '\n') p_++; p_--; continue; }
    if (*p_ != ' ' && *p_ != '\t' && *p_ != '\r' && *p_ != '\n') return;
  }
}
bool Shader::take(const char *s) { space(); const size_t n = strlen(s); if (strncmp(p_, s, n)) return false; p_ += n; return true; }
bool Shader::word(char *o, int n) {
  space(); int k = 0;
  const auto letter = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; };
  if (!letter(*p_)) return false;
  while (letter(*p_) || (*p_ >= '0' && *p_ <= '9')) { if (k < n - 1) o[k++] = *p_; p_++; }
  o[k] = 0;
  return true;
}
Shader::Val Shader::fail(const char *why) { if (!err_) { snprintf(msg_, sizeof msg_, "строка %d: %s", line_, why); err_ = msg_; } return {-1, 1, 0, false}; }
// What changes from row to row lives at the bottom and gives its place up; what is the same for the whole picture is laid at the
// top and stays, where no row ever writes.
int Shader::room(int w, int on) {
  if (!(on & 2)) { if (low_ - w <= high_) return -1; return low_ -= w; }
  for (int i = 0; i + w <= low_; i++) { bool free = true; for (int k = 0; k < w; k++) free &= !used_[i + k]; if (free) { for (int k = 0; k < w; k++) used_[i + k] = true; if (i + w > high_) high_ = i + w; return i; } }
  return -1;
}
// What is worked out once for the whole picture keeps its place: the next row reads it again.
void Shader::drop(const Val &v) { if (v.r >= 0 && v.temp && (v.on & 2)) for (int k = 0; k < v.wide; k++) used_[v.r + k] = false; }
Shader::Val Shader::emit(int op, Val a, Val b, Val c, int w, int num) {
  if (err_) return {-1, 1, 0, false};
  const int own = op == X || op == U ? 1 : op == Y || op == V ? 2 : op == R || op == ANG ? 3 : 0, on = a.on | b.on | c.on | own;
  const int r = room(w, on);                                           // before the old ones go: a step never writes where it reads
  if (r < 0) return fail("слишком длинное выражение, разбей на строки");
  if (n_ >= STEPS) return fail("программа слишком длинная");
  st_[n_++] = {(uint8_t)op, (uint8_t)r, (uint8_t)(a.r < 0 ? 0 : a.r), (uint8_t)(b.r < 0 ? 0 : b.r), (uint8_t)(c.r < 0 ? 0 : c.r), (uint8_t)on, (uint8_t)(a.on & 1), (uint8_t)(b.on & 1), (uint8_t)(c.on & 1), (uint16_t)num};
  each_ += on == 3;
  return {(int16_t)r, (uint8_t)w, (uint8_t)on, true};
}
static const int kNone = -1;
Shader::Val Shader::number(float f) {
  for (int i = 0; i < nums_; i++) if (!memcmp(&num_[i], &f, sizeof f)) return {of_[i], 1, 0, false};
  if (nums_ >= NUMS) return fail("слишком много чисел");
  num_[nums_] = f;
  const Val no = {kNone, 1, 0, false}, v = emit(NUM, no, no, no, 1, nums_);
  of_[nums_++] = v.r;
  return v;
}
// One operation on numbers, or on each of the three of a colour, a plain number standing for three.
Shader::Val Shader::each3(int op, Val a, Val b, Val c) {
  if (err_) return {-1, 1, 0, false};
  const Val no = {kNone, 1, 0, false};
  const int w = (a.r >= 0 && a.wide == 3) || (b.r >= 0 && b.wide == 3) || (c.r >= 0 && c.wide == 3) ? 3 : 1;
  Val o;
  if (w == 1) o = emit(op, a, b, c, 1);
  else {
    const int on = a.on | b.on | c.on, r = room(3, on);
    if (r < 0) return fail("слишком длинное выражение, разбей на строки");
    if (n_ + 3 > STEPS) return fail("программа слишком длинная");
    const auto of = [&](const Val &v, int k) { return (uint8_t)(v.r < 0 ? 0 : v.wide == 3 ? v.r + k : v.r); };
    for (int k = 0; k < 3; k++) { st_[n_++] = {(uint8_t)op, (uint8_t)(r + k), of(a, k), of(b, k), of(c, k), (uint8_t)on, (uint8_t)(a.on & 1), (uint8_t)(b.on & 1), (uint8_t)(c.on & 1), 0}; each_ += on == 3; }
    o = {(int16_t)r, 3, (uint8_t)on, true};
  }
  (void)no;
  drop(a); drop(b); drop(c);
  return o;
}

Shader::Val Shader::choice() {
  if (++depth_ > 24) return fail("слишком много скобок");
  Val c = logic();
  if (!err_ && take("?")) {
    const Val a = choice(); if (!take(":")) { depth_--; return fail("после ? нужно :"); }
    const Val b = choice();
    if (!err_ && c.wide != 1) { depth_--; return fail("условие должно быть числом"); }
    c = each3(SEL, c, a, b);
  }
  depth_--;
  return c;
}
Shader::Val Shader::logic() {
  const Val no = {kNone, 1, 0, false};
  Val a = compare();
  while (!err_) { if (take("&&")) { const Val b = compare(); a = each3(AND, a, b, no); } else if (take("||")) { const Val b = compare(); a = each3(OR, a, b, no); } else break; }
  return a;
}
Shader::Val Shader::compare() {
  const Val no = {kNone, 1, 0, false};
  Val a = sum();
  while (!err_) {
    if (take("<=")) { const Val b = sum(); a = each3(LE, a, b, no); } else if (take(">=")) { const Val b = sum(); a = each3(LE, b, a, no); }
    else if (take("==")) { const Val b = sum(); a = each3(EQ, a, b, no); }
    else if (take("<")) { const Val b = sum(); a = each3(LT, a, b, no); } else if (take(">")) { const Val b = sum(); a = each3(LT, b, a, no); }
    else break;
  }
  return a;
}
Shader::Val Shader::sum() {
  const Val no = {kNone, 1, 0, false};
  Val a = product();
  while (!err_) { if (take("+")) { const Val b = product(); a = each3(ADD, a, b, no); } else if (take("-")) { const Val b = product(); a = each3(SUB, a, b, no); } else break; }
  return a;
}
Shader::Val Shader::product() {
  const Val no = {kNone, 1, 0, false};
  Val a = unary();
  while (!err_) { if (take("*")) { const Val b = unary(); a = each3(MUL, a, b, no); } else if (take("/")) { const Val b = unary(); a = each3(DIV, a, b, no); } else if (take("%")) { const Val b = unary(); a = each3(MOD, a, b, no); } else break; }
  return a;
}
Shader::Val Shader::unary() {
  const Val no = {kNone, 1, 0, false};
  if (++depth_ > 24) return fail("слишком много скобок");
  Val o;
  if (take("-")) o = each3(NEG, unary(), no, no); else if (take("!")) o = each3(NOT, unary(), no, no); else o = atom();
  depth_--;
  return o;
}
Shader::Val Shader::atom() {
  if (err_) return {-1, 1, 0, false};
  const Val no = {kNone, 1, 0, false};
  if (take("(")) { const Val v = choice(); if (!take(")")) return fail("не закрыта скобка"); return v; }
  space();
  if ((*p_ >= '0' && *p_ <= '9') || *p_ == '.') { char *e = nullptr; const float f = strtof(p_, &e); if (e == p_) return fail("не число"); p_ = e; return number(f); }
  char w[16];
  if (!word(w, sizeof w)) { char m[60]; snprintf(m, sizeof m, *p_ && (uint8_t)*p_ < 128 ? "непонятно: «%c»" : "выражение оборвано", *p_); return fail(m); }
  Val v;
  if (take("(")) v = call(w);
  else {
    static const struct { const char *n; uint8_t op; } B[] = {{"x", X}, {"y", Y}, {"t", T}, {"s", S}, {"u", U}, {"v", V}, {"r", R}, {"ang", ANG}, {"seed", SEED}};
    int k = names_ - 1; while (k >= 0 && strcmp(name_[k].s, w)) k--;
    if (k >= 0) v = name_[k].v;
    else {
      if (!strcmp(w, "pi")) v = number(3.1415927f);
      else {
        int i = 0; while (i < 9 && strcmp(B[i].n, w)) i++;
        if (i == 9) { char m[70]; snprintf(m, sizeof m, "нет такого имени: %s", w); return fail(m); }
        v = emit(B[i].op, no, no, no, 1);
        if (names_ < NAMES && !err_) { strcpy(name_[names_].s, w); v.temp = false; name_[names_++].v = v; }      // worked out once
      }
    }
  }
  if (!err_ && *p_ == '.' && v.wide == 3 && (p_[1] == 'r' || p_[1] == 'g' || p_[1] == 'b')) {      // one of the three
    const int k = p_[1] == 'r' ? 0 : p_[1] == 'g' ? 1 : 2; p_ += 2;
    const Val one = {(int16_t)(v.r + k), 1, v.on, false}, o = emit(MOV, one, no, no, 1); drop(v); return o;
  }
  return v;
}
Shader::Val Shader::call(const char *f) {
  const Val no = {kNone, 1, 0, false};
  Val a[3] = {no, no, no}; int n = 0;
  if (!take(")")) for (;;) { if (n == 3) return fail("у функции не больше трёх значений"); a[n++] = choice(); if (err_) return no; if (take(")")) break; if (!take(",")) return fail("между значениями нужна запятая"); }
  static const struct { const char *n; uint8_t op, args; } F[] = {{"sin", SIN, 1}, {"cos", COS, 1}, {"abs", ABS, 1}, {"floor", FLOOR, 1}, {"fract", FRACT, 1}, {"sqrt", SQRT, 1}, {"min", MIN, 2}, {"max", MAX, 2},
    {"clamp", CLAMP, 3}, {"mix", MIX, 3}, {"smooth", SMOOTH, 3}, {"step", STEP, 2}, {"hypot", HYPOT, 2}, {"atan", ATAN, 2}, {"pow", POW, 2}, {"exp", EXP, 1}, {"rnd", RND, 2}, {"noise", NOISE, 2}};
  for (const auto &k : F) if (!strcmp(k.n, f)) {
    if (n != k.args && !(k.op == RND && n == 1)) { char m[70]; snprintf(m, sizeof m, "%s: нужно значений %d", f, k.args); return fail(m); }
    if (k.op == RND && n == 1) a[1] = number(0);
    if ((k.op == RND || k.op == NOISE || k.op == HYPOT || k.op == ATAN) && (a[0].wide | a[1].wide) != 1) return fail("здесь нужны числа, а не цвет");
    return each3(k.op, a[0], a[1], a[2]);
  }
  const bool o = !strcmp(f, "old"), w = !strcmp(f, "new"), h = !strcmp(f, "hsv"), c = !strcmp(f, "rgb"), g = !strcmp(f, "mono"), pk = !strcmp(f, "pick");
  if (g) {
    if (n != 1 || a[0].wide != 3) return fail("mono: нужен один цвет");
    const Val r = {a[0].r, 1, a[0].on, false}, gr = {(int16_t)(a[0].r + 1), 1, a[0].on, false}, b = {(int16_t)(a[0].r + 2), 1, a[0].on, false};
    const Val x = each3(MUL, r, number(.3f), no), y = each3(MUL, gr, number(.59f), no), z = each3(MUL, b, number(.11f), no); drop(a[0]);
    return each3(ADD, each3(ADD, x, y, no), z, no);
  }
  if (!o && !w && !h && !c && !pk) { char m[70]; snprintf(m, sizeof m, "нет такой функции: %s", f); return fail(m); }
  if (n != (o || w ? 2 : 3)) { char m[70]; snprintf(m, sizeof m, "%s: нужно значений %d", f, o || w ? 2 : 3); return fail(m); }
  for (int i = 0; i < n; i++) if (a[i].wide != 1) return fail("здесь нужны числа, а не цвет");
  if (c) {
    const int on = a[0].on | a[1].on | a[2].on, r = room(3, on); if (r < 0) return fail("слишком длинное выражение, разбей на строки");
    if (n_ + 3 > STEPS) return fail("программа слишком длинная");
    for (int i = 0; i < 3; i++) { st_[n_++] = {MOV, (uint8_t)(r + i), (uint8_t)a[i].r, 0, 0, (uint8_t)on, (uint8_t)(a[i].on & 1), 0, 0, 0}; each_ += on == 3; }
    for (int i = 0; i < 3; i++) drop(a[i]);
    return {(int16_t)r, 3, (uint8_t)on, true};
  }
  const Val v = emit(o ? OLD : w ? NEW : pk ? PICK : HSV, a[0], a[1], a[2], 3);
  for (int i = 0; i < 3; i++) drop(a[i]);
  if (v.on == 3) each_ += 4;                                                          // a look into a picture is dearer
  return v;
}

const char *Shader::compile(const char *code, const char (*given)[12], int givens) {
  memset(used_, 0, sizeof used_); low_ = REGS; high_ = 0;
  n_ = nums_ = names_ = each_ = depth_ = 0; line_ = 1; out_ = -1; err_ = nullptr; p_ = code;
  if (strlen(code) > 4000) return "код длиннее 4000 знаков";
  for (int i = 0; i < givens && i < GIVEN; i++) { const Val no = {kNone, 1, 0, false}; Val v = emit(transit::GIVEN, no, no, no, 1, i); v.temp = false; strncpy(name_[names_].s, given[i], 11); name_[names_].s[11] = 0; name_[names_++].v = v; }
  while (!err_) {
    space();
    if (*p_ == ';') { p_++; continue; }
    if (!*p_) break;
    char w[12];
    if (!word(w, sizeof w)) { fail("строка начинается с имени: имя = выражение"); break; }
    if (!take("=") || *p_ == '=') { fail("после имени нужно ="); break; }
    Val v = choice();
    if (err_) break;
    space();
    if (*p_ && *p_ != ';') {                                           // a new line may stand for the semicolon
      const char *q = p_ - 1; bool nl = false; while (q >= code && (*q == ' ' || *q == '\n' || *q == '\r' || *q == '\t')) { nl |= *q == '\n'; q--; }
      if (!nl) { fail("между действиями нужна точка с запятой или новая строка"); break; }
    }
    const bool out = !strcmp(w, "out");
    if (out && v.wide != 3) { fail("out должен быть цветом: old, new, mix, rgb, hsv"); break; }
    if (!v.temp) { const Val no = {kNone, 1, 0, false}; v = each3(MOV, v, no, no); if (err_) break; }      // a name of its own
    v.temp = false;
    int k = names_ - 1; while (k >= 0 && strcmp(name_[k].s, w)) k--;
    if (k >= 0) { Val old = name_[k].v; old.temp = true; drop(old); name_[k].v = v; }
    else { if (names_ >= NAMES) { fail("слишком много имён"); break; } strcpy(name_[names_].s, w); name_[names_++].v = v; }
    if (out) { out_ = v.r; outStep_ = v.on & 1; }
  }
  if (!err_ && out_ < 0) fail("нет строки out = цвет");
  if (!err_ && each_ > 260) { snprintf(msg_, sizeof msg_, "слишком тяжело: %d действий на точку, можно до 260", each_); err_ = msg_; }
  return err_;
}

// Only this in haste: with -O3 on the whole file this compiler (GCC 8.4, Xtensa) took one number of a formula for another.
#if defined(__XTENSA__)
#pragma GCC push_options
#pragma GCC optimize("O3")
#endif
void Shader::draw(Row *reg_, const float *given, const uint8_t *a, const uint8_t *b, const uint8_t *noise, float t, float seconds, float seed, uint8_t *out) {
  const int W = 128, H = 64;
  for (int y = 0; y < H; y++) {
    for (int k = 0; k < n_; k++) {
      const Step &q = st_[k];
      if (y && !(q.on & 2)) continue;                                  // the same in every row: done once
      const int n = q.on & 1 ? W : 1, sa = q.sa, sb = q.sb, sc = q.sc;      // a number that is the same along the row is read again and again
      float *o = reg_[q.to]; const float *p = reg_[q.a], *r = reg_[q.b], *c = reg_[q.c]; float *const end = o + n;
#define ONE(e) for (; o < end; o++, p += sa) { const float A = *p; *o = (e); } break
#define TWO(e) for (; o < end; o++, p += sa, r += sb) { const float A = *p, B = *r; *o = (e); } break
#define THREE(e) for (; o < end; o++, p += sa, r += sb, c += sc) { const float A = *p, B = *r, C = *c; *o = (e); } break
#define ROW(e) for (int i = 0; i < n; i++) o[i] = (e); break
      switch (q.op) {
      case NUM: *o = num_[q.num]; break;
      case MOV: ONE(A);
      case ADD: TWO(A + B);
      case SUB: TWO(A - B);
      case MUL: if (!sb) { const float B = *r; ONE(A * B); } TWO(A * B);
      case DIV: if (!sb) { const float B = *r > 1e-6f || *r < -1e-6f ? 1 / *r : 0; ONE(A * B); } TWO(B > 1e-6f || B < -1e-6f ? A / B : 0);
      case MOD: TWO(B > 1e-6f || B < -1e-6f ? A - floorf(bound(A / B)) * B : 0);
      case NEG: ONE(-A);
      case LT: TWO(A < B ? 1.f : 0.f);
      case LE: TWO(A <= B ? 1.f : 0.f);
      case EQ: TWO(A == B ? 1.f : 0.f);
      case AND: TWO(A != 0 && B != 0 ? 1.f : 0.f);
      case OR: TWO(A != 0 || B != 0 ? 1.f : 0.f);
      case NOT: ONE(A != 0 ? 0.f : 1.f);
      case SEL: THREE(A != 0 ? B : C);
      case SIN: ONE(sinf(bound(A)));
      case COS: ONE(cosf(bound(A)));
      case ABS: ONE(A < 0 ? -A : A);
      case FLOOR: ONE(floorf(bound(A)));
      case FRACT: for (; o < end; o++, p += sa) { const float A = bound(*p); *o = A - floorf(A); } break;
      case SQRT: ONE(A > 0 ? sqrtf(A) : 0);
      case MIN: TWO(A < B ? A : B);
      case MAX: TWO(A > B ? A : B);
      case CLAMP: THREE(A < B ? B : A > C ? C : A);
      case MIX: THREE(A + (B - A) * C);
      case SMOOTH: for (; o < end; o++, p += sa, r += sb, c += sc) { const float d = *r - *p; float v = d > 1e-6f || d < -1e-6f ? (*c - *p) / d : *c < *p ? 0 : 1; v = v < 0 ? 0 : v > 1 ? 1 : v; *o = v * v * (3 - 2 * v); } break;
      case STEP: TWO(B >= A ? 1.f : 0.f);
      case HYPOT: TWO(hypotf(A, B));
      case ATAN: TWO(atan01(A, B));
      case POW: TWO(A > 0 ? bound(powf(A, B)) : 0);
      case EXP: ONE(A < 14 ? expf(A) : 0);
      case RND: TWO((float)(hash((uint32_t)(int32_t)floorf(bound(A)) * 374761u + (uint32_t)(int32_t)floorf(bound(B)) * 668265u + (uint32_t)seed) >> 8) / 16777216.f);
      case NOISE: TWO(noise[((int)floorf(bound(B)) & 63) << 7 | ((int)floorf(bound(A)) & 127)] * (1 / 255.f));
      case OLD: case NEW: case PICK: {                                 // beyond the edge there is nothing
        const uint8_t *s = q.op == OLD ? a : b; const float *px = p, *py = r; int ax = sa, ay = sb; const bool pick = q.op == PICK;
        if (pick) { px = r; py = c; ax = sb; ay = sc; }
        float *g = reg_[q.to + 1], *l = reg_[q.to + 2];
        for (; o < end; o++, g++, l++, px += ax, py += ay) {
          const float fx = *px + .5f, fy = *py + .5f;
          if (pick) { s = *p != 0 ? b : a; p += sa; }
          if (!(fx >= 0 && fx < W && fy >= 0 && fy < H)) { *o = *g = *l = 0; continue; }
          const uint8_t *z = s + ((int)fy * W + (int)fx) * 3; *o = z[0] * (1 / 255.f); *g = z[1] * (1 / 255.f); *l = z[2] * (1 / 255.f);
        }
        break;
      }
      case HSV: {
        float *g = reg_[q.to + 1], *l = reg_[q.to + 2];
        for (; o < end; o++, g++, l++, p += sa, r += sb, c += sc) {
          const float h = bound(*p); const float z = (h - floorf(h)) * 6; const auto f = [&](float at) { float d = z - at; if (d < 0) d = -d; if (d > 3) d = 6 - d; return d < 1 ? 1.f : d < 2 ? 2 - d : 0.f; };
          const float w = *c, sat = *r; *o = w * (1 - sat + sat * f(0)); *g = w * (1 - sat + sat * f(2)); *l = w * (1 - sat + sat * f(4));
        }
        break;
      }
      case X: ROW((float)i);
      case Y: *o = (float)y; break;
      case T: *o = t; break;
      case S: *o = seconds; break;
      case U: ROW(i - 63.5f);
      case V: *o = y - 31.5f; break;
      case R: ROW(hypotf(i - 63.5f, y - 31.5f));
      case ANG: ROW(atan01(y - 31.5f, i - 63.5f));
      case transit::GIVEN: *o = bound(given[q.num]); break;
      default: *o = seed * (1 / 16777216.f);
      }
#undef ROW
#undef ONE
#undef TWO
#undef THREE
    }
    uint8_t *z = out + y * W * 3;
    for (int k = 0; k < 3; k++) { const float *v = reg_[out_ + k]; for (int i = 0; i < W; i++, v += outStep_) { const float f = *v * 255.f + .5f; z[i * 3 + k] = f > 0 ? f < 255 ? (uint8_t)f : 255 : 0; } }
  }
}
}  // namespace transit
