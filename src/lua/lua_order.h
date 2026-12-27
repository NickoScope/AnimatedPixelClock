#pragma once
// The order the uploaded screens stand in: by name, or as they were made. Plain C++, tools/luasim/check_order.py runs it.
//
// The filesystem gives them by name with capitals before small letters, and a file's time changes when its screen is improved.
// So the order they came in is a list of its own: one stem a line, a new screen at the end, a replaced one keeps its place.
#include <stdint.h>
#include <string.h>

struct LuaOrderItem {
  char     stem[25];
  char     name[25];                     // as shown: capitals, so the alphabet does not depend on the case
  uint32_t bytes;
  uint32_t time;                         // of the file; places the screens the list does not know yet
  uint8_t  rank;                         // the line in the list, 255: not in it
};

static inline void luaOrderRank(LuaOrderItem *v, uint8_t n, const char *list) {
  for (uint8_t i = 0; i < n; i++) v[i].rank = 255;
  uint8_t line = 0;
  for (const char *p = list; p && *p && line < 254;) {
    const char *e = strchr(p, '\n');
    const size_t len = e ? (size_t)(e - p) : strlen(p);
    for (uint8_t i = 0; i < n; i++)
      if (v[i].rank == 255 && len && strlen(v[i].stem) == len && !memcmp(v[i].stem, p, len)) { v[i].rank = line++; break; }
    p = e ? e + 1 : p + len;
  }
}
static inline bool luaOrderLess(const LuaOrderItem &a, const LuaOrderItem &b, bool byName) {
  if (!byName) {
    if (a.rank != b.rank) return a.rank < b.rank;
    if (a.time != b.time) return a.time < b.time;
  }
  const int c = strcmp(a.name, b.name);
  return c ? c < 0 : strcmp(a.stem, b.stem) < 0;
}
static inline void luaOrderSort(LuaOrderItem *v, uint8_t n, bool byName) {
  for (uint8_t i = 1; i < n; i++)
    for (uint8_t k = i; k && luaOrderLess(v[k], v[k - 1], byName); k--) { const LuaOrderItem t = v[k]; v[k] = v[k - 1]; v[k - 1] = t; }
}
