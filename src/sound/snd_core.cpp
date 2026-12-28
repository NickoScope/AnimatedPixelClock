#include "snd_core.h"
#if defined(SOUND_ENABLED) || !defined(ARDUINO)
#ifdef __XTENSA__
#pragma GCC optimize("O3")                 // the firmware is built for size; this runs 48000 times a second
#endif
#include <math.h>
#include <string.h>
#include <new>

using ns32_synth::SmfPlayer;

bool SndCore::begin(int voices) {
  if (!engine_.begin(RATE, voices)) return false;
  fx_.begin(RATE);                                    // without its memory: no reverb, the rest works
  fx_.setReverb(.22f);
  return true;
}
SndCore::~SndCore() { delete song_; delete jingle_; }

void SndCore::volume(int p) {
  p = p < 0 ? 0 : p > 100 ? 100 : p;
  vol_ = p ? powf(10.f, (p - 100) * (30.f / 100) / 20) : 0;   // 30 dB over the whole range: 45 left the real speaker at a whisper below the middle
}

void SndCore::streamStop() {
  stream.close();
  on_ = filling_ = last_ = done_ = hold_ = false;
  fade_ = 0;
  ring_ = nullptr;
}

static SmfPlayer *loadMid(uint8_t *mid, size_t len, const char **why) {
  SmfPlayer *p = new (std::nothrow) SmfPlayer();
  if (!p) { ns32_synth::mem_free(mid); *why = "no memory"; return nullptr; }
  if (p->load(mid, len, SndCore::RATE, true)) return p;
  static char err[64];
  strncpy(err, p->error(), sizeof err - 1);
  *why = err;
  delete p;
  return nullptr;
}

bool SndCore::song(uint8_t *mid, size_t len, bool loop, const char **why) {
  SmfPlayer *p = loadMid(mid, len, why);
  if (!p) return false;
  delete song_;
  song_ = p; loop_ = loop; songHold_ = false; waiting_ = jingle_ != nullptr;
  if (!jingle_) engine_.silence();
  return true;
}
void SndCore::songStop() {
  if (!song_) return;
  delete song_;
  song_ = nullptr; waiting_ = false;
  if (!jingle_) for (int c = 0; c < 16; c++) engine_.midi(0xB0 | c, 123, 0);   // the notes are let go, not cut
}
bool SndCore::jingle(uint8_t *mid, size_t len, const char **why) {
  SmfPlayer *p = loadMid(mid, len, why);
  if (!p) return false;
  delete jingle_;
  jingle_ = p;
  if (song_) waiting_ = true;
  engine_.silence();
  return true;
}
bool SndCore::chime(const chimes::Strike *s, int n, uint32_t delayMs) {
  if (!bells_) {
    void *p = ns32_synth::psram_calloc(sizeof(chimes::Bells)), *q = ns32_synth::psram_calloc(BLOWS * sizeof(chimes::Strike));
    if (!p || !q) { ns32_synth::mem_free(p); ns32_synth::mem_free(q); return false; }
    bells_ = new (p) chimes::Bells(); blow0_ = (chimes::Strike *)q;
  }
  if (n > BLOWS) n = BLOWS;
  bells_->stop(); bellsOut_ = 0;
  memcpy(blow0_, s, n * sizeof *s);
  blows_ = n; blow_ = 0; blowAt_ = -(int64_t)delayMs * (RATE / 1000);
  return true;
}
void SndCore::stopSignals() {
  if (chimeOn()) { blow_ = blows_; bellsOut_ = RATE; }              // a hand on the bell
  for (int i = 0; i < TONES; i++) if (tone_[i].on && tone_[i].ek > .995f) tone_[i].ek = .995f;   // out in a few ms
  if (!jingle_) return;
  delete jingle_;
  jingle_ = nullptr;
  for (int c = 0; c < 16; c++) engine_.midi(0xB0 | c, 123, 0);
  tail_ = RATE / 4;
}

void SndCore::tone(const SndTone &t) {
  int k = 0;
  float least = 1e9f;
  for (int i = 0; i < TONES; i++) {
    const float e = tone_[i].on ? tone_[i].env * tone_[i].vol : -1;
    if (e < least) { least = e; k = i; }
  }
  Tone &v = tone_[k];
  const float len = !(t.seconds > .01f) ? .01f : t.seconds > 20 ? 20 : t.seconds;
  const float a = !(t.f0 > 20) ? 20 : t.f0 > 16000 ? 16000 : t.f0, b = !(t.f1 > 20) ? a : t.f1 > 16000 ? 16000 : t.f1;
  const float pan = !(t.pan == t.pan) ? 0 : t.pan < -1 ? -1 : t.pan > 1 ? 1 : t.pan;
  v.wave = t.wave; v.on = true; v.ph = 0; v.lp = 0; v.up = 0;
  v.f = a / RATE; v.fk = powf(b / a, 1 / (len * RATE));
  v.env = 1; v.ek = powf(.001f, 1 / (len * RATE));    // 60 dB down at the end
  v.vol = !(t.vol > 0) ? 0 : t.vol > 1 ? 1 : t.vol;
  v.l = sqrtf((1 - pan) * .5f); v.r = sqrtf((1 + pan) * .5f);
}

void SndCore::note(int program, int key, int velocity, float seconds, float pan) {
  Live *v = &live_[0];
  for (Live &x : live_) { if (!x.on) { v = &x; break; } if (x.left < v->left) v = &x; }
  if (v->on) engine_.midi(0x80 | v->ch, v->key, 0);
  v->ch = program ? (uint8_t)(10 + liveCh_++ % 6) : 9;
  v->key = (uint8_t)key; v->on = 1; v->left = (int)(seconds * RATE);
  if (program) {
    engine_.midi(0xC0 | v->ch, (uint8_t)(program - 1), 0);
    engine_.midi(0xB0 | v->ch, 7, 110);
    engine_.midi(0xB0 | v->ch, 10, (uint8_t)(64 + pan * 63));
  }
  engine_.midi(0x90 | v->ch, v->key, (uint8_t)velocity);
}
void SndCore::liveTick(int n) {
  for (Live &x : live_) if (x.on && (x.left -= n) <= 0) { engine_.midi(0x80 | x.ch, x.key, 0); x.on = 0; }
}

void SndCore::tones(float *mix, int n) {
  tones_ = 0;
  for (int k = 0; k < TONES; k++) {
    Tone &v = tone_[k];
    if (!v.on) continue;
    tones_++;
    for (int i = 0; i < n; i++) {
      float s;
      if (v.wave == SND_NOISE) {
        rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5;
        const float c = v.f * 6.2f > 1 ? 1 : v.f * 6.2f;
        v.lp += ((int32_t)rng_ * (1.f / 2147483648.f) - v.lp) * c;
        s = v.lp;
      } else {
        const float p = v.ph;
        const float tri = p < .5f ? 4 * p - 1 : 3 - 4 * p;
        if (v.wave == SND_TRIANGLE) s = tri;
        else if (v.wave == SND_SQUARE) s = tri * 8 > 1 ? .6f : tri * 8 < -1 ? -.6f : tri * 4.8f;   // its edges leaned: less whistle
        else s = tri * (1.5f - .5f * tri * tri);      // a sine near enough: 1 % third harmonic
        v.ph += v.f; if (v.ph >= 1) v.ph -= 1;
      }
      v.f *= v.fk; v.env *= v.ek;
      if (v.up < 1) v.up += 1 / (.002f * RATE);
      s *= v.env * v.vol * (v.up < 1 ? v.up : 1) * .7f;
      mix[2 * i] += s * v.l; mix[2 * i + 1] += s * v.r;
    }
    if (v.env < .0012f) v.on = false;
  }
}

bool SndCore::feed(SmfPlayer *p, ns32_synth::GmEngine &e, float *mix, int n) {
  for (int i = 0; i < n;) {
    p->fire(e);
    const int k = p->framesToNext(n - i);
    e.render(mix + 2 * i, k, room_ + i);
    p->advance(k);
    i += k;
  }
  return !p->finished();
}

void SndCore::synth(float *mix, int n) {
  liveTick(n);
  if (jingle_) {
    if (!feed(jingle_, engine_, mix, n)) {
      delete jingle_;
      jingle_ = nullptr;
      for (int c = 0; c < 16; c++) engine_.midi(0xB0 | c, 123, 0);
      tail_ = RATE;                                   // its last note rings on for a second at most
    }
    return;
  }
  if (waiting_) {                                     // the song comes back where it stopped
    engine_.render(mix, n, room_);
    tail_ -= n;
    if (tail_ > 0 && engine_.activeVoices()) return;
    waiting_ = false;
    engine_.silence();
    song_->seek(song_->position(), engine_);
    return;
  }
  if (song_ && !songHold_) {
    if (!feed(song_, engine_, mix, n)) {
      if (loop_ && song_->duration() > .5f) song_->rewind();
      else songStop();
    }
    return;
  }
  if (tail_ > 0) tail_ -= n;
  if (engine_.activeVoices()) engine_.render(mix, n, room_);
}

// What a studio does last. A compressor: over -17 dB every 1.8 dB become one, 8 ms in and 180 ms out, and all of it 4 dB up: quiet
// notes come forward, loud ones do not jump out. And the bass: the loudspeaker gives nothing under 120 Hz, but an ear that
// hears 160, 240 and 320 Hz hears a note of 80. So what lies under 150 Hz is bent, which makes those, and only they are added.
void SndCore::master(int n) {
  static const float kLo = 1 - expf(-6.2832f * 150 / (RATE / 4)), kUp = 1 - expf(-6.2832f * 700 / (RATE / 4)), kDc = 1 - expf(-6.2832f * 140 / (RATE / 4)), kAir = 1 - expf(-6.2832f * 1800 / RATE);
  static const float kIn = 1 - expf(-BLOCK / (.008f * RATE)), kOut = 1 - expf(-BLOCK / (.18f * RATE));
  float top = 0;
  for (int i = 0; i < 2 * n; i++) top = fmaxf(top, fabsf(syn_[i]));
  level_ += (top - level_) * (top > level_ ? kIn : kOut);
  const float want = level_ > .14f ? powf(level_ * (1 / .14f), -.45f) : 1, dg = (want - cg_) / n * 1.6f;
  float g = cg_ * 1.6f, a0 = air_[0], a1 = air_[1]; cg_ = want;
  for (int i = 0; i < n; i++) {
    g += dg;
    const float l = syn_[2 * i] * g, r = syn_[2 * i + 1] * g;
    a0 += (l - a0) * kAir; a1 += (r - a1) * kAir;                      // 3 dB more from 1.8 kHz up: closer, words of a melody
    syn_[2 * i] = 1.45f * l - .45f * a0; syn_[2 * i + 1] = 1.45f * r - .45f * a1;
  }
  air_[0] = a0; air_[1] = a1;
  for (int i = 0; i + 4 <= n; i += 4) {                                // all under 700 Hz: a quarter of the rate is plenty
    const float *p = syn_ + 2 * i, was = up_[1];
    lo_[0] += ((p[0] + p[1] + p[2] + p[3] + p[4] + p[5] + p[6] + p[7]) * .125f - lo_[0]) * kLo; lo_[1] += (lo_[0] - lo_[1]) * kLo;
    const float a = fabsf(lo_[1]); low_ += (a - low_) * (a > low_ ? .08f : .0016f);      // by its own strength, so soft and loud bass are bent alike
    const float x = lo_[1] / (low_ + 1e-4f), y = (.8f * fabsf(x) + (x > .6f ? .6f : x < -.6f ? -.6f : x)) * low_;      // even ones, and odd
    dc_ += (y - dc_) * kDc;
    up_[0] += (y - dc_ - up_[0]) * kUp; up_[1] += (up_[0] - up_[1]) * kUp;
    const float d = (up_[1] - was) * .3f; float b = was * 1.2f;
    for (int k = 0; k < 4; k++) bass_[i + k] = b += d;
  }
}

// Speech: brought to one loudness by its own peaks, whatever the service sends.
void SndCore::speech(float *mix, int n) {
  if (!von_) return;
  if (vfill_ && (vring_->used() >= 12000 || vlast_)) vfill_ = false;
  int got = 0;
  if (!vfill_) {
    got = voice.pull(mix, n, vlast_);
    if (got < n) {
      if (vlast_ || voice.bad()) { if ((vtail_ += n) > RATE / 3) { voiceStop(); return; } }   // the music waits a moment before it returns
      else vfill_ = true;
    }
  }
  for (int i = 0; i < got; i++) {
    const float a = fabsf(mix[2 * i]);
    if (a > vpeak_) vpeak_ += (a - vpeak_) * .02f; else vpeak_ += (.03f - vpeak_) * 4e-6f;
    const float g = .75f / vpeak_;
    mix[2 * i] *= g; mix[2 * i + 1] *= g;
  }
}

void SndCore::render(int16_t *speaker, int16_t *tap, int n) {
  if (n > BLOCK) n = BLOCK;
  memset(mix_, 0, sizeof mix_);
  memset(syn_, 0, sizeof syn_);
  memset(say_, 0, sizeof say_);
  memset(room_, 0, sizeof room_);
  memset(bass_, 0, sizeof bass_);
  // ---- the stream ----
  if (on_ && !hold_) {
    if (filling_ && (ring_->used() >= enough_ || last_)) filling_ = false;
    int got = 0;
    if (!filling_) {
      got = stream.pull(mix_, n, last_);
      if (got < n) {
        if (last_ || stream.bad()) done_ = true;
        else { filling_ = true; gaps_++; }
      }
    }
    for (int i = 0; i < got; i++) {
      if (fade_ < 1) fade_ += 1.f / (RATE / 50);      // 20 ms in, so nothing clicks
      const float g = streamGain_ * (fade_ < 1 ? fade_ : 1);
      ends_[0] = mix_[2 * i] *= g; ends_[1] = mix_[2 * i + 1] *= g;
    }
    if (got < n) fade_ = 0;
    for (int i = got; i < n; i++) for (int c = 0; c < 2; c++) mix_[2 * i + c] = ends_[c] *= .99f;   // the wave's end let down softly
  } else {
    fade_ = 0;
    for (int i = 0; i < n; i++) for (int c = 0; c < 2; c++) mix_[2 * i + c] = ends_[c] *= .99f;
  }
  // ---- the synthesizer and the tones, over it ----
  synth(syn_, n);
  if (engine_.activeVoices()) echo_ = RATE * 2;     // the room rings on for two seconds; under a stream alone it costs nothing
  if (echo_ > 0) { fx_.process(syn_, n, room_); echo_ -= n; }
  if (echo_ > 0 && !jingle_) master(n);
  const float loud = jingle_ || tail_ > 0 ? 3.f : 1.7f;   // the engine leaves room for an orchestra; a signal is one voice
  for (int i = 0; i < 2 * n; i++) { synGain_ += (loud - synGain_) * .002f; syn_[i] *= synGain_; }
  tones(syn_, n);
  if (chimeOn()) {
    while (blow_ < blows_ && (int64_t)blow0_[blow_].at * (RATE / 1000) <= blowAt_) bells_->strike(blow0_[blow_++], RATE);
    blowAt_ += n;
    if (bellsOut_ > 0) { bells_->fade(); if ((bellsOut_ -= n) <= 0) bells_->stop(); }
    bells_->add(syn_, n);
  }
  speech(say_, n);
  const float want = hush_ ? .02f : von_ && !vfill_ ? .1f : jingleOn() ? .22f : chimeOn() ? .4f : 1.f, dk = want < duck_ ? 1.f / (.05f * RATE) : 1.f / (.7f * RATE);
  float top = 0;
  for (int i = 0; i < n; i++) {
    duck_ += duck_ < want ? (want - duck_ < dk ? want - duck_ : dk) : (duck_ - want < dk ? want - duck_ : -dk);
    for (int c = 0; c < 2; c++) {
      float x = (mix_[2 * i + c] + (hush_ || (von_ && !vfill_) ? syn_[2 * i + c] : 0)) * duck_ + (hush_ || (von_ && !vfill_) ? 0 : syn_[2 * i + c]) + say_[2 * i + c];
      const float a = fabsf(x);
      if (a > top) top = a;
      x = x > 1 ? 1 : x < -1 ? -1 : x;
      mix_[2 * i + c] = x;
      if (tap) tap[2 * i + c] = (int16_t)(x * 32767);
    }
  }
  quiet_ = top > 1e-4f || (on_ && !hold_) || (song_ && !songHold_) || jingle_ || blows_ > blow_ || von_ ? 0 : quiet_ + n;
  // ---- one loudspeaker: 120 Hz high-pass, volume, soft limit ----
  static const float b0 = .98895f, a1 = -1.97778f, a2 = .97803f;   // Butterworth, 120 Hz at 48 kHz
  const float dv = (vol_ - volNow_) / n;
  for (int i = 0; i < n; i++) {
    const float x = (mix_[2 * i] + mix_[2 * i + 1]) * .5f + bass_[i] * synGain_ * (hush_ || (von_ && !vfill_) ? duck_ : 1) + 1e-15f;
    float y = b0 * (x - 2 * hx_[0] + hx_[1]) - a1 * hy_[0] - a2 * hy_[1];
    hx_[1] = hx_[0]; hx_[0] = x; hy_[1] = hy_[0]; hy_[0] = y;
    volNow_ += dv;
    y *= volNow_ * 1.3f;                              // mono sums are quieter than their halves
    const float m = fabsf(y);
    if (m > .7f) y = (y < 0 ? -1 : 1) * (.7f + .3f * (1 - 1 / (1 + (m - .7f) / .3f)));
    const int16_t s = (int16_t)(y * 32000);
    speaker[2 * i] = speaker[2 * i + 1] = s;
  }
}
#endif
