#include "mml.h"
#include "smf.h"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace ns32_synth {

namespace {
constexpr uint32_t PPQ = 480, WHOLE = PPQ * 4;
constexpr size_t MAX_EVENTS = 20000;

struct Chan { uint32_t t = 0; int oct = 4, len = 8, dots = 0, vel = 100, gate = 90, tr = 0, human = 0, swing = 50; bool accent = false; };

int semitone(char c) { switch (c) { case 'c': return 0; case 'd': return 2; case 'e': return 4; case 'f': return 5; case 'g': return 7; case 'a': return 9; case 'b': return 11; } return -1; }
int drumKey(char c) {
  switch (c) { case 'k': return 36; case 's': return 38; case 'x': return 39; case 'h': return 42; case 'i': return 46;
    case 'w': return 41; case 'm': return 45; case 'u': return 50; case 'c': return 49; case 'y': return 51; case 'j': return 37; }
  return -1;
}

class Mml {
 public:
  Mml(const char* s, std::string& e) : s_(s), p_(s), err_(e) {}
  bool run() {
    struct Loop { const char* at; int left; int ch; };
    std::vector<Loop> loops;
    for (;;) {
      ws();
      char c = *p_;
      if (!c) break;
      Chan& k = ch_[cn_];
      if (cn_ == 9 && drumKey(c) >= 0) { p_++; int key = drumKey(c); if (!note(&key, 1)) return false; continue; }
      if (semitone(c) >= 0 && cn_ != 9) { int key; if (!pitch(key) || !note(&key, 1)) return false; continue; }
      p_++;
      int v;
      switch (c) {
        case '#': if (!num(v, 1, 16)) return false; cn_ = v - 1; break;
        case '@': if (!num(v, 1, 128)) return false; add(k.t, 0xC0 | cn_, v - 1, 0); break;
        case 't': if (!num(v, 10, 600)) return false; ev_.push_back({k.t, 0, 0, 0, 60000000u / v}); break;
        case 'o': if (!num(v, 0, 9)) return false; k.oct = v; break;
        case '>': if (++k.oct > 9) return fail("octave too high"); break;
        case '<': if (--k.oct < 0) return fail("octave too low"); break;
        case 'l': if (!num(v, 1, 192)) return false; k.len = v; k.dots = 0; while (*p_ == '.') { p_++; k.dots++; } break;
        case 'v': if (!num(v, 1, 127)) return false; k.vel = v; break;
        case 'q': if (!num(v, 1, 100)) return false; k.gate = v; break;
        case 'p': if (!num(v, 0, 127)) return false; add(k.t, 0xB0 | cn_, 10, v); break;
        case 'z': if (!num(v, 0, 127)) return false; add(k.t, 0xB0 | cn_, 7, v); break;
        case 'e': return fail("unexpected 'e'");
        case 'k': { int sg = 1; if (*p_ == '-') { sg = -1; p_++; } else if (*p_ == '+') p_++; if (!num(v, 0, 48)) return false; k.tr = sg * v; break; }
        case 'r': { uint32_t d; if (!dur(d)) return false; k.t += d; break; }
        case 'n': { if (!num(v, 0, 127)) return false; if (*p_ == ',') p_++; if (!note(&v, 1)) return false; break; }
        case '{': {
          int keys[10], n = 0, save = k.oct;
          for (;;) {
            ws();
            if (*p_ == '}') { p_++; break; }
            if (!*p_) return fail("missing }");
            if (*p_ == '>') { p_++; k.oct++; continue; }
            if (*p_ == '<') { p_++; k.oct--; continue; }
            if (n == 10) return fail("more than 10 notes in a chord");
            if (*p_ == 'n') { p_++; if (!num(keys[n], 0, 127)) return false; }
            else if (cn_ == 9 && drumKey(*p_) >= 0) keys[n] = drumKey(*p_++);
            else if (cn_ != 9 && semitone(*p_) >= 0) { if (!pitch(keys[n])) return false; }
            else return fail("bad note in chord");
            n++;
          }
          k.oct = save;
          if (!n) return fail("empty chord");
          if (!note(keys, n)) return false;
          break;
        }
        case '[': if (loops.size() >= 8) return fail("loops nested too deep"); loops.push_back({p_, -1, cn_}); break;
        case ']': {
          if (loops.empty()) return fail("] without [");
          int n = 2; if (isdigit((unsigned char)*p_) && !num(n, 1, 999)) return false;
          Loop& l = loops.back();
          if (l.left < 0) l.left = n;
          if (--l.left > 0) p_ = l.at; else loops.pop_back();
          break;
        }
        case '|': break;
        // Заглавные буквы: выразительность. M вибрато, X экспрессия, S педаль, G скольжение, R реверберация, B яркость,
        // H живость, W свинг, ! акцент следующей ноты.
        case 'M': if (!ramp(1, 127)) return false; break;
        case 'X': if (!ramp(11, 127)) return false; break;
        case 'B': if (!ramp(74, 127)) return false; break;
        case 'R': if (!num(v, 0, 127)) return false; add(k.t, 0xB0 | cn_, 91, v); break;
        case 'S': if (!num(v, 0, 1)) return false; add(k.t, 0xB0 | cn_, 64, v ? 127 : 0); break;
        case 'G': if (!num(v, 0, 127)) return false; add(k.t, 0xB0 | cn_, 5, v); add(k.t, 0xB0 | cn_, 65, v ? 127 : 0); break;
        case 'H': if (!num(v, 0, 100)) return false; k.human = v; break;
        case 'W': if (!num(v, 50, 75)) return false; k.swing = v; break;
        case '!': k.accent = true; break;
        default: { char m[32]; snprintf(m, sizeof m, "unknown command '%c'", c >= 32 && c < 127 ? c : '?'); return fail(m); }
      }
      if (ev_.size() > MAX_EVENTS) return fail("composition too long");
      if (++steps_ > 400000) return fail("composition too long");
    }
    if (!loops.empty()) return fail("missing ]");
    if (ev_.empty()) return fail("no notes");
    return true;
  }
  PsVec<uint8_t> smf() {
    // при равном времени: темп, выключения нот, контроллеры, включения
    auto rank = [](const MidiEvent& e) { return e.tempoUs ? 0 : (e.st & 0xF0) == 0x80 ? 1 : (e.st & 0xF0) == 0x90 ? 3 : 2; };
    std::stable_sort(ev_.begin(), ev_.end(), [&](const MidiEvent& a, const MidiEvent& b) { return a.tick != b.tick ? a.tick < b.tick : rank(a) < rank(b); });
    return smfWrite(ev_, PPQ);
  }
 private:
  bool fail(const char* m) {
    int line = 1; for (const char* q = s_; q < p_; q++) line += *q == '\n';
    err_ = "line " + std::to_string(line) + ": " + m; return false;
  }
  void ws() {
    for (;;) {
      while (*p_ && isspace((unsigned char)*p_)) p_++;
      if (p_[0] == '/' && p_[1] == '/') { while (*p_ && *p_ != '\n') p_++; } else return;
    }
  }
  bool num(int& v, int lo, int hi) {
    if (!isdigit((unsigned char)*p_)) return fail("number expected");
    long x = 0; while (isdigit((unsigned char)*p_)) { x = x * 10 + (*p_++ - '0'); if (x > 100000) x = 100000; }
    if (x < lo || x > hi) { char m[48]; snprintf(m, sizeof m, "number must be %d..%d", lo, hi); return fail(m); }
    v = (int)x; return true;
  }
  bool pitch(int& key) {
    int s = semitone(*p_++);
    while (*p_ == '+' || *p_ == '#' || *p_ == '-') s += *p_++ == '-' ? -1 : 1;
    key = (ch_[cn_].oct + 1) * 12 + s + ch_[cn_].tr;            // o4 c = 60
    if (key < 0 || key > 127) return fail("note out of range");
    return true;
  }
  bool one(uint32_t& d) {
    Chan& k = ch_[cn_]; int l = k.len, dots = k.dots;
    if (isdigit((unsigned char)*p_)) { if (!num(l, 1, 192)) return false; dots = 0; }
    while (*p_ == '.') { p_++; dots++; }
    d = WHOLE / l; for (uint32_t h = d / 2; dots-- > 0 && h; h /= 2) d += h;
    return true;
  }
  bool dur(uint32_t& d) {
    if (!one(d)) return false;
    while (*p_ == '&' || *p_ == '^') { p_++; uint32_t x; if (!one(x)) return false; d += x; }
    return true;
  }
  // X90 сразу; X40>110:1 от 40 к 110 за целую ноту, пока ноты идут дальше: шаг 1/32.
  bool ramp(int cc, int hi) {
    int a, b; if (!num(a, 0, hi)) return false;
    Chan& k = ch_[cn_];
    if (*p_ != '>') { add(k.t, 0xB0 | cn_, cc, a); return true; }
    p_++; if (!num(b, 0, hi)) return false;
    if (*p_ != ':') return fail("a ramp is X40>110:1, with its length");
    p_++; uint32_t d; if (!isdigit((unsigned char)*p_) || !dur(d)) return fail("a ramp is X40>110:1, with its length");
    const int n = std::max<int>(1, d / (WHOLE / 32));
    for (int i = 0, was = -1; i <= n; i++) { const int v = a + (b - a) * i / n; if (v != was) add(k.t + (uint32_t)((uint64_t)d * i / n), 0xB0 | cn_, cc, was = v); }
    return ev_.size() <= MAX_EVENTS || fail("composition too long");
  }
  int chance(int most) { rnd_ ^= rnd_ << 13; rnd_ ^= rnd_ >> 17; rnd_ ^= rnd_ << 5; return most ? (int)(rnd_ % (2 * most + 1)) - most : 0; }
  void add(uint32_t t, int st, int a, int b) { ev_.push_back({t, (uint8_t)st, (uint8_t)a, (uint8_t)b, 0}); }
  bool note(const int* key, int n) {
    uint32_t d; if (!dur(d)) return false;
    Chan& k = ch_[cn_];
    uint32_t g = std::max<uint32_t>(1, d * k.gate / 100);
    // Свинг задерживает вторую восьмую доли; живость сдвигает ноту и её силу. Конец ноты не выходит за её место:
    // длина партии остаётся той, что написана.
    const uint32_t late = k.swing > 50 && k.t % PPQ == PPQ / 2 ? (k.swing - 50) * PPQ / 100 : 0;
    for (int i = 0; i < n; i++) {
      const int32_t at = (int32_t)(k.t + late) + chance(k.human * 14 / 100), start = at < 0 ? 0 : at;
      const int vel = std::min(127, std::max(1, k.vel + (k.accent ? 22 : 0) + chance(k.human * 12 / 100)));
      add(start, 0x90 | cn_, key[i], vel);
      add(std::max<uint32_t>(start + 1, std::min<uint32_t>(start + g, k.t + d)), 0x80 | cn_, key[i], 0);
    }
    k.accent = false;
    k.t += d;
    if (ev_.size() > MAX_EVENTS) return fail("composition too long");
    return true;
  }
  const char *s_, *p_; std::string& err_;
  Chan ch_[16]; int cn_ = 0; uint32_t steps_ = 0, rnd_ = 0x9E3779B9;      // одно и то же каждый раз
  PsVec<MidiEvent> ev_;
};
}  // namespace

PsVec<uint8_t> mmlToSmf(const char* text, std::string& err) {
  err.clear(); Mml m(text, err);
  return m.run() ? m.smf() : PsVec<uint8_t>();
}

// Имя:d=4,o=5,b=125:8e6,8d6,...
PsVec<uint8_t> rtttlToSmf(const char* t, std::string& err) {
  err.clear();
  const char* a = strchr(t, ':'); const char* b = a ? strchr(a + 1, ':') : nullptr;
  if (!b) { err = "RTTTL: two ':' expected"; return {}; }
  int d = 4, o = 6, bpm = 63;
  for (const char* p = a + 1; p < b; p++) {
    if (p[1] == '=' && isalpha((unsigned char)*p)) { int v = atoi(p + 2); if (*p == 'd') d = v; if (*p == 'o') o = v; if (*p == 'b') bpm = v; p++; }
  }
  if (d < 1 || d > 64 || o < 0 || o > 9 || bpm < 10 || bpm > 900) { err = "RTTTL: bad defaults"; return {}; }
  PsVec<MidiEvent> ev = {{0, 0, 0, 0, 60000000u / bpm}, {0, 0xC0, 80, 0, 0}};
  uint32_t tick = 0; int n = 0;
  for (const char* p = b + 1; *p;) {
    while (*p == ',' || isspace((unsigned char)*p)) p++;
    if (!*p) break;
    n++;
    int len = d; if (isdigit((unsigned char)*p)) len = strtol(p, (char**)&p, 10);
    char c = tolower((unsigned char)*p); if (c == 'h') c = 'b';
    int s = semitone(c);
    if ((s < 0 && c != 'p') || len < 1 || len > 64 || n > 20000) { err = "RTTTL: bad note #" + std::to_string(n); return {}; }
    p++;
    if (*p == '#') { s++; p++; }
    bool dot = false; if (*p == '.') { dot = true; p++; }
    int oct = o; if (isdigit((unsigned char)*p)) oct = *p++ - '0';
    if (*p == '.') { dot = true; p++; }
    uint32_t du = WHOLE / len; if (dot) du += du / 2;
    int key = (oct + 1) * 12 + s;
    if (c != 'p' && key < 128) { ev.push_back({tick, 0x90, (uint8_t)key, 100, 0}); ev.push_back({tick + du * 9 / 10, 0x80, (uint8_t)key, 0, 0}); }
    tick += du;
  }
  if (!n) { err = "RTTTL: no notes"; return {}; }
  return smfWrite(ev, PPQ);
}

PsVec<uint8_t> textToSmf(const char* t, std::string& err) {
  const char* a = strchr(t, ':'); const char* b = a ? strchr(a + 1, ':') : nullptr;
  bool r = b && (strstr(a, "d=") || strstr(a, "b=") || strstr(a, "o="));
  return r ? rtttlToSmf(t, err) : mmlToSmf(t, err);
}
}  // namespace ns32_synth
