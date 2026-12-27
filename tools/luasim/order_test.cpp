// The order of the uploaded screens (src/lua/lua_order.h) on the host.
#include "../../src/lua/lua_order.h"
#include <cctype>
#include <cstdio>
#include <string>
static int bad = 0, checks = 0;
static LuaOrderItem v[8];
static uint8_t n = 0;
static void add(const char *stem, uint32_t t) {
  LuaOrderItem &e = v[n++]; e = LuaOrderItem(); strcpy(e.stem, stem); e.time = t;
  size_t i = 0; for (; stem[i]; i++) e.name[i] = stem[i] == '_' ? ' ' : (char)toupper((unsigned char)stem[i]);
}
static void want(const char *w, const char *what) {
  std::string s; for (uint8_t i = 0; i < n; i++) s += std::string(i ? " " : "") + v[i].stem;
  checks++; if (s != w) { bad++; printf("FAIL %s: %s, wanted %s\n", what, s.c_str(), w); }
}
int main() {
  add("SNAKE", 30); add("TETRIS", 10); add("calendar", 20); add("radio", 40);          // as the filesystem gives them
  luaOrderRank(v, n, ""); luaOrderSort(v, n, false); want("TETRIS calendar SNAKE radio", "no list yet: by the files' time");
  luaOrderSort(v, n, true); want("calendar radio SNAKE TETRIS", "by name, small letters among the capitals");
  const char *list = "TETRIS\ncalendar\nSNAKE\nradio\n";
  v[2].time = 99;                                                                      // SNAKE was improved
  luaOrderRank(v, n, list); luaOrderSort(v, n, false); want("TETRIS calendar SNAKE radio", "an improved screen keeps its place");
  add("AUTUMN", 1); luaOrderRank(v, n, list); luaOrderSort(v, n, false); want("TETRIS calendar SNAKE radio AUTUMN", "a new one last, whatever its file's time");
  luaOrderRank(v, n, "gone\n\nradio\nradio\nrad\nTETRIS"); luaOrderSort(v, n, false);
  want("radio TETRIS AUTUMN calendar SNAKE", "a deleted one, an empty line, a double, a part of a name, no last newline");
  luaOrderRank(v, 0, list); luaOrderSort(v, 0, true);
  printf("lua_order: %d checks, %d wrong\n", checks, bad); return bad != 0;
}
