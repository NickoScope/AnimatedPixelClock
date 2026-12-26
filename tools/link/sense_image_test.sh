#!/bin/sh
# src/link/sense_image.cpp on this computer, over a flash of memory.
set -e
cd "$(dirname "$0")/../.."; T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
cat > "$T/Arduino.h" <<'H'
#pragma once
#include <algorithm>
#include <stdint.h>
#include <string.h>
#include <string>
using std::min; using std::max;
H
cat > "$T/esp_partition.h" <<'H'
#pragma once
#include <stdint.h>
#include <string.h>
#include <string>
#include <vector>
typedef int esp_err_t; enum { ESP_OK = 0 }; enum { ESP_PARTITION_TYPE_DATA = 1 }; typedef int esp_partition_subtype_t;
struct esp_partition_t { uint32_t size; };
extern std::vector<uint8_t> g_flash; extern bool g_part; extern int g_dirty;
inline const esp_partition_t *esp_partition_find_first(int, int, const char *) { static esp_partition_t p{0x40000}; return g_part ? &p : nullptr; }
inline esp_err_t esp_partition_read(const esp_partition_t *, size_t at, void *to, size_t n) { if (at + n > g_flash.size()) return 1; memcpy(to, &g_flash[at], n); return 0; }
inline esp_err_t esp_partition_erase_range(const esp_partition_t *, size_t at, size_t n) { if (at % 4096 || n % 4096 || at + n > g_flash.size()) return 1; memset(&g_flash[at], 0xFF, n); return 0; }
inline esp_err_t esp_partition_write(const esp_partition_t *, size_t at, const void *p, size_t n) { if (at + n > g_flash.size()) return 1; for (size_t i = 0; i < n; i++) { if (g_flash[at + i] != 0xFF) g_dirty++; g_flash[at + i] &= ((const uint8_t *)p)[i]; } return 0; }
inline uint32_t esp_rom_crc32_le(uint32_t c, const uint8_t *p, uint32_t n) { c = ~c; while (n--) { c ^= *p++; for (int k = 0; k < 8; k++) c = c & 1 ? c >> 1 ^ 0xEDB88320u : c >> 1; } return ~c; }
H
echo '#include "esp_partition.h"' > "$T/esp_rom_crc.h"; mkdir "$T/debug"
printf '#pragma once\ntemplate <class... A> void dbgLogf(const char *, A...) {}\n' > "$T/dbg.h"
sed 's#"../debug/dbg_log.h"#"dbg.h"#; s#"sense_image.h"#"'"$PWD"'/src/link/sense_image.h"#' src/link/sense_image.cpp > "$T/i.cpp"
c++ -std=c++17 -O1 -g -Wall -Wextra -fsanitize=address,undefined -DXIAO_LINK_ENABLED -I"$T" "$T/i.cpp" tools/link/sense_image_test.cpp -o "$T/t"
"$T/t"
