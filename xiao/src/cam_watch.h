#pragma once
// Is the camera's task alive? It says what it begins and how long that may take at the most; loop() looks at the clock.
// On 2026-12-27 it stood still for minutes: no picture, no word of a failure, everything else at work (docs/54).
// No Arduino here: tools/link/cam_watch_test.cpp tries it.
#include <atomic>
#include <stdint.h>
#include <string.h>

class CamWatch {
public:
  // The camera's task. what: a literal.
  void mark(const char *what, uint32_t most, uint32_t now) {
    most_.store(0);                            // between two steps nobody is late
    what_.store(what); at_.store(now);
    most_.store(most);
  }
  // loop(). How many ms the step has taken when that is too long, or 0. now may be a little behind the mark: two cores.
  uint32_t late(uint32_t now) const {
    const uint32_t most = most_.load();
    const int32_t t = (int32_t)(now - at_.load());
    return most && t > 0 && (uint32_t)t > most ? (uint32_t)t : 0;
  }
  const char *what() const { return what_.load(); }
private:
  std::atomic<const char *> what_{""};
  std::atomic<uint32_t> at_{0}, most_{0};
};

// What outlives a restart, in memory that nothing clears: after the power has been off it holds noise.
struct CamKeep {
  uint32_t magic, sum, tries;                  // tries: restarts since the last good picture
  char said[120];
  uint32_t count() const {
    uint32_t s = 2166136261u ^ tries;
    for (const char c : said) s = (s ^ (uint8_t)c) * 16777619u;
    return s;
  }
  bool good() const { return magic == 0xCA3E0A11u && sum == count(); }
  void seal() { magic = 0xCA3E0A11u; said[sizeof said - 1] = 0; sum = count(); }
  void wake() { if (!good()) { memset(this, 0, sizeof *this); seal(); } }
  // A broken camera must not take the radio and the second way out with it for ever.
  bool mayRestart() const { return tries < 3; }
};
