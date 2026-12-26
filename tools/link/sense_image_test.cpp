// The XIAO's firmware on its way into its partition: whole, in pieces of every size, damaged, cut, too big, no partition.
//   tools/link/sense_image_test.sh
#include "../../src/link/sense_image.h"
#include "esp_partition.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>
std::vector<uint8_t> g_flash(0x40000, 0xFF); bool g_part = true; int g_dirty = 0;
static int bad = 0;
#define CHECK(x) do { if (!(x)) { bad++; printf("FAIL %d %s\n", __LINE__, #x); } } while (0)
static std::vector<uint8_t> image(size_t n, const char *tail) {
  std::vector<uint8_t> d(sizeof(SenseImage) + n);
  for (size_t i = 0; i < n; i++) d[sizeof(SenseImage) + i] = (uint8_t)rand();
  SenseImage h = {}; memcpy(h.magic, "XIAOZ1", 6); h.size = (uint32_t)n * 2; h.packed = (uint32_t)n; h.crc = esp_rom_crc32_le(0, d.data() + sizeof h, (uint32_t)n);
  memcpy(d.data(), &h, sizeof h); d.insert(d.end(), tail, tail + strlen(tail)); return d;
}
// Returns what came after the image, as the web's handler sees it.
static std::string send(const std::vector<uint8_t> &d, size_t piece) {
  std::string rest; bool sense = false;
  for (size_t at = 0; at < d.size(); ) {
    size_t n = piece ? piece : 8 + rand() % 3000; if (n > d.size() - at) n = d.size() - at;
    if (!at) { if (n < 8) n = 8; sense = senseUploadIs(d.data(), n); }
    size_t used = sense ? senseUploadTake(d.data() + at, n) : 0; if (sense && senseUploadError()) return "error";
    rest.append((const char *)d.data() + at + used, n - used); at += n;
  }
  return rest;
}
int main() {
  srand(1);
  CHECK(!senseImage());
  for (size_t n : {1u, 511u, 4096u, 65472u, 65473u, 200000u}) for (size_t piece : {0u, 1u, 8u, 63u, 64u, 65u, 1436u, 100000u}) {
    if (piece == 1 && n > 5000) continue;
    const auto d = image(n, "\xE9the panel's"); CHECK(send(d, piece) == "\xE9the panel's"); CHECK(!senseUploadGoing() && !senseUploadError());
    const SenseImage *h = senseImage(); CHECK(h && h->packed == n); std::vector<uint8_t> b(n); CHECK(senseImageRead(0, b.data(), n) && !memcmp(b.data(), d.data() + 64, n)); CHECK(!senseImageRead(1, b.data(), n));
  }
  auto d = image(100000, ""); CHECK(send(d, 1436).empty() && senseImage());
  auto x = d; x[50000] ^= 1; CHECK(send(x, 1436) == "error" && !senseImage());
  CHECK(send(d, 1436).empty() && senseImage());
  x = d; x.resize(70000); CHECK(send(x, 1436).empty() && senseUploadGoing() && !senseImage());
  x = image(0x40000, ""); CHECK(send(x, 1436) == "error");
  std::vector<uint8_t> app(5000, 0xE9); CHECK(send(app, 1436).size() == 5000 && !senseUploadError());
  CHECK(g_dirty == 0);                     // nothing was written over what was not erased
  puts(bad ? "sense image: FAILED" : "sense image: ok"); return bad;
}
