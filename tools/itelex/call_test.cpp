// Two stations wired to each other in memory; time is a number. tools/itelex/check_itelex.py builds and runs it.
#include "telex_call.h"
#include <stdio.h>
#include <string>
using namespace telex;
static int bad = 0, all = 0;
#define CHECK(c) do { all++; if (!(c)) { bad++; printf("FAIL %d: %s\n", __LINE__, #c); } } while (0)
struct Pipe { std::string q; size_t most = 1 << 20; };
static size_t put(void *c, const uint8_t *d, size_t n) { Pipe *p = (Pipe *)c; if (p->q.size() >= p->most) return 0; if (n > p->most - p->q.size()) n = p->most - p->q.size(); p->q.append((const char *)d, n); return n; }
struct Pair {
  Call *a = new Call, *b = new Call; Pipe ab, ba; uint32_t now = 1000;
  ~Pair() { delete a; delete b; }
  void open(const char *text, uint32_t dialled = 10201, const char *backA = "10101 КУХНЯ", const char *backB = "10201 СЫН") {
    a->start(true, dialled, backA, text, put, &ab, now); b->start(false, 0, backB, nullptr, put, &ba, now);
  }
  void step(size_t chunk = 7) {
    now += 10;
    std::string x = ab.q.substr(0, chunk); ab.q.erase(0, x.size()); if (x.size()) b->feed((const uint8_t *)x.data(), x.size(), now);
    x = ba.q.substr(0, chunk); ba.q.erase(0, x.size()); if (x.size()) a->feed((const uint8_t *)x.data(), x.size(), now);
    a->poll(now); b->poll(now);
  }
  int run(int most = 60000) { int k = 0; while (k++ < most && !(a->over() && b->over())) step(); return k; }
};
static std::string body(const Call &c, From &f) { char o[kText + 1]; takeApart(c.got(), c.gotN(), f, o, sizeof o); return o; }
int main() {
  From f;
  { Pair p; p.open("УЖИН В 8. ЦЕЛУЮ"); p.run();
    CHECK(p.a->over() && p.b->over()); CHECK(p.a->end() == DELIVERED); CHECK(p.b->whole());
    CHECK(body(*p.b, f) == "УЖИН В 8. ЦЕЛУЮ"); CHECK(f.number == 10101); CHECK(!strcmp(f.name, "КУХНЯ")); }
  { Pair p; std::string t; for (int i = 0; i < 70; i++) t += "ПРИВЕТ 12\n"; t.pop_back(); p.open(t.c_str()); const int k = p.run();
    CHECK(p.a->end() == DELIVERED); CHECK(body(*p.b, f) == t); CHECK(k * 10 > 70 * 10 * 1000 / kShowPerS); }        // not faster than the screen writes
  { Pair p; p.open("ЭТО ЧИТАЮТ ПО БУКВАМ"); size_t was = 0; bool grew = true, part = false;
    for (int i = 0; i < 6000 && !p.a->over(); i++) { p.step(); grew = grew && p.b->shown() >= was; was = p.b->shown(); part = part || (was && was < p.b->gotN()); }
    CHECK(grew && part); CHECK(p.b->shown() == p.b->gotN()); }
  { Pair p; p.open("НЕ ТУДА", 10777); p.run(); CHECK(p.a->end() == OTHER); }
  { Pair p; p.open("ПОВЕСИЛИ ТРУБКУ НА СЕРЕДИНЕ ДЛИННОЙ ТЕЛЕГРАММЫ, КОТОРАЯ ЕЩЕ НЕ КОНЧИЛАСЬ"); for (int i = 0; i < 100; i++) p.step(); p.a->lineGone(); p.b->lineGone(); CHECK(p.a->end() == LOST); CHECK(!p.b->whole()); }
  { Pair p; p.open("ТИШИНА"); for (int i = 0; i < 12000 && !p.a->over(); i++) { p.now += 10; p.a->poll(p.now); } CHECK(p.a->over()); CHECK(p.a->end() == LOST); }     // nobody at the other end speaks
  { Pair p; p.a->start(true, 10201, "10101 К", "ЗАНЯТО?", put, &p.ab, p.now); uint8_t r[8]; const size_t n = itx::buildReject(r, "occ"); p.a->feed(r, n, p.now); CHECK(p.a->over() && p.a->end() == BUSY); }
  { Pair p; p.ab.most = p.ba.most = 5; p.open("ТЕСНАЯ ТРУБА"); p.run(); CHECK(p.a->end() == DELIVERED); CHECK(body(*p.b, f) == "ТЕСНАЯ ТРУБА"); }
  { Pair p; p.b->start(false, 0, "10201 СЫН", nullptr, put, &p.ba, p.now); const char *t = "Привет с телефона\r\nвторая строка\r\n"; p.b->feed((const uint8_t *)t, strlen(t), p.now);
    for (int i = 0; i < 500; i++) { p.now += 10; p.b->poll(p.now); } CHECK(p.b->typing()); p.b->lineGone(); CHECK(body(*p.b, f) == "Привет с телефона\nвторая строка"); CHECK(f.number == 0); }
  { Pair p; std::string t(kText - 1, 'A'); p.open(t.c_str()); p.run(); CHECK(p.a->end() == DELIVERED); CHECK(body(*p.b, f) == t); }
  { From g; CHECK(parseWho("10101 КУХНЯ", strlen("10101 КУХНЯ"), g) && g.number == 10101); CHECK(!parseWho("12 МАРТА", strlen("12 МАРТА"), g)); CHECK(!parseWho("10101КУХНЯ", 12, g)); CHECK(!parseWho("", 0, g)); }
  { const char *s0 = "ЕЖИК 'СПИТ' - УРА  ."; char s[200]; strcpy(s, "Ёжик «спит» — ура 😀\t!\n\n"); tidy(s); CHECK(!strcmp(s, s0)); if (strcmp(s, s0)) printf("[%s]\n", s); }
  { char s[8] = "\xD0"; tidy(s); CHECK(strlen(s) == 0); char o[8]; From g; const char *t = "ПРИВЕТ"; CHECK(takeApart(t, strlen(t), g, o, sizeof o) == 6 && !strcmp(o, "ПРИ")); }
  { char s[60]; strcpy(s, "4ЕТЫРЕ 4АСА, В 4, 14 МАР4А, НО4Ь 24Ч"); readable(s, sizeof s); CHECK(!strcmp(s, "ЧЕТЫРЕ ЧАСА, В 4, 14 МАРЧА, НОЧЬ 24Ч")); if (bad) printf("[%s]\n", s); }
  { char t[80]; strcpy(t, "Встречу Чука в 4 часа? Да! (щека, эхо, юла): +7/2"); tidy(t); Pair p; p.open(t); p.run(); const std::string got = body(*p.b, f); CHECK(got == t); if (got != t) printf("[%s] [%s]\n", t, got.c_str()); }
  printf("itelex: %d of %d\n", all - bad, all); return bad != 0;
}
