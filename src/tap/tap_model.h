#pragma once
// Commands by knocking on the case: the rules, plain C++ with no hardware, tested on a computer
// (tools/tap/tap_host_test.cpp). The owner's word of 2027-01-01: six commands, each taught the way a remote's key is
// taught: "one to three knocks, rare knocks, frequent ones, two frequent and one rare, and so on".
//
// A knock is a jump of the acceleration between two samples (the jerk), so gravity and a tilt fall out of it. A
// command is a RHYTHM: how many knocks and the pauses between them, in milliseconds. Pauses are compared by their
// ratio to the taught ones, each within kTol; so "two quick" and "two slow" are two commands, and so are
// "quick, quick, slow" and three even ones.

#include <math.h>
#include <stdint.h>
#include <string.h>

namespace tap {

constexpr uint8_t  kSlots   = 6;
constexpr uint8_t  kMaxTaps = 8;
constexpr uint16_t kGapMin  = 150;    // ms: the case still rings from the knock before. 90 was too little on the real panel
                                      // (2027-01-01: one knock came out as two, 94 ms apart)
constexpr uint16_t kGapMax  = 1300;   // ms: a longer pause ends the rhythm
constexpr uint8_t  kRepeats = 3;      // a command is knocked this many times to be taught
constexpr float    kTol     = 0.405f; // ln 1.5: a pause may be 1.5 times longer or shorter than taught
constexpr float    kApart   = 0.65f;  // ln 1.9: two commands must differ by this somewhere

struct Pattern {
  uint8_t  n = 0;                     // knocks, 0 = nothing taught
  uint16_t gap[kMaxTaps - 1] = {};
};

// How far two rhythms are: the largest |ln| of the ratio of their pauses. 1e9 for a different count.
inline float distance(const Pattern &a, const Pattern &b) {
  if (!a.n || a.n != b.n) return 1e9f;
  float d = 0;
  for (uint8_t i = 0; i + 1 < a.n; i++) {
    if (!a.gap[i] || !b.gap[i]) return 1e9f;
    const float r = fabsf(logf((float)a.gap[i] / (float)b.gap[i]));
    if (r > d) d = r;
  }
  return d;
}

// The taught command a knocked rhythm is, or -1.
inline int match(const Pattern &p, const Pattern *slots, uint8_t count = kSlots) {
  int best = -1;
  float bd = kTol;
  for (uint8_t i = 0; i < count; i++) {
    const float d = distance(p, slots[i]);
    if (d <= bd) { bd = d; best = i; }
  }
  return best;
}

// One knock out of the stream of samples. Units are the chip's counts.
//
// The panel's own music shakes the case. It is taken out the way an echo is taken out of a microphone (the owner's
// word, 2027-01-01): the panel knows what it is playing, so `ref`, the loudness of its own sound at this moment, is
// a reference. m_k is how strongly that loudness comes through to the sensor, learned all the time by normalised
// least squares while nobody knocks; what is left after k * ref is taken away is judged. The floor follows that
// remainder, and a knock must stand well above it.
class Detector {
 public:
  void reset() { m_have = false; m_floor = 0; m_last = 0; m_peak = 0; m_k = 0; m_ref = 0; m_warm = 0; }
  // true once per knock. minThr: the least jump that counts (the sensitivity). ref: the panel's own sound now, >= 0.
  bool feed(uint32_t nowMs, int16_t x, int16_t y, int16_t z, float minThr, float ref = 0) {
    if (!m_have) { m_px = x; m_py = y; m_pz = z; m_have = true; return false; }
    const float raw = fabsf((float)(x - m_px)) + fabsf((float)(y - m_py)) + fabsf((float)(z - m_pz));
    m_px = x; m_py = y; m_pz = z;
    m_raw += (raw - m_raw) * 0.02f;
    m_ref = ref > m_ref * 0.85f ? ref : m_ref * 0.85f;              // the case rings on after a loud beat: hold it, let it fade
    ref = m_ref;
    float d = raw - m_k * ref;
    if (d < 0) d = 0;
    if (m_warm < 200) {                                            // the first second only listens
      m_warm++;
      m_floor += (d - m_floor) * 0.05f;
      if (ref > 1.0f) { m_k += 0.05f * (raw - m_k * ref) / ref; if (m_k < 0) m_k = 0; }
      return false;
    }
    const float thr = m_floor * 6.0f > minThr ? m_floor * 6.0f : minThr;
    if (d > m_peak) m_peak = d;
    const bool quiet = m_last && (uint32_t)(nowMs - m_last) < kGapMin;
    if (d > thr && !quiet) { m_last = nowMs ? nowMs : 1; m_strength = d; return true; }
    if (!quiet && d < thr) {                                       // the ringing of a knock teaches nothing
      m_floor += (d - m_floor) * 0.01f;
      if (ref > 1.0f) {
        const float e = (raw - m_k * ref) / ref;                    // up at once, down slowly: k covers the loudest the music gives
        m_k += (e > 0 ? 0.2f : 0.002f) * e;
        if (m_k < 0) m_k = 0;
      }
    }
    return false;
  }
  float floor() const { return m_floor; }
  float coupling() const { return m_k; }
  float shake() const { return m_raw; }                               // the case's trembling as the chip has it, music and all
  float ref() const { return m_ref; }
  float strength() const { return m_strength; }
  float takePeak() { const float p = m_peak; m_peak = 0; return p; }   // the largest jump since last asked

 private:
  int16_t  m_px = 0, m_py = 0, m_pz = 0;
  bool     m_have = false;
  float    m_floor = 0, m_strength = 0, m_peak = 0, m_k = 0, m_ref = 0, m_raw = 0;
  uint16_t m_warm = 0;
  uint32_t m_last = 0;
};

// Knocks into a rhythm. hit() at each knock; take() gives the rhythm once the pause after it is over.
class Collector {
 public:
  void reset() { m_n = 0; m_over = false; }
  void hit(uint32_t nowMs) {
    if (m_n && (uint32_t)(nowMs - m_at) > kGapMax) reset();
    if (m_n >= kMaxTaps) { m_over = true; m_at = nowMs; return; }
    if (m_n) m_p.gap[m_n - 1] = (uint16_t)(nowMs - m_at);
    m_at = nowMs; m_n++;
  }
  bool busy() const { return m_n > 0; }
  // endMs: the pause that ends a rhythm (never above kGapMax + 100). false until then; too many knocks give n = 0.
  bool take(uint32_t nowMs, uint32_t endMs, Pattern *out) {
    if (!m_n || (uint32_t)(nowMs - m_at) < endMs) return false;
    *out = m_p; out->n = m_over ? 0 : m_n;
    reset();
    return true;
  }

 private:
  Pattern  m_p;
  uint8_t  m_n = 0;
  bool     m_over = false;
  uint32_t m_at = 0;
};

// The pause that ends a rhythm: a little past the longest pause any taught command has, so that quick commands
// are answered quickly and a slow one is still waited for.
inline uint32_t endPause(const Pattern *slots, uint8_t count = kSlots) {
  uint32_t longest = 0;
  for (uint8_t i = 0; i < count; i++)
    for (uint8_t g = 0; g + 1 < slots[i].n; g++) if (slots[i].gap[g] > longest) longest = slots[i].gap[g];
  uint32_t e = longest ? longest * 3 / 2 + 150 : 600;
  if (e < 450) e = 450;
  if (e > kGapMax + 100u) e = kGapMax + 100u;
  return e;
}

// Teaching one command: the same rhythm knocked kRepeats times.
enum LearnSay : uint8_t { kLearnMore, kLearnDone, kLearnDiffers, kLearnBad, kLearnTaken };
class Learner {
 public:
  void start() { m_got = 0; }
  uint8_t got() const { return m_got; }
  // others: the commands already taught, with the one being taught left empty. *like: which one it is too close to.
  LearnSay add(const Pattern &p, const Pattern *others, uint8_t count, Pattern *out, int *like) {
    if (!p.n) return kLearnBad;
    if (m_got && distance(p, m_rep[0]) > kTol) return kLearnDiffers;
    m_rep[m_got++] = p;
    if (m_got < kRepeats) return kLearnMore;
    Pattern mean;
    mean.n = p.n;
    for (uint8_t g = 0; g + 1 < p.n; g++) {
      float s = 0;
      for (uint8_t r = 0; r < kRepeats; r++) s += logf((float)m_rep[r].gap[g]);
      mean.gap[g] = (uint16_t)(expf(s / kRepeats) + 0.5f);
    }
    m_got = 0;
    for (uint8_t i = 0; i < count; i++)
      if (distance(mean, others[i]) < kApart) { if (like) *like = i; return kLearnTaken; }
    *out = mean;
    return kLearnDone;
  }

 private:
  Pattern m_rep[kRepeats];
  uint8_t m_got = 0;
};

}  // namespace tap
