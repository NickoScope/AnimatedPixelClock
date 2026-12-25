#pragma once
// A big thing on its way to the panel - a picture, a recording. A part's own task fills it, loop() tells the panel
// of it, and the panel fetches it piece by piece at its own speed. One at a time for each part.
#include <Arduino.h>
#include <atomic>
#include <esp_heap_caps.h>
#include "link_proto.h"
#include "panel_wire.h"

class Blob {
public:
  // Any task. The memory is the blob's from now on (heap_caps_free). false: the last one has not left yet.
  bool offer(uint8_t kind, uint8_t id, uint8_t *p, size_t n, uint16_t w, uint16_t h, uint32_t holdMs) {
    if (full_.load(std::memory_order_acquire)) return false;
    s_ = {kind, id, (uint32_t)n, w, h};
    p_ = p; hold_ = holdMs; since_ = millis(); told_ = 0;
    full_.store(true, std::memory_order_release);
    return true;
  }
  bool busy() const { return full_.load(std::memory_order_acquire); }
  // loop() only.
  void tick(uint32_t now) {
    if (!busy()) return;
    if (!wireUp() || now - since_ > hold_) { drop(); return; }          // nobody came for it
    if (!told_ || (now - told_ > 300 && now - since_ > 300)) {   // or the last thank-you was lost
      told_ = lnk::moment(now); wireSend(lnk::SHOT, &s_, sizeof s_); }
  }
  void take(const lnk::Frame &f) {
    lnk::Ask a;
    if (f.type != lnk::ASK || f.n < sizeof a || !busy()) return;
    memcpy(&a, f.data, sizeof a);
    if (a.kind != s_.kind || a.id != s_.id) return;
    if (a.at >= s_.size) { drop(); return; }
    since_ = millis();
    static uint8_t d[sizeof a + lnk::kPiece];
    const size_t n = s_.size - a.at < lnk::kPiece ? s_.size - a.at : lnk::kPiece;
    memcpy(d, &a, sizeof a);
    memcpy(d + sizeof a, p_ + a.at, n);
    wireSend(lnk::PIECE, d, sizeof a + n);
  }
  void drop() {
    if (!busy()) return;
    heap_caps_free(p_);
    p_ = nullptr;
    full_.store(false, std::memory_order_release);
  }

private:
  std::atomic<bool> full_{false};
  lnk::Shot s_ = {};
  uint8_t  *p_ = nullptr;
  uint32_t  hold_ = 0, since_ = 0, told_ = 0;
};

// The order for this part, or nullptr. o is where it is put.
inline const lnk::Order *orderFor(const char *part, const lnk::Frame &f, lnk::Order &o) {
  if (f.type != lnk::ORDER || f.n < sizeof o) return nullptr;
  memcpy(&o, f.data, sizeof o);
  o.part[sizeof o.part - 1] = o.what[sizeof o.what - 1] = 0;
  return strcmp(o.part, part) ? nullptr : &o;
}
