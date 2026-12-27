// Every screen's signature (src/sound/motif.h) as the parser takes it: names on the command line
#include <cstdio>
#include <set>
#include <string>
#include <mml.h>
#include "../../src/sound/motif.h"
int main(int c, char **v) {
  std::set<std::string> seen; int bad = 0;
  for (int i = 1; i < c; i++) for (int sky = 0; sky < 5; sky++) for (int h : {8, 14, 23}) {
    char b[400]; const size_t n = motifNotes(v[i], h, (MotifSky)sky, b, sizeof b); std::string e;
    const auto m = ns32_synth::textToSmf(b, e);
    if (n >= sizeof b || m.empty()) { printf("%s: %s\n%s\n", v[i], e.c_str(), b); bad++; }
    if (sky == 0 && h == 14) { if (!seen.insert(b).second) { printf("%s sounds like another\n", v[i]); bad++; } printf("%-16s %s\n", v[i], b); }
  }
  printf("motif_test: %d names, %d wrong\n", c - 1, bad); return bad != 0;
}
