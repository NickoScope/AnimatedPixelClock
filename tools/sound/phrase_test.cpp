// phrase_test.cpp file.wav...: where src/audio/phrase.h would stop a 16 kHz mono recording; then noise and silence of its own
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "../../src/audio/phrase.h"
static void run(const char *name, const std::vector<int16_t> &v) { Phrase p; size_t i = 0; bool end = false; for (; i < v.size() && !end; i++) end = p.feed(v[i]); printf("%-28s %s at %.2f of %.2f s, spoken: %s\n", name, end ? "stops" : "runs out", i / 16000.0, v.size() / 16000.0, p.spoken() ? "yes" : "no"); }
int main(int c, char **a) {
  for (int k = 1; k < c; k++) { FILE *f = fopen(a[k], "rb"); if (!f) return 1; std::vector<int16_t> v(16000 * 60); fseek(f, 44, 0); v.resize(fread(v.data(), 2, v.size(), f)); fclose(f); run(a[k], v);
    std::vector<int16_t> n = v; n.insert(n.begin(), 16000, 0); n.insert(n.end(), 16000 * 3, 0); for (auto &s : n) s = (int16_t)(s / 4 + rand() % 500 - 250); run("  quieter, in a fan's noise", n); }
  std::vector<int16_t> q(16000 * 12); run("silence", q); for (auto &s : q) s = rand() % 1600 - 800; run("a fan alone", q); for (size_t i = 20000; i < 21000; i++) q[i] = 20000; run("a door slams", q);
}
