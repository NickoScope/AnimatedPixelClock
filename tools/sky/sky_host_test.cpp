#include "sky_model.h"
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
static int bad = 0;
#define IS(got, want) do { if (!((got) == (want))) { bad++; std::cerr << __LINE__ << ": " #got " is " << (got) << ", not " << (want) << "\n"; } } while (0)
struct Mem : ArduinoJson::Allocator {
  void *allocate(size_t n) override { return malloc(n); }
  void deallocate(void *p) override { free(p); }
  void *reallocate(void *p, size_t n) override { return realloc(p, n); }
} mem;
static SkyList l;
static bool read(const std::string &s) { return skyRead(s.c_str(), s.size(), &l, &mem); }
static std::string kind(uint32_t hex, const char *call, const char *reg, bool heli = false, bool mil = false) {
  const char *who; const uint8_t k = skyKind(hex, call, reg, heli, mil, &who); return std::string(skyKindName(k)) + (who ? std::string("/") + who : "");
}
int main(int argc, char **argv) {
  // who is who
  IS(kind(0x3944ef, "AFR1234", "F-GKXS"), "airline"); IS(kind(0x440047, "EJU95TB", "OE-ICW"), "airline");
  IS(kind(0x391234, "FGXYZ", "F-GXYZ"), "private"); IS(kind(0xa12345, "N123AB", "N123AB"), "private"); IS(kind(0x391234, "", "F-GXYZ"), "private");
  IS(kind(0x3b0001, "", "F-ZBAB"), "police/ТАМОЖНЯ"); IS(kind(0x3b0001, "", "F-ZBGK"), "police/ТАМОЖНЯ"); IS(kind(0x3b0001, "", "F-ZBES"), "police/ТАМОЖНЯ");
  IS(kind(0x3b0001, "", "F-ZBEG"), "ambulance/СПАСАТЕЛИ"); IS(kind(0x3b0001, "PELIC33", "F-ZBFN"), "ambulance/СПАСАТЕЛИ"); IS(kind(0x3b0001, "DRAGO06", "F-ZBQS", true), "ambulance/СПАСАТЕЛИ");
  IS(kind(0x3b0001, "FGN9372", "F-MJBI", true, true), "police/ЖАНДАРМЕРИЯ"); IS(kind(0x3b0001, "CHOUC04", "", true, true), "police/ЖАНДАРМЕРИЯ"); IS(kind(0x3b0001, "FDO8301", ""), "police/ТАМОЖНЯ");
  IS(kind(0x300001, "DRAGO61", "I-VFOB", true), "private");                 // Italian firemen: not told apart, and not called French
  IS(kind(0x391234, "SAMU06", "F-HSOF", true), "ambulance"); IS(kind(0x391234, "SAMU06", "F-HSOF", false), "private");
  IS(kind(0x3b7777, "CTM1234", "", false, true), "military");
  // the answer
  const std::string A = R"({"ac":[
    {"hex":"3944ef","flight":"AFR1234 ","r":"F-GKXS","t":"A320","category":"A3","lat":43.55,"lon":7.51,"track":90.4,"gs":360,"alt_baro":10000,"baro_rate":-1200,"squawk":"1000","emergency":"none","seen_pos":36},
    {"hex":"391111","r":"F-GABC","t":"EC30","lat":43.56,"lon":7.01,"true_heading":359.8,"alt_geom":1000,"geom_rate":400},
    {"hex":"392222","flight":"FGROUND","lat":43.55,"lon":7.01,"alt_baro":"ground"},
    {"hex":"393333","flight":"OLD1","lat":43.55,"lon":7.01,"alt_baro":100,"seen_pos":61},
    {"hex":"394444","flight":"NOPLACE"},
    {"hex":"~2a0001","lat":43.0,"lon":7.0,"squawk":"7700","emergency":"general","alt_baro":0}],"now":1,"total":6})";
  IS(read(A), true); IS((int)l.n, 3); IS((int)l.heard, 3);
  const SkyPlane &h = l.p[0], &a = l.p[1], &e = l.p[2];
  IS(std::string(h.call), "F-GABC"); IS(h.heli, true); IS(h.track, 0); IS(h.kmh, -1); IS(h.alt, 305); IS((int)h.climb, 1); IS((int)h.kind, (int)SKY_PRIVATE);
  IS(std::string(a.call), "AFR1234"); IS(a.track, 90); IS(a.kmh, 667); IS(a.alt, 3048); IS((int)a.climb, -1); IS(a.emergency, false); IS(a.heli, false);
  // 36 s at 667 km/h to the east are 6.67 km: 0.0827 of a degree there
  IS(fabsf(a.lon - 7.5927f) < 0.001f, true); IS(fabsf(a.lat - 43.55f) < 0.001f, true); IS(fabsf(a.km - 47.0f) < 0.2f, true);
  IS(std::string(e.call), "~2a0001"); IS(e.emergency, true); IS(std::string(e.squawk), "7700"); IS(e.alt, 0); IS(e.track, -1);
  std::string v2 = A; v2.replace(v2.find("\"ac\""), 4, "\"aircraft\""); IS(read(v2), true); IS((int)l.n, 3);
  IS(read(R"({"ac":[],"total":0})"), true); IS((int)l.n, 0);                 // an empty sky is an answer
  // whatever is not a whole answer is none
  IS(read(""), false); IS(read("<html>"), false); IS(read(R"({"msg":"x"})"), false); IS(read(R"({"ac":null})"), false);
  for (size_t i = 0; i + 1 < A.size(); i++) if (read(A.substr(0, i))) { bad++; std::cerr << "cut at " << i << " was taken\n"; }
  // the nearest forty of sixty, in order
  std::string many = "{\"ac\":[";
  for (int i = 0; i < 60; i++) { char b[90]; snprintf(b, sizeof b, "%s{\"hex\":\"%06x\",\"lat\":%.4f,\"lon\":7.01,\"alt_baro\":900}", i ? "," : "", i + 1, 43.55 + (i * 37 % 60) * 0.01); many += b; }
  IS(read(many + "]}"), true); IS((int)l.n, SKY_MAX); IS((int)l.heard, 60);
  for (int i = 0; i < SKY_MAX; i++) if (fabsf(l.p[i].km - i * 1.112f) > 0.02f) { bad++; std::cerr << "place " << i << " is " << l.p[i].km << " km\n"; }
  // pace and state
  const unsigned w[] = {20, 20, 20, 30, 60, 120, 240, 300, 300}; for (int i = 0; i < 9; i++) IS(skyWaitMs(i) / 1000, w[i]);
  IS(skyWaitMs(200) / 1000, 300u);
  IS((int)skyStateOf(0, 0, 0), 0); IS((int)skyStateOf(0, 0, 2), 0); IS((int)skyStateOf(0, 0, 3), 2); IS((int)skyStateOf(5, 59000, 2), 1); IS((int)skyStateOf(5, 61000, 0), 2);
  for (int i = 1; i < argc; i++) {                                           // recorded answers, if there are any
    std::ifstream f(argv[i]); std::stringstream s; s << f.rdbuf();
    IS(read(s.str()), true); std::cout << argv[i] << ": " << l.heard << " in the air\n";
    for (int k = 0; k < l.n; k++) { const SkyPlane &p = l.p[k]; printf("  %-9s %-5s %-9s %5.1f km %5d m %4d km/h %3d %s%s\n", p.call, p.type, skyKindName(p.kind), p.km, (int)p.alt, p.kmh, p.track, p.heli ? "heli " : "", p.who ? p.who : ""); }
  }
  std::cout << (bad ? "sky: FAILED\n" : "sky: ok\n");
  return bad ? 1 : 0;
}
