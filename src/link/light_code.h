#pragma once
// ============================================================
// light_code.h - effects for the LED strip, written by the agent
// ============================================================
// A few lines of arithmetic, worked out by the Sense for every LED, 50 times a second:
//
//   frame:                          once a frame; its variables stay from frame to frame, 0 at the start
//     ph = ph + dt * (0.2 + bass);
//   led:                            for each LED; it says the colour, r g b or h s v, 0..1
//     h = ph + x; v = 0.2 + 0.8 * level;
//
// Known: i n x (0..1 along the strip) t dt, the music level bass mid treble beat (1 at a beat, then falling) band(0..31),
// hour (0..24) air (0..1) temp, pr pg pb: the picture on the screen above this LED, the LED's own m, kept from the frame before, and old(d), the m of the LED d places on; r g b h s v pi.
// + - * / % < > <= >= == != && || ! ?: and sin cos abs floor fract sqrt exp pow min max clamp mix step smooth noise rand.
//
// No loops and no jumps back, so a program always ends; the lengths below bound what a frame can cost. No Arduino and
// no allocation: the panel compiles it to say what is wrong, the Sense to run it, tools/link/link_test.cpp to try it.
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace lightcode {
const int kSource = 900, kOps = 320, kStack = 24, kNames = 24, kLeds = 144;

struct Music { float level = 0, bass = 0, mid = 0, treble = 0, beat = 0; const float *bands = nullptr;
               float hour = 12, air = 1, temp = 20; const float *picture = nullptr; };       // picture: r g b of each LED


class Program {
public:
  // false: error() says what and where.
  bool compile(const char *src) {
    ops_ = names_ = 0; frameEnd_ = 0; hsv_ = false; err_[0] = 0;
    memset(var_, 0, sizeof var_); memset(m_, 0, sizeof m_); memset(was_, 0, sizeof was_);
    p_ = start_ = src; fresh_ = nullptr;
    if (strlen(src) > (size_t)kSource) return fail("длиннее 900 знаков");
    inLed_ = true;
    bool sawLed = false, sawColour = false;
    for (;;) {
      skip();
      if (!*p_) break;
      if (*p_ == ';') { p_++; continue; }
      char w[12];
      const char *at = p_;
      if (!word(w)) return fail("ожидалось имя");
      skip();
      if (*p_ == ':' && !strcmp(w, "frame")) { p_++; if (sawLed || ops_) return fail("frame: стоит первым и один раз"); inLed_ = false; continue; }
      if (*p_ == ':' && !strcmp(w, "led")) { p_++; if (sawLed) return fail("led: один раз"); sawLed = inLed_ = true; frameEnd_ = ops_; continue; }
      if (*p_ != '=' || p_[1] == '=') { p_ = at; return fail("ожидалось имя = выражение"); }
      p_++;
      const int slot = target(w);
      if (slot < 0) { p_ = at; return false; }
      if (inLed_ && slot >= R && slot <= V) sawColour = true;
      if (inLed_ && slot >= H && slot <= V) hsv_ = true;
      depth_ = 0; nest_ = 0;
      if (!expr() || !emit(STORE, slot)) return false;
      skip();
      if (*p_ == ';') p_++;
      else if (*p_ && strncmp(p_, "led", 3) && fresh_ != p_) return fail("ожидалась ;");
    }
    if (!inLed_) return fail("нет части led:");
    if (!sawColour) return fail("в led: не задан цвет: r g b или h s v");
    good_ = true;
    return true;
  }
  const char *error() const { return err_; }
  bool good() const { return good_; }
  bool sees() const { for (int k = 0; k < ops_; k++) if (code_[k].op == LOAD && code_[k].slot >= PR && code_[k].slot <= PB) return true; return false; }
  bool hears() const {                           // does it ask for the music
    for (int k = 0; k < ops_; k++) if (code_[k].op == BAND || (code_[k].op == LOAD && code_[k].slot >= LEVEL && code_[k].slot <= BEAT)) return true;
    return false;
  }

  // One frame. out: n times r, g, b, 0..1.
  float seen[kLeds * 3];
  float shown[kLeds * 3];                        // room for a frame, where the program itself is kept
  void run(float t, float dt, int n, const Music &a, float *out) {
    if (n > kLeds) n = kLeds;
    a_ = &a; n_ = n;
    var_[N] = (float)n; var_[T] = t; var_[DT] = dt; var_[PI_] = 3.14159265f;
    var_[LEVEL] = a.level; var_[BASS] = a.bass; var_[MID] = a.mid; var_[TREBLE] = a.treble; var_[BEAT] = a.beat;
    var_[HOUR] = a.hour; var_[AIR] = a.air; var_[TEMP] = a.temp;
    i_ = 0;
    exec(0, frameEnd_);
    memcpy(was_, m_, sizeof was_);
    for (int i = 0; i < n; i++) {
      i_ = i;
      var_[I] = (float)i; var_[X] = n > 1 ? (float)i / (n - 1) : 0; var_[M] = was_[i];
      for (int k = 0; k < 3; k++) var_[PR + k] = a.picture ? a.picture[i * 3 + k] : 0;
      var_[R] = var_[G] = var_[B] = var_[H] = 0; var_[S] = var_[V] = 1;
      exec(frameEnd_, ops_);
      m_[i] = var_[M];
      float *o = out + i * 3;
      if (hsv_) {
        float h = var_[H] - floorf(var_[H]);
        const float s = unit(var_[S]), v = unit(var_[V]);
        for (int k = 0; k < 3; k++) { float d = fabsf(h * 6 - k * 2); if (d > 3) d = 6 - d; o[k] = v * (1 - s + s * unit(2 - d)); }
      } else for (int k = 0; k < 3; k++) o[k] = unit(var_[R + k]);
    }
  }

private:
  enum { I, N, X, T, DT, LEVEL, BASS, MID, TREBLE, BEAT, M, PI_, HOUR, AIR, TEMP, PR, PG, PB, R, G, B, H, S, V, OWN };
  enum Op : uint8_t { NUM, LOAD, STORE, ADD, SUB, MUL, DIV, MOD, LT, GT, LE, GE, EQ, NE, AND, OR, NOT, NEG, PICK,
                      SIN, COS, ABS, FLOOR, FRACT, SQRT, EXP, POW, MIN, MAX, CLAMP, MIX, STEP, SMOOTH, NOISE, RAND, BAND, OLD };
  struct Code { Op op; uint8_t slot; float num; };
  static float unit(float v) { return v > 0 ? v < 1 ? v : 1 : 0; }        // not a number is 0 too
  static float tame(float v) { return v > -1e9f && v < 1e9f ? v : 0; }
  static uint32_t hash(uint32_t x) { x ^= x >> 16; x *= 0x7feb352d; x ^= x >> 15; x *= 0x846ca68b; return x ^ x >> 16; }
  static float grain(float x) { return (hash((uint32_t)(int32_t)floorf(x) + 77) & 0xFFFF) / 65536.0f; }

  bool fail(const char *what) {
    if (!err_[0]) {
      int line = 1; const char *b = start_;
      for (const char *c = start_; c < p_; c++) if (*c == '\n') { line++; b = c + 1; }
      snprintf(err_, sizeof err_, "%s: строка %d, знак %d", what, line, (int)(p_ - b) + 1);
    }
    return good_ = false;
  }
  void skip() {
    for (bool line = false;; p_++) {
      if (*p_ == '#' || (*p_ == '/' && p_[1] == '/')) while (*p_ && *p_ != '\n') p_++;
      if (*p_ == '\n') line = true;
      if (*p_ != ' ' && *p_ != '\t' && *p_ != '\r' && *p_ != '\n') { if (line) fresh_ = p_; return; }
    }
  }
  static bool letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
  static bool digit(char c) { return c >= '0' && c <= '9'; }
  bool word(char *w) {
    int k = 0;
    if (!letter(*p_)) return false;
    while (letter(*p_) || digit(*p_)) { if (k >= 11) return false; w[k++] = *p_++; }
    w[k] = 0;
    return true;
  }
  static int known(const char *w) {
    static const char *const K[] = {"i", "n", "x", "t", "dt", "level", "bass", "mid", "treble", "beat", "m", "pi", "hour", "air", "temp", "pr", "pg", "pb", "r", "g", "b", "h", "s", "v"};
    for (int k = 0; k < OWN; k++) if (!strcmp(w, K[k])) return k;
    return -1;
  }
  int own(const char *w, bool make) {
    for (int k = 0; k < names_; k++) if (!strcmp(w, name_[k])) return OWN + k;
    if (!make) return -1;
    if (names_ >= kNames) { fail("слишком много переменных"); return -1; }
    strcpy(name_[names_], w);
    return OWN + names_++;
  }
  int target(const char *w) {
    const int k = known(w);
    if (k < 0) { if (function(w) >= 0) { fail("это имя функции"); return -1; } return own(w, true); }
    if (!inLed_ || (k != M && k < R)) { fail(inLed_ ? "это имя только для чтения" : "в frame: цвет и готовые имена не задаются"); return -1; }
    return k;
  }
  bool emit(Op op, int slot = 0, float num = 0) {
    if (ops_ >= kOps) return fail("слишком длинно");
    code_[ops_++] = {op, (uint8_t)slot, num};
    return true;
  }
  bool push() { return ++depth_ <= kStack ? true : fail("слишком сложное выражение"); }

  struct F { const char *name; Op op; int args; };
  static int function(const char *w) {
    for (int k = 0; k < 19; k++) if (!strcmp(w, fn(k).name)) return k;
    return -1;
  }
  static const F &fn(int k) {
    static const F L[] = {{"sin", SIN, 1}, {"cos", COS, 1}, {"abs", ABS, 1}, {"floor", FLOOR, 1}, {"fract", FRACT, 1}, {"sqrt", SQRT, 1}, {"exp", EXP, 1},
                          {"pow", POW, 2}, {"min", MIN, 2}, {"max", MAX, 2}, {"clamp", CLAMP, 3}, {"mix", MIX, 3}, {"step", STEP, 2}, {"smooth", SMOOTH, 3},
                          {"noise", NOISE, 1}, {"rand", RAND, 1}, {"band", BAND, 1}, {"old", OLD, 1}, {"mod", MOD, 2}};
    return L[k];
  }
  bool primary() {
    skip();
    if (digit(*p_) || (*p_ == '.' && digit(p_[1]))) {
      float v = 0, k = 0.1f;
      while (digit(*p_)) v = v * 10 + (*p_++ - '0');
      if (*p_ == '.') for (p_++; digit(*p_); k /= 10) v += (*p_++ - '0') * k;
      return push() && emit(NUM, 0, tame(v));
    }
    if (*p_ == '(') {
      p_++;
      if (!expr()) return false;
      skip();
      if (*p_ != ')') return fail("не закрыта скобка");
      p_++;
      return true;
    }
    char w[12];
    const char *at = p_;
    if (!word(w)) return fail("ожидалось число или имя");
    const int f = function(w);
    skip();
    if (f >= 0) {
      if (*p_ != '(') return fail("функции нужны скобки");
      p_++;
      for (int k = 0; k < fn(f).args; k++) {
        if (!expr()) return false;
        skip();
        if (*p_ != (k + 1 < fn(f).args ? ',' : ')')) return fail("не то число аргументов");
        p_++;
      }
      depth_ -= fn(f).args - 1;
      return emit(fn(f).op);
    }
    int slot = known(w);
    if (slot < 0) slot = own(w, false);
    if (slot < 0) {                              // a frame's variable may be read before it is first set: it is 0 then
      if (inLed_) { p_ = at; return fail("неизвестное имя"); }
      slot = own(w, true);
      if (slot < 0) return false;
    }
    if (!inLed_ && (slot == I || slot == X || slot == M || (slot >= PR && slot <= V))) { p_ = at; return fail("в frame: нет отдельных светодиодов"); }
    return push() && emit(LOAD, slot);
  }
  bool unary() {
    if (++nest_ > 40) return fail("слишком глубокая вложенность");
    skip();
    bool ok;
    if (*p_ == '-') { p_++; ok = unary() && emit(NEG); }
    else if (*p_ == '!' && p_[1] != '=') { p_++; ok = unary() && emit(NOT); }
    else if (*p_ == '+') { p_++; ok = unary(); }
    else ok = primary();
    nest_--;
    return ok;
  }
  // The operator here, if it binds at least so strongly; its length.
  static int binary(const char *p, Op &op, int &power) {
    static const struct { char s[3]; Op op; int power; } L[] = {{"||", OR, 1}, {"&&", AND, 2}, {"==", EQ, 3}, {"!=", NE, 3}, {"<=", LE, 4}, {">=", GE, 4},
        {"<", LT, 4}, {">", GT, 4}, {"+", ADD, 5}, {"-", SUB, 5}, {"*", MUL, 6}, {"/", DIV, 6}, {"%", MOD, 6}};
    for (auto &o : L) { const int k = (int)strlen(o.s); if (!strncmp(p, o.s, k)) { op = o.op; power = o.power; return k; } }
    return 0;
  }
  bool climb(int least) {
    if (!unary()) return false;
    for (;;) {
      skip();
      Op op; int power;
      const int k = fresh_ == p_ && (*p_ == '-' || *p_ == '+') ? 0 : binary(p_, op, power);
      if (!k || power < least) return true;
      p_ += k;
      if (!climb(power + 1)) return false;
      depth_--;
      if (!emit(op)) return false;
    }
  }
  bool expr() {
    if (++nest_ > 40) return fail("слишком глубокая вложенность");
    if (!climb(1)) return false;
    skip();
    if (*p_ == '?') {                            // both sides are worked out, one is taken
      p_++;
      if (!expr()) return false;
      skip();
      if (*p_ != ':') return fail("ожидалось : после ?");
      p_++;
      if (!expr()) return false;
      depth_ -= 2;
      if (!emit(PICK)) return false;
    }
    nest_--;
    return true;
  }

  void exec(int from, int to) {
    float s[kStack + 2];
    int k = 0;
    for (int at = from; at < to; at++) {
      const Code &c = code_[at];
      switch (c.op) {
        case NUM: s[k++] = c.num; break;
        case LOAD: s[k++] = var_[c.slot]; break;
        case STORE: var_[c.slot] = tame(s[--k]); break;
        case NOT: s[k - 1] = s[k - 1] == 0; break;
        case NEG: s[k - 1] = -s[k - 1]; break;
        case SIN: s[k - 1] = sinf(tame(s[k - 1])); break;
        case COS: s[k - 1] = cosf(tame(s[k - 1])); break;
        case ABS: s[k - 1] = fabsf(s[k - 1]); break;
        case FLOOR: s[k - 1] = floorf(s[k - 1]); break;
        case FRACT: s[k - 1] = s[k - 1] - floorf(s[k - 1]); break;
        case SQRT: s[k - 1] = s[k - 1] > 0 ? sqrtf(s[k - 1]) : 0; break;
        case EXP: s[k - 1] = expf(s[k - 1] < 20 ? s[k - 1] : 20); break;
        case NOISE: { const float v = tame(s[k - 1]), f = v - floorf(v), u = f * f * (3 - 2 * f); s[k - 1] = grain(v) * (1 - u) + grain(v + 1) * u; break; }
        case RAND: s[k - 1] = grain(tame(s[k - 1])); break;
        case BAND: { const float v = s[k - 1]; s[k - 1] = a_->bands ? a_->bands[v > 0 ? v < 31 ? (int)v : 31 : 0] : 0; break; }
        case OLD: { const float v = i_ + tame(s[k - 1]); s[k - 1] = v > -0.5f && v < n_ - 0.5f ? was_[(int)(v + 0.5f)] : 0; break; }
        case CLAMP: k -= 2; { const float v = s[k - 1]; s[k - 1] = v < s[k] ? s[k] : v > s[k + 1] ? s[k + 1] : v; } break;
        case MIX: k -= 2; s[k - 1] += (s[k] - s[k - 1]) * s[k + 1]; break;
        case SMOOTH: k -= 2; { const float d = s[k] - s[k - 1], u = d == 0 ? 0 : unit((s[k + 1] - s[k - 1]) / d); s[k - 1] = u * u * (3 - 2 * u); } break;
        case PICK: k -= 2; s[k - 1] = s[k - 1] != 0 ? s[k] : s[k + 1]; break;
        default: {
          const float b = s[--k];
          float &a = s[k - 1];
          switch (c.op) {
            case ADD: a += b; break;
            case SUB: a -= b; break;
            case MUL: a *= b; break;
            case DIV: a = b == 0 ? 0 : a / b; break;
            case MOD: a = b == 0 ? 0 : a - b * floorf(a / b); break;
            case LT: a = a < b; break;
            case GT: a = a > b; break;
            case LE: a = a <= b; break;
            case GE: a = a >= b; break;
            case EQ: a = a == b; break;
            case NE: a = a != b; break;
            case AND: a = a != 0 && b != 0; break;
            case OR: a = a != 0 || b != 0; break;
            case POW: a = a > 0 ? powf(a, b) : 0; break;
            case MIN: a = a < b ? a : b; break;
            case MAX: a = a > b ? a : b; break;
            case STEP: a = b >= a; break;
            default: break;
          }
        }
      }
    }
  }

  Code code_[kOps];
  int ops_ = 0, frameEnd_ = 0, names_ = 0, depth_ = 0, nest_ = 0, i_ = 0, n_ = 0;
  char name_[kNames][12];
  float var_[OWN + kNames], m_[kLeds], was_[kLeds];
  bool good_ = false, hsv_ = false, inLed_ = true;
  char err_[120] = "";
  const char *p_ = nullptr, *start_ = nullptr, *fresh_ = nullptr;      // fresh_: what stands there is the first on its line
  const Music *a_ = nullptr;
};
}  // namespace lightcode
