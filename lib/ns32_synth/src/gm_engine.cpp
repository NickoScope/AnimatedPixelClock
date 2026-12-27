#include "gm_engine.h"
#include <cmath>
#include <cstdlib>
#include <cstring>

#ifdef __XTENSA__
#pragma GCC optimize("O3")                            // ESPHome собирает всё с -Os, а это самый горячий код узла
#endif

namespace ns32_synth {

enum Wave : uint8_t { SINE, TRI, SAW, SQR, PUL };       // PUL: импульс 25 %

struct Patch {
  Wave w1, w2; float mix2, ratio2, cents;   // второй осциллятор: доля, отношение частот, расстройка
  float fm, fmDecay;                        // индекс FM (osc2 модулирует osc1) и его спад, с
  float cut, track, envOct, envT, q;        // ФНЧ: Гц (0 = выкл), слежение за нотой, огибающая в октавах, спад
  float a, d, s, r;                         // громкость: атака, спад, уровень, отпускание (с)
  float vib, level;                         // вибрато (центы), уровень
};

//                 w1   w2   mix  ratio cents fm  fmD   cut   trk envO envT  q    a     d    s    r    vib  lvl
static const Patch kP[] = {
/* 0 piano    */ {TRI, SAW, .30f, 1,   3,   0,   0,   900,  .7f, 2.2f,.35f,.7f, .002f,1.6f,0,   .18f,0,  .95f},
/* 1 epiano   */ {SINE,SINE,0,    1,   2,   1.3f,.9f, 0,    0,   0,   0,   .7f, .002f,1.8f,0,   .25f,0,  .85f},
/* 2 clav     */ {PUL, SAW, .3f,  1,   4,   0,   0,   1200, .6f, 2.0f,.12f,1.6f,.001f,.8f, 0,   .06f,0,  .70f},
/* 3 bell     */ {SINE,SINE,0,    3.5f,0,   2.2f,1.2f,0,    0,   0,   0,   .7f, .001f,2.2f,0,   1.2f,0,  .60f},
/* 4 mallet   */ {SINE,SINE,.25f, 4,   0,   .8f, .08f,0,    0,   0,   0,   .7f, .001f,.55f,0,   .25f,0,  1.0f},
/* 5 organ    */ {SINE,SQR, .28f, 2,   3,   0,   0,   3500, .3f, 0,   0,   .7f, .006f,1,   1,   .05f,5,  .55f},
/* 6 accordion*/ {SQR, SAW, .5f,  1,   9,   0,   0,   2600, .3f, 0,   0,   .7f, .03f, 1,   1,   .07f,6,  .40f},
/* 7 nylon    */ {TRI, SAW, .25f, 1,   2,   0,   0,   800,  .7f, 2.0f,.18f,.8f, .001f,1.0f,0,   .12f,0,  1.0f},
/* 8 steel gtr*/ {SAW, PUL, .35f, 1,   4,   0,   0,   900,  .7f, 2.3f,.22f,.9f, .001f,1.2f,0,   .12f,0,  .70f},
/* 9 dist gtr */ {SAW, SQR, .5f,  1,   8,   0,   0,   2400, .3f, .8f, .5f, 1.2f,.003f,4,   .8f, .1f, 4,  .42f},
/*10 bass     */ {SAW, TRI, .5f,  1,   2,   0,   0,   260,  .5f, 2.2f,.2f, 1.1f,.002f,1.5f,.35f,.07f,0,  1.0f},
/*11 synbass  */ {SAW, SQR, .5f,  1,   7,   0,   0,   220,  .5f, 3.0f,.18f,2.6f,.002f,.8f, .5f, .06f,0,  .85f},
/*12 strings  */ {SAW, SAW, .5f,  1,   11,  0,   0,   2200, .4f, 0,   0,   .7f, .09f, 1,   .9f, .28f,6,  .45f},
/*13 pizz     */ {SAW, TRI, .5f,  1,   3,   0,   0,   700,  .6f, 2.0f,.09f,.8f, .001f,.28f,0,   .1f, 0,  1.0f},
/*14 choir    */ {TRI, SAW, .25f, 1,   10,  0,   0,   1300, .3f, 0,   0,   1.0f,.12f, 1,   .9f, .35f,10, .75f},
/*15 orch hit */ {SAW, SAW, .5f,  .5f, 12,  0,   0,   1500, .4f, 2.0f,.3f, .8f, .002f,.7f, 0,   .2f, 0,  .75f},
/*16 brass    */ {SAW, SAW, .45f, 1,   6,   0,   0,   700,  .6f, 1.8f,.6f, .9f, .035f,1.5f,.8f, .1f, 5,  .55f},
/*17 sax/reed */ {SQR, SAW, .5f,  1,   3,   0,   0,   1500, .5f, .6f, .4f, 1.1f,.03f, 1,   .85f,.09f,10, .48f},
/*18 clarinet */ {SQR, SINE,.2f,  1,   0,   0,   0,   1600, .5f, 0,   0,   .8f, .03f, 1,   .9f, .08f,6,  .55f},
/*19 flute    */ {SINE,TRI, .3f,  2,   2,   0,   0,   0,    0,   0,   0,   .7f, .045f,1,   .9f, .1f, 12, .80f},
/*20 sq lead  */ {SQR, SQR, .4f,  1,   6,   0,   0,   5000, .3f, 0,   0,   .7f, .004f,1,   .85f,.08f,4,  .42f},
/*21 saw lead */ {SAW, SAW, .5f,  1,   9,   0,   0,   3500, .4f, 1.0f,.4f, 1.2f,.004f,1,   .85f,.1f, 4,  .45f},
/*22 pad      */ {SAW, TRI, .5f,  1,   12,  0,   0,   1100, .3f, .8f, 2.5f,.9f, .35f, 2,   .85f,.9f, 5,  .60f},
/*23 glass pad*/ {SINE,SINE,.3f,  2,   6,   .9f, 3,   0,    0,   0,   0,   .7f, .15f, 3,   .6f, .9f, 6,  .75f},
/*24 plucked  */ {PUL, SAW, .4f,  1,   5,   0,   0,   1400, .6f, 2.0f,.1f, 1.3f,.001f,.6f, 0,   .15f,0,  .75f},
/*25 noise fx */ {TRI, SINE,.3f,  .5f, 30,  1.5f,2,   0,    0,   0,   0,   .7f, .2f,  2,   .5f, .8f, 40, .50f},
/*26 solo bow */ {SAW, SAW, .35f, 1,   4,   0,   0,   2400, .5f, .9f, .12f,.8f, .014f,.5f, .75f,.08f,9,  .90f},
/*27 sect bow */ {SAW, SAW, .5f,  1,   10,  0,   0,   1900, .45f,.9f, .12f,.7f, .018f,.5f, .75f,.08f,5,  .85f},
};
// Программа GM (0..127) -> патч
static const uint8_t kMap[128] = {
  0,0,0,0,1,1,2,2,  3,3,3,4,4,4,3,24, 5,5,5,5,5,6,6,6,  7,8,8,7,8,9,9,8,
  10,10,10,10,11,11,11,11, 26,26,26,27,27,13,7,4, 27,12,12,12,14,14,14,15,
  16,16,16,16,16,16,16,16, 17,17,17,17,17,17,17,18, 19,19,19,19,19,19,19,19,
  20,21,19,21,21,14,21,21, 23,22,22,14,23,22,22,22, 23,22,3,23,22,22,25,22,
  24,24,24,24,4,6,26,17, 3,3,24,4,4,4,4,25, 25,25,25,25,25,25,25,25};

// Ударные: тон (f0 -> f1 за время sweep) + шум (полоса hp..lp) с отдельными спадами
struct Drum { uint8_t key; float tone, f0, f1, sweep, tDec, noise, hp, lp, nDec, pan; uint8_t choke; };
static const Drum kD[] = {
  {35, 1.5f,130, 42,.045f,.28f, .10f,  500, 4000,.012f, 0,0}, {36, 1.5f,160, 48,.035f,.24f, .15f, 800, 6000,.010f, 0,0},
  {37, .5f, 900,800,.01f, .03f, .50f, 1500, 7000,.025f, .1f,0}, {38, .6f, 260,180,.03f, .10f, .85f, 900, 9000,.13f, 0,0},
  {39, 0,   1,  1,  1,    .01f, 1.0f, 900,  3500,.11f, -.1f,0}, {40, .5f, 300,210,.02f, .08f, .9f,1500,11000,.11f, 0,0},
  {41, 1.1f,120, 75,.08f, .30f, .08f, 400,  3000,.03f,-.35f,0}, {43, 1.1f,140, 90,.08f, .28f, .08f,400, 3000,.03f,-.2f,0},
  {45, 1.1f,170,110,.08f, .26f, .08f, 400,  3500,.03f,-.05f,0}, {47, 1.1f,205,135,.07f, .24f, .08f,400, 3500,.03f,.1f,0},
  {48, 1.0f,245,165,.07f, .22f, .08f, 400,  4000,.03f, .25f,0}, {50, 1.0f,290,200,.06f, .20f, .08f,400, 4000,.03f,.4f,0},
  {42, 0,   1,  1,  1,    .01f, .60f, 7000,16000,.035f, .2f,1}, {44, 0,  1,  1,  1,    .01f, .45f,6500,15000,.045f,.2f,1},
  {46, 0,   1,  1,  1,    .01f, .55f, 6500,16000,.30f,  .2f,1}, {49, .04f,520,500,.1f, .6f,  .70f,3500,14000,.90f,-.3f,0},
  {57, .04f,560,540,.1f,  .6f,  .70f, 3800,14000,.80f,  .3f,0}, {52, .04f,480,460,.1f, .6f,  .70f,2800,11000,.70f,-.2f,0},
  {51, .12f,900,890,.1f,  .35f, .32f, 6000,15000,.45f, -.25f,0},{59, .12f,850,840,.1f, .35f, .32f,5500,15000,.45f,.25f,0},
  {53, .35f,1300,1290,.1f,.5f,  .15f, 6000,14000,.2f,  -.2f,0}, {55, .03f,600,580,.1f, .3f,  .65f,5000,15000,.35f,.1f,0},
  {54, 0,   1,  1,  1,    .01f, .55f, 6000,15000,.09f,  .2f,0}, {56, .7f, 565,560,.02f,.12f, .08f,1000, 6000,.02f,.1f,0},
  {60, .9f, 420,390,.02f, .09f, .08f, 800,  5000,.01f,  .3f,0}, {61, .9f, 300,280,.02f,.12f, .08f,800, 5000,.01f,.3f,0},
  {62, .9f, 380,350,.02f, .06f, .10f, 800,  5000,.01f, -.3f,0}, {63, .9f, 360,330,.02f,.14f, .08f,800, 5000,.01f,-.3f,0},
  {64, .9f, 240,215,.02f, .18f, .08f, 800,  5000,.01f, -.3f,0}, {65, .8f, 480,440,.02f,.18f, .1f, 900, 6000,.02f,.2f,0},
  {66, .8f, 340,310,.02f, .20f, .1f,  900,  6000,.02f,  .2f,0}, {67, .6f, 1050,1045,.02f,.18f,.05f,1000,6000,.01f,-.3f,0},
  {68, .6f, 780,775,.02f, .20f, .05f, 1000, 6000,.01f, -.3f,0}, {69, 0,   1,  1,  1,   .01f, .5f, 5000,14000,.06f,-.2f,0},
  {70, 0,   1,  1,  1,    .01f, .5f,  5500,15000,.04f,  .3f,0}, {75, .7f, 2500,2480,.01f,.04f,.1f,2000,8000,.01f,.2f,0},
  {76, .7f, 1150,1140,.01f,.05f,.08f, 1000, 6000,.01f,  .2f,0}, {77, .7f, 850,840,.01f,.06f, .08f,1000,6000,.01f,.2f,0},
  {80, .4f, 3200,3200,1,  .05f, .05f, 4000,12000,.02f, -.2f,0}, {81, .4f, 3200,3200,1, .6f,  .05f,4000,12000,.05f,-.2f,0}};

// ---------- быстрые функции ----------
#define HOT static inline __attribute__((always_inline))
static float *sinTab;                          // 1025 чисел в PSRAM: 4 КБ внутренней памяти здесь дороже
HOT float sin01(float p) {                     // p в [0,1)
  float x = p * 1024.f; int i = (int)x; return sinTab[i] + (sinTab[i + 1] - sinTab[i]) * (x - i);
}
HOT float wrap1(float p) { p -= (float)(int)p; return p < 0 ? p + 1.f : p; }
HOT float blep(float p, float dt, float idt) { // сглаживание скачка (PolyBLEP)
  if (p < dt) { p *= idt; return p + p - p * p - 1.f; }
  if (p > 1.f - dt) { p = (p - 1.f) * idt; return p * p + p + p + 1.f; }
  return 0.f;
}

HOT float fastExp(float x) {                   // e^x для x <= 0, ошибка < 2e-5
  x *= 1.442695f; if (x < -40.f) return 0.f;
  const int k = (int)x - 1; const float r = x - k;       // r в (0..1]
  union { uint32_t u; float f; } p; p.u = (uint32_t)(k + 127) << 23;
  return p.f * (1.f + r * (.6931472f + r * (.2401395f + r * (.0558263f + r * (.0089892f + r * .0018978f)))));
}
HOT float fastExp2(float x) {                              // 2^x, |x| < 100
  int k = (int)x; if (x < k) k--; const float r = x - k;
  union { uint32_t u; float f; } p; p.u = (uint32_t)(k + 127) << 23;
  return p.f * (1.f + r * (.6931472f + r * (.2401395f + r * (.0558263f + r * (.0089892f + r * .0018978f)))));
}
HOT float fastTan(float x) {                   // x в [0..1,26], дробь Паде
  const float q = x * x; return x * (945.f - q * (105.f - q)) / (945.f - q * (420.f - 15.f * q));
}

// Вдали от скачка пила это прямая, а меандр постоянен: такие участки считаем без ветвлений.
HOT int runTo(float edge, float p, float idt, int left) {
  const int k = (int)((edge - p) * idt); return k < left ? k : left;
}
template<bool ADD> HOT void put(float& o, float v) { if (ADD) o += v; else o = v; }
template<bool ADD> static void oscT(Wave w, float* o, int n, float& phase, float dt, float g) {
  float p = phase; const float idt = 1.f / dt, hi = 1.f - dt; int i = 0;
  switch (w) {
    case SINE: for (; i < n; i++) { put<ADD>(o[i], sin01(p) * g); p += dt; if (p >= 1.f) p -= 1.f; } break;
    case TRI:  for (; i < n; i++) { put<ADD>(o[i], (4.f * fabsf(p - .5f) - 1.f) * g); p += dt; if (p >= 1.f) p -= 1.f; } break;
    case SAW: {
      const float g2 = 2.f * g;
      while (i < n) {
        if (p >= dt) for (int e = i + runTo(hi, p, idt, n - i); i < e; i++) { put<ADD>(o[i], p * g2 - g); p += dt; }
        if (i < n) { put<ADD>(o[i], (2.f * p - 1.f - blep(p, dt, idt)) * g); p += dt; if (p >= 1.f) p -= 1.f; i++; }
      }
      break;
    }
    default: {
      const float pw = w == SQR ? .5f : .25f, dc = 1.f - 2.f * pw, up = (1.f + dc) * g, dn = (dc - 1.f) * g;
      while (i < n) {
        if (p >= dt && p < pw - dt) for (int e = i + runTo(pw - dt, p, idt, n - i); i < e; i++) { put<ADD>(o[i], up); p += dt; }
        else if (p >= pw + dt) for (int e = i + runTo(hi, p, idt, n - i); i < e; i++) { put<ADD>(o[i], dn); p += dt; }
        if (i < n) {
          float q = p + 1.f - pw; if (q >= 1.f) q -= 1.f;
          put<ADD>(o[i], ((p < pw ? 1.f : -1.f) + blep(p, dt, idt) - blep(q, dt, idt) + dc) * g);
          p += dt; if (p >= 1.f) p -= 1.f;
          i++;
        }
      }
    }
  }
  phase = p;
}

// ---------- движок ----------
bool GmEngine::begin(float sr, int voices) {
  sr_ = sr; isr_ = 1.f / sr; nv_ = voices;
  if (!sinTab) sinTab = (float *)psram_calloc(1025 * sizeof(float));
  if (!sinTab) { nv_ = 0; return false; }
  for (int i = 0; i < 1025; i++) sinTab[i] = sinf(6.2831853f * i / 1024.f);
  mem_free(v_); v_ = (Voice*)internal_calloc(nv_ * sizeof(Voice));  // голоса: быстрая память, ~4,5 КБ
  if (!v_) { nv_ = 0; return false; }
  silence();
  return true;
}
GmEngine::~GmEngine() { mem_free(v_); }

static void setPan(uint8_t v, uint8_t& pan, float& l, float& r) { pan = v; l = sqrtf(1.f - v / 127.f); r = sqrtf(v / 127.f); }
void GmEngine::resetCh(Channel& c) {
  c.vol = 100; c.expr = 127; setPan(64, c.pan, c.panL, c.panR); c.mod = 0; c.rpnL = c.rpnM = 127; c.sus = false; c.bend = 0; c.range = 2;
}
void GmEngine::silence() {
  for (int i = 0; i < nv_; i++) v_[i].stage = OFF;
  for (auto& c : ch_) { resetCh(c); c.prog = 0; }
  active_ = 0;
}

GmEngine::Voice* GmEngine::alloc() {
  Voice* best = nullptr; float score = 1e9f;
  for (int i = 0; i < nv_; i++) {
    Voice& v = v_[i];
    if (v.stage == OFF) return &v;
    // крадём самый тихий; отпущенные раньше звучащих, старые раньше новых
    float s = v.out + (v.stage >= RELEASE ? 0.f : 1.f) - fminf((float)(clock_ - v.age) * 1e-6f, .5f);
    if (s < score) { score = s; best = &v; }
  }
  return best;
}
void GmEngine::shedVoice() {
  Voice* b = nullptr; int alive = 0;
  for (int i = 0; i < nv_; i++) {
    Voice& v = v_[i]; if (v.stage == OFF || v.stage == KILL) continue;
    alive++; if (!b || v.out + (v.stage >= RELEASE ? 0 : 1) < b->out + (b->stage >= RELEASE ? 0 : 1)) b = &v;
  }
  if (b && alive > 4) b->stage = KILL;
}

void GmEngine::noteOn(int ch, int key, int vel) {
  Channel& c = ch_[ch];
  float vg = vel / 127.f; vg *= vg;
  Voice* pv = alloc(); if (!pv) return;
  if (ch == 9) {
    const Drum* d = nullptr;
    for (auto& x : kD) if (x.key == key) d = &x;
    if (!d) return;
    if (d->choke) for (int i = 0; i < nv_; i++) if (v_[i].drum && v_[i].stage != OFF && v_[i].key >= 42 && v_[i].key <= 46 && !(v_[i].key & 1)) v_[i].stage = KILL;
  }
  Voice& v = *pv;
  memset((void*)&v, 0, sizeof v);
  v.ch = ch; v.key = key; v.age = clock_; v.held = true; v.stage = ATTACK;
  if (ch == 9) { drumOn(v, key, vg); return; }
  const Patch& p = kP[kMap[c.prog]];
  v.p = &p;
  v.base = 440.f * exp2f((key - 69) / 12.f);
  v.gain = vg * p.level * .50f;
  v.fenv = 1; v.fmenv = p.fm * (.4f + .6f * vel / 127.f);
  v.cut = p.cut * exp2f((key - 60) / 12.f * p.track) * (.6f + .6f * vel / 127.f);
  v.ph2 = .25f; v.out = v.gain;
}

void GmEngine::drumOn(Voice& v, int key, float vel) {
  const Drum* d = kD; for (auto& x : kD) if (x.key == key) d = &x;
  v.drum = true; v.gain = vel * .75f; v.stage = DECAY; v.out = v.gain;
  v.nTone = d->tone; v.nNoise = d->noise;
  v.toneK = d->tDec; v.noiseK = d->nDec; v.sweep = d->f0 - d->f1; v.base = d->f1; v.sweepK = d->sweep;
  v.nHP = 1.f - expf(-6.2832f * d->hp * isr_); v.nLP = 1.f - expf(-6.2832f * fminf(d->lp, sr_ * .45f) * isr_);
  v.fenv = d->pan;                                         // у ударных поле хранит панораму
}

void GmEngine::noteOff(int ch, int key) {
  if (ch == 9) return;
  for (int i = 0; i < nv_; i++) {
    Voice& v = v_[i];
    if (v.stage != OFF && v.stage < RELEASE && v.ch == ch && v.key == key && v.held) {
      v.held = false; if (!ch_[ch].sus) v.stage = RELEASE;
      return;                                              // одна клавиша = один голос
    }
  }
}

void GmEngine::midi(uint8_t st, uint8_t a, uint8_t b) {
  int ch = st & 15; Channel& c = ch_[ch];
  switch (st & 0xF0) {
    case 0x90: if (b) { noteOn(ch, a, b); break; }          // громкость 0 = выключение
               /* fall through */
    case 0x80: noteOff(ch, a); break;
    case 0xC0: c.prog = a & 127; break;
    case 0xE0: c.bend = ((a | b << 7) - 8192) / 8192.f; break;
    case 0xB0:
      switch (a) {
        case 1: c.mod = b; break;
        case 7: c.vol = b; break;
        case 10: setPan(b, c.pan, c.panL, c.panR); break;
        case 11: c.expr = b; break;
        case 64:
          c.sus = b >= 64;
          if (!c.sus) for (int i = 0; i < nv_; i++) if (v_[i].ch == ch && !v_[i].drum && !v_[i].held && v_[i].stage != OFF && v_[i].stage < RELEASE) v_[i].stage = RELEASE;
          break;
        case 100: c.rpnL = b; break;
        case 101: c.rpnM = b; break;
        case 6: if (!c.rpnL && !c.rpnM) c.range = b > 24 ? 24 : b; break;
        case 120: for (int i = 0; i < nv_; i++) if (v_[i].ch == ch && v_[i].stage != OFF) v_[i].stage = KILL; break;
        case 121: { uint8_t vol = c.vol, pan = c.pan; resetCh(c); c.vol = vol; setPan(pan, c.pan, c.panL, c.panR); break; }
        case 123: for (int i = 0; i < nv_; i++) if (v_[i].ch == ch && !v_[i].drum && v_[i].stage != OFF && v_[i].stage < RELEASE) { v_[i].held = false; v_[i].stage = RELEASE; } break;
      }
  }
}

void GmEngine::renderVoice(Voice& v, float* lr, int n) {
  float buf[32];
  const Channel& c = ch_[v.ch];
  const float dt = n * isr_, in = n == 32 ? .03125f : 1.f / n;   // деление на S3 стоит ~30 команд
  float cg = c.vol * c.expr * 6.200012e-5f; cg *= cg;
  float pan = c.pan / 127.f; float e0 = v.env, e1;

  if (v.drum) {
    pan += v.fenv * .4f; pan = pan < 0 ? 0 : pan > 1 ? 1 : pan;
    float tn = v.nTone * fastExp(-dt / v.toneK), nn = v.nNoise * fastExp(-dt / v.noiseK);
    float f = (v.base + v.sweep) * isr_; v.sweep *= fastExp(-dt / v.sweepK);
    float g = v.nTone, dg = (tn - v.nTone) * in, h = v.nNoise, dh = (nn - v.nNoise) * in, p = v.ph1, s1 = v.ic1, s2 = v.ic2;
    const float lp = v.nLP, hp = v.nHP; uint32_t rn = rng_;
    for (int i = 0; i < n; i++) {
      rn ^= rn << 13; rn ^= rn >> 17; rn ^= rn << 5;
      const float w = (float)(int32_t)rn * 4.6566e-10f;
      s1 += lp * (w - s1); s2 += hp * (s1 - s2);
      buf[i] = sin01(p) * g + (s1 - s2) * h;
      g += dg; h += dh; p += f; if (p >= 1.f) p -= 1.f;
    }
    v.ph1 = p; v.ic1 = s1; v.ic2 = s2; rng_ = rn; v.nTone = tn; v.nNoise = nn;
    e0 = 1; e1 = v.stage == KILL ? 0 : 1; v.env = 1;
    v.out = v.gain * (tn + nn);
    if (v.stage == KILL || tn + nn < 5e-4f) v.stage = OFF;
  } else {
    const Patch& p = *v.p;
    v.t += dt;
    switch (v.stage) {                                      // огибающая громкости
      case ATTACK: e1 = e0 + dt / p.a; if (e1 >= 1.f) { e1 = 1.f; v.stage = DECAY; } break;
      case DECAY:  e1 = p.s + (e0 - p.s) * fastExp(-dt / (p.d * .6f)); break;
      case RELEASE: e1 = e0 * fastExp(-dt / (p.r * .4f)); break;
      default: e1 = 0;
    }
    float vibAmt = c.mod / 127.f * 40.f + (v.t > .35f ? p.vib : 0);
    float cents = c.bend * c.range * 100.f;
    if (vibAmt > 0) { v.lfo = wrap1(v.lfo + 5.2f * dt); cents += vibAmt * sin01(v.lfo); }
    float f = v.base * (cents != 0 ? fastExp2(cents * 8.333333e-4f) : 1.f) * isr_;
    if (f > .45f) f = .45f;
    float f2 = f * p.ratio2; if (p.cents != 0) f2 *= 1.f + p.cents * 5.7779e-4f;
    if (f2 > .45f) f2 = .45f;
    if (p.fm > 0) {
      float m0 = v.fmenv, m1 = m0 * fastExp(-dt / p.fmDecay), dm = (m1 - m0) * in; v.fmenv = m1;
      // индекс модуляции уменьшаем у высоких нот, чтобы боковые полосы не заворачивались
      float lim = f2 > .01f ? (.45f - f) / f2 : 100.f; if (lim < 0) lim = 0;
      if (m0 > lim) { m0 = lim; dm = 0; }
      float a = v.ph1, b = v.ph2;
      for (int i = 0; i < n; i++) {
        buf[i] = sin01(wrap1(a + 1.f + sin01(b) * m0 * .15915f));
        m0 += dm; a += f; if (a >= 1.f) a -= 1.f; b += f2; if (b >= 1.f) b -= 1.f;
      }
      v.ph1 = a; v.ph2 = b;
    } else {
      oscT<false>(p.w1, buf, n, v.ph1, f, 1.f - p.mix2);
      if (p.mix2 > 0) oscT<true>(p.w2, buf, n, v.ph2, f2, p.mix2);
    }
    if (p.cut > 0) {                                        // ФНЧ 12 дБ/окт (SVF, трапецеидальный)
      float fc = v.cut * fastExp2(v.fenv * p.envOct) * isr_; if (fc > .40f) fc = .40f;
      if (p.envT > 0) v.fenv *= fastExp(-dt / p.envT);
      float g = fastTan(3.14159f * fc), k = 1.f / p.q, a1 = 1.f / (1.f + g * (g + k)), a2 = g * a1, a3 = g * a2;
      float s1 = v.ic1, s2 = v.ic2;
      for (int i = 0; i < n; i++) {
        float v3 = buf[i] - s2, v1 = a1 * s1 + a2 * v3, v2 = s2 + a2 * s1 + a3 * v3;
        s1 = 2.f * v1 - s1; s2 = 2.f * v2 - s2; buf[i] = v2;
      }
      v.ic1 = s1; v.ic2 = s2;
    }
    v.env = e1; v.out = v.gain * e1 * cg;
    if (v.stage == KILL || (v.stage >= DECAY && e1 < 2e-4f)) v.stage = OFF;
  }
  // сглаженные громкость и панорама
  const float g = v.gain * cg, L = g * (v.drum ? sqrtf(1.f - pan) : c.panL), R = g * (v.drum ? sqrtf(pan) : c.panR);
  if (v.age == clock_) { v.panL = L; v.panR = R; }
  float l = v.panL * e0, r = v.panR * e0, dl = (L * e1 - l) * in, dr = (R * e1 - r) * in;
  for (int i = 0; i < n; i++) { l += dl; r += dr; lr[2 * i] += buf[i] * l; lr[2 * i + 1] += buf[i] * r; }
  v.panL = L; v.panR = R;
}

void GmEngine::render(float* lr, int n) {
  int act = 0;
  for (int o = 0; o < n; o += 32) {
    int k = n - o < 32 ? n - o : 32; act = 0;
    for (int i = 0; i < nv_; i++) if (v_[i].stage != OFF) { renderVoice(v_[i], lr + 2 * o, k); act++; }
    clock_ += k;
  }
  active_ = act;
}
}  // namespace ns32_synth
