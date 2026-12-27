// Host test of src/agent/panel/screen_edit.h. Given files, it also puts real screens through: every one copied whole must keep its code.
#include <fstream>
#include <iterator>
#include <stdlib.h>
#include <string>
#include "screen_edit.h"
using namespace orc;
typedef std::string S;
static int n = 0, bad = 0;
#define CHECK(c) do { n++; if (!(c)) { bad++; printf("FAIL %d %s\n", __LINE__, #c); } } while (0)
int main(int ac, char **av) {
  MemPool m(RawHeap{malloc, realloc, free}, 1 << 20); char err[300];
  { const S src = "-- @upload-only\n-- LASER CLOCK - a laser\n-- @by claude\n-- @license MIT, somebody\n-- @name.en Laser\n-- @name.ru Лазер\n\nlocal C={40,255,90}\n-- a word\nlocal D={40,255,90} px.text(1,1,\"a\\\"b\")\n";
    const size_t lead = screen_lead(src.data(), src.size());
    CHECK(src.substr(lead, 8) == "local C=");
    Buf h(m); screen_head(src.data(), lead, "laser_green", "Зелёные", "LASER_CLOCK", h); const S H = h.c_str();
    CHECK(H.find("-- @upload-only\n-- LASER_GREEN - Зелёные\n-- @by agent\n-- @from LASER_CLOCK\n-- @name.ru Зелёные\n") == 0);
    CHECK(H.find("@license MIT, somebody") != S::npos); CHECK(H.find("@by claude") == S::npos); CHECK(H.find("Лазер\n") == S::npos); CHECK(H.find("@name.en") == S::npos);
    auto run = [&](const char *e, S &out) { Buf b(m, SCREEN_MOST); b.put(src.data() + lead, src.size() - lead); err[0] = 0; const bool ok = screen_edit(m, b, Span(e, strlen(e)), err, sizeof err); out = b.c_str(); return ok; };
    S o; const S was = src.substr(lead);
    CHECK(run("[{\"find\":\"local C={40,255,90}\",\"put\":\"local C={0,255,0}\"}]", o) && o.find("local C={0,255,0}\n-- a word\nlocal D={40,255,90}") == 0);
    CHECK(!run("[{\"find\":\"{40,255,90}\",\"put\":\"{0,1,0}\"}]", o) && strstr(err, "2 раз") && o == was);
    CHECK(run("[{\"find\":\"{40,255,90}\",\"put\":\"{0,1,0}\",\"all\":true}]", o) && o.find("40,255") == S::npos && o.find("D={0,1,0}") != S::npos);
    CHECK(!run("[{\"find\":\"nothing\",\"put\":\"x\"}]", o) && strstr(err, "нет"));
    CHECK(run("[{\"find\":\"-- a word\\n\",\"put\":\"\"},{\"find\":\"a\\\\\\\"b\",\"put\":\"я\"}]", o) && o.find("a word") == S::npos && o.find("\"я\"") != S::npos);
    CHECK(run("[{\"find\":\"C={40\",\"put\":\"C={41\"},{\"find\":\"C={41\",\"put\":\"C={42\"}]", o) && o.find("C={42") != S::npos);         // one after the other
    CHECK(!run("[]", o)); CHECK(!run("{}", o)); CHECK(!run("", o)); CHECK(!run("[{\"find\":\"\",\"put\":\"x\"}]", o)); CHECK(!run("[{\"find\":\"local C\"}]", o));
    CHECK(run("[{\"find\":\"a\",\"put\":\"aa\",\"all\":true}]", o));                                                                            // no endless loop
    S many = "["; for (int i = 0; i < 25; i++) many += S(i ? "," : "") + "{\"find\":\"local C\",\"put\":\"local C\"}"; many += "]"; CHECK(!run(many.c_str(), o) && strstr(err, "24"));
    Buf g(m); screen_grep(src.data(), src.size(), "255|word", 5000, g); CHECK(S(g.c_str()) == "8: local C={40,255,90}\n9: -- a word\n10: local D={40,255,90} px.text(1,1,\"a\\\"b\")\n");
    Buf g2(m); screen_grep(src.data(), src.size(), "zebra", 5000, g2); CHECK(S(g2.c_str()) == "таких строк нет");
    const S lng = S(900, 'x') + "Жrgb" + S(900, 'y'); Buf g3(m); screen_grep(lng.data(), lng.size(), "rgb", 5000, g3); CHECK(g3.size() < 360 && strstr(g3.c_str(), "Жrgb"));
    Buf g4(m); S rows; for (int i = 0; i < 500; i++) rows += "rgb line\n"; screen_grep(rows.data(), rows.size(), "rgb", 1000, g4); CHECK(g4.size() < 1100 && strstr(g4.c_str(), "и ещё строк"));
    CHECK(screen_lead("--[[ a\n]] x", 10) == 0); CHECK(screen_lead("", 0) == 0); CHECK(screen_lead("-- a", 4) == 4); }
  for (int i = 1; i < ac; i++) { std::ifstream f(av[i]); const S s((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>()); const size_t lead = screen_lead(s.data(), s.size());
    Buf h(m); screen_head(s.data(), lead, "copy", "Копия", "x", h); CHECK(!h.bad() && lead < s.size() && strstr(h.c_str(), "-- @by agent\n") - h.c_str() < 400); }
  CHECK(m.used() == 0);
  printf("screen_edit: %d checks, %d wrong\n", n, bad);
  return bad != 0;
}
