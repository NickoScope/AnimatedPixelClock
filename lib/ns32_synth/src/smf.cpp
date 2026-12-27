#include "smf.h"
#include <cstdlib>
#include <cstring>

namespace ns32_synth {

static uint32_t be(const uint8_t* p, int n) { uint32_t v = 0; while (n--) v = v << 8 | *p++; return v; }

SmfPlayer::~SmfPlayer() { mem_free(data_); }

uint32_t SmfPlayer::vlq(const uint8_t*& p, const uint8_t* end) {
  uint32_t v = 0;
  for (int i = 0; i < 4 && p < end; i++) { uint8_t b = *p++; v = v << 7 | (b & 0x7F); if (!(b & 0x80)) break; }
  return v;
}

void SmfPlayer::setTempo(uint32_t us) {
  if (div_ & 0x8000) {                                   // SMPTE: темп не влияет
    int fps = -(int8_t)(div_ >> 8), sub = div_ & 0xFF;
    double f = fps == 29 ? 29.97 : fps;
    spt_ = sr_ / (f * (sub ? sub : 1));
  } else spt_ = (double)us * 1e-6 * sr_ / (div_ ? div_ : 480);
}

bool SmfPlayer::load(const uint8_t* data, size_t len, float sr, bool take) {
  mem_free(data_); data_ = take ? const_cast<uint8_t*>(data) : nullptr; sr_ = sr; tr_.clear(); done_ = true; dur_ = 0;
  const uint8_t *p = data, *end = data + len;
  if (len >= 20 && !memcmp(p, "RIFF", 4) && !memcmp(p + 8, "RMID", 4)) p += 20;   // .rmi
  if (end - p < 14 || memcmp(p, "MThd", 4)) { err_ = "not a MIDI file"; return false; }
  uint32_t hl = be(p + 4, 4);
  div_ = be(p + 12, 2);
  if (hl < 6 || hl > (size_t)(end - p) - 8 || div_ == 0) { err_ = "bad MIDI header"; return false; }
  p += 8 + hl;
  while (end - p >= 8) {
    uint32_t l = be(p + 4, 4); bool isTrk = !memcmp(p, "MTrk", 4);
    p += 8;
    if (l > (size_t)(end - p)) l = end - p;               // обрезанный файл: играем, что есть
    if (isTrk && tr_.size() < 64) tr_.push_back({p, p, p + l, 0, 0, false});
    p += l;
  }
  if (tr_.empty()) { err_ = "no tracks"; return false; }
  rewind();
  while (!done_) { double at = nextAt_; step(*cur_, nullptr); dur_ = (float)(at / sr_); }
  rewind();
  err_ = "";
  return true;
}

void SmfPlayer::rewind() {
  tick_ = 0; tickAt_ = 0; pos_ = 0; done_ = false;
  setTempo(500000);
  for (auto& t : tr_) { t.p = t.start; t.run = 0; t.tick = vlq(t.p, t.end); t.done = t.p >= t.end; }
  cur_ = nextTrack();
}

SmfPlayer::Track* SmfPlayer::nextTrack() {
  Track* b = nullptr;
  for (auto& t : tr_) if (!t.done && (!b || t.tick < b->tick)) b = &t;
  if (!b) { done_ = true; return nullptr; }
  nextAt_ = tickAt_ + (double)(b->tick - tick_) * spt_;
  return b;
}

// Выполнить одно событие дорожки t и выбрать следующее.
void SmfPlayer::step(Track& t, MidiSink* out) {
  tickAt_ = nextAt_; tick_ = t.tick;
  uint8_t b = *t.p;
  if (b == 0xFF) {
    t.p++;
    uint8_t type = t.p < t.end ? *t.p++ : 0x2F;
    uint32_t l = vlq(t.p, t.end);
    if (l > (size_t)(t.end - t.p)) l = t.end - t.p;
    if (type == 0x51 && l >= 3) { uint32_t us = be(t.p, 3); if (us) setTempo(us); }
    t.p += l;
    if (type == 0x2F) t.done = true;
  } else if (b == 0xF0 || b == 0xF7) {
    t.p++;
    uint32_t l = vlq(t.p, t.end);
    t.p += l > (size_t)(t.end - t.p) ? (size_t)(t.end - t.p) : l;
  } else {
    if (b & 0x80) { t.run = b; t.p++; }
    if (!(t.run & 0x80) || t.run >= 0xF0) t.done = true;   // повреждённая дорожка
    else {
      int n = midiDataLen(t.run);
      if (t.end - t.p < n) t.done = true;
      else {
        if (out) out->midi(t.run, t.p[0] & 0x7F, n > 1 ? t.p[1] & 0x7F : 0);
        t.p += n;
      }
    }
  }
  if (t.p >= t.end) t.done = true;
  if (!t.done) { t.tick += vlq(t.p, t.end); if (t.p >= t.end) t.done = true; }
  cur_ = nextTrack();
}

void SmfPlayer::fire(MidiSink& out) {
  while (!done_ && nextAt_ <= pos_ + 4) step(*cur_, &out);
}

int SmfPlayer::framesToNext(int maxN) const {
  if (done_) return maxN;
  double d = (nextAt_ - pos_) / speed_;
  if (d >= maxN) return maxN;
  int n = (int)(d + 0.5);
  return n < 1 ? 1 : n > maxN ? maxN : n;
}

void SmfPlayer::seek(float sec, MidiSink& out) {
  struct NoNotes : MidiSink {
    MidiSink& o; explicit NoNotes(MidiSink& s) : o(s) {}
    void midi(uint8_t s, uint8_t a, uint8_t b) override { if ((s & 0xF0) != 0x90 && (s & 0xF0) != 0x80) o.midi(s, a, b); }
  } f(out);
  if (sec < 0) sec = 0;
  double target = (double)sec * sr_;
  rewind();
  while (!done_ && nextAt_ < target) step(*cur_, &f);
  pos_ = target;
}

static void putVlq(PsVec<uint8_t>& o, uint32_t v) {
  uint8_t b[5]; int n = 0;
  do { b[n++] = v & 0x7F; v >>= 7; } while (v);
  while (n--) o.push_back(b[n] | (n ? 0x80 : 0));
}

PsVec<uint8_t> smfWrite(const PsVec<MidiEvent>& ev, uint16_t ppq) {
  PsVec<uint8_t> o = {'M','T','h','d',0,0,0,6,0,0,0,1,(uint8_t)(ppq >> 8),(uint8_t)ppq,'M','T','r','k',0,0,0,0};
  o.reserve(o.size() + ev.size() * 5 + 8);
  uint32_t t = 0; uint8_t run = 0;
  for (auto& e : ev) {
    putVlq(o, e.tick - t); t = e.tick;
    if (e.tempoUs) {
      const uint8_t m[] = {0xFF, 0x51, 3, (uint8_t)(e.tempoUs >> 16), (uint8_t)(e.tempoUs >> 8), (uint8_t)e.tempoUs};
      o.insert(o.end(), m, m + 6); run = 0; continue;
    }
    if (e.st != run) o.push_back(run = e.st);
    o.push_back(e.d1 & 0x7F);
    if (midiDataLen(e.st) == 2) o.push_back(e.d2 & 0x7F);
  }
  const uint8_t eot[] = {0, 0xFF, 0x2F, 0};
  o.insert(o.end(), eot, eot + 4);
  uint32_t l = o.size() - 22;
  for (int i = 0; i < 4; i++) o[18 + i] = l >> (24 - 8 * i);
  return o;
}
}  // namespace ns32_synth
