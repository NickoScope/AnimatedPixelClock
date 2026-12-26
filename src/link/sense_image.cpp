// See sense_image.h.
#include "sense_image.h"
#if defined(XIAO_LINK_ENABLED)
#include <Arduino.h>
#include <esp_partition.h>
#include <esp_rom_crc.h>
#include "../debug/dbg_log.h"

namespace {
const char kMagic[8] = {'X', 'I', 'A', 'O', 'Z', '1', 0, 0};
SenseImage s_head;
int8_t s_there = -1;                             // -1 not looked at yet
struct Take { SenseImage h; uint32_t got, erased, crc; bool going; const char *error; } s_t = {};
const esp_partition_t *part() {
  static const esp_partition_t *p = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, (esp_partition_subtype_t)0x40, "sense");
  return p;
}
bool sound(const SenseImage &h) { return !memcmp(h.magic, kMagic, 8) && h.packed && h.size && part() && h.packed <= part()->size - sizeof h; }
// Off the flash, all of it, once a start: 2 MB, 0.1 s.
bool whole(const SenseImage &h) {
  uint8_t b[512];
  uint32_t crc = 0;
  for (uint32_t at = 0; at < h.packed; at += sizeof b) {
    const size_t n = min((uint32_t)sizeof b, h.packed - at);
    if (esp_partition_read(part(), sizeof h + at, b, n) != ESP_OK) return false;
    crc = esp_rom_crc32_le(crc, b, n);
  }
  return crc == h.crc;
}
}  // namespace

const SenseImage *senseImage() {
  if (s_there < 0) {
    s_there = part() && esp_partition_read(part(), 0, &s_head, sizeof s_head) == ESP_OK && sound(s_head) && whole(s_head);
    dbgLogf("[link] the XIAO's firmware here: %s\n", s_there ? "whole" : part() ? "none" : "no partition for it, the flash has the old layout");
  }
  return s_there ? &s_head : nullptr;
}
bool senseImageRead(uint32_t at, uint8_t *to, size_t n) {
  return s_there == 1 && at <= s_head.packed && n <= s_head.packed - at && esp_partition_read(part(), sizeof s_head + at, to, n) == ESP_OK;
}

bool senseUploadIs(const uint8_t *p, size_t n) {
  s_t = Take();
  if (n < sizeof kMagic || memcmp(p, kMagic, sizeof kMagic)) return false;
  s_t.going = true;
  s_there = 0;                                   // what was there is being written over
  return true;
}
// The head is written last: a cut upload leaves no image instead of half of one.
size_t senseUploadTake(const uint8_t *p, size_t n) {
  Take &t = s_t;
  size_t used = 0;
  while (t.going && !t.error && used < n) {
    if (t.got < sizeof t.h) {
      const size_t k = min(n - used, sizeof t.h - (size_t)t.got);
      memcpy((uint8_t *)&t.h + t.got, p + used, k);
      t.got += k; used += k;
      if (t.got == sizeof t.h && !sound(t.h)) t.error = part() ? "the Sense's firmware in the file is damaged" : "this panel's flash has the old layout, with no place for the Sense's firmware: one USB flash is needed";
      continue;
    }
    const uint32_t end = sizeof t.h + t.h.packed;
    const size_t k = min((uint32_t)(n - used), end - t.got);
    while (!t.error && t.erased < t.got + k) {
      const uint32_t step = min((uint32_t)65536, part()->size - t.erased);
      if (esp_partition_erase_range(part(), t.erased, step) != ESP_OK) t.error = "the flash would not erase";
      t.erased += step;
    }
    if (!t.error && esp_partition_write(part(), t.got, p + used, k) != ESP_OK) t.error = "the flash would not write";
    if (t.error) break;
    t.crc = esp_rom_crc32_le(t.crc, p + used, k);
    t.got += k; used += k;
    if (t.got == end) {
      if (t.crc != t.h.crc || !whole(t.h)) t.error = "the Sense's firmware came damaged";
      else if (esp_partition_write(part(), 0, &t.h, sizeof t.h) != ESP_OK) t.error = "the flash would not write";
      else { s_there = -1; t.going = false; }
    }
  }
  return used;
}
bool senseUploadGoing() { return s_t.going; }
const char *senseUploadError() { return s_t.error; }
#endif
