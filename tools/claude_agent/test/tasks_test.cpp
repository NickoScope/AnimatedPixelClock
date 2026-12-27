// The errands: their hours against the calendar, the owner's phrases, the night, the purse, the file.
#include "tasks.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
using namespace orc;
static int bad = 0, all = 0;
#define CHECK(x) do { all++; if (!(x)) { bad++; printf("FAIL %d %s\n", __LINE__, #x); } } while (0)
static void *resize(void *p, size_t n) { if (n) return realloc(p, n); free(p); return nullptr; }
static MemPool pool(RawHeap{malloc, realloc, free}, 4 << 20);
static time_t at(int y, int mo, int d, int h, int m) { struct tm t = {}; t.tm_year = y - 1900; t.tm_mon = mo - 1; t.tm_mday = d; t.tm_hour = h; t.tm_min = m; t.tm_isdst = -1; return mktime(&t); }
static std::string when(const Task &t) { Buf b(pool); task_when(t, b); return b.c_str(); }
static std::string what(const Task &t) { Buf b(pool); task_what(t, b); return b.c_str(); }
static std::string stamp(time_t t) { char b[32]; struct tm l; localtime_r(&t, &l); strftime(b, sizeof b, "%Y-%m-%d %H:%M", &l); return t ? b : "-"; }
static bool parse(const char *j, Task &t, time_t now, const char **e = nullptr) { const char *err; const bool ok = task_read(pool, Span(j, strlen(j)), t, now, err); if (e) *e = err; else if (!ok) printf("  %s: %s\n", j, err); return ok; }
struct Log : TaskRunner { std::string s; float a = NAN; void run(Task &t, int late) override { char b[80]; snprintf(b, sizeof b, "%u%s ", t.id, late > 1 ? "late" : ""); s += b; } float api(const char *) override { return a; } };

int main() {
  setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1); tzset();
  const time_t now = at(2026, 12, 26, 15, 0);            // a Saturday
  // ---- the hours
  struct { const char *j; const char *next; } N[] = {
    {"{\"when\":\"daily\",\"at\":\"09:00\",\"steps\":[{\"do\":\"brief\"}]}", "2026-12-27 09:00"}, {"{\"when\":\"daily\",\"at\":\"16:30\",\"steps\":[{\"do\":\"brief\"}]}", "2026-12-26 16:30"},
    {"{\"when\":\"daily\",\"at\":\"07:00\",\"days\":\"12345\",\"steps\":[{\"do\":\"alarm\"}]}", "2026-12-28 07:00"}, {"{\"when\":\"monthly\",\"day\":31,\"at\":\"10:00\",\"steps\":[{\"do\":\"say\",\"text\":\"x\"}]}", "2026-12-31 10:00"},
    {"{\"when\":\"monthly\",\"day\":5,\"at\":\"10:00\",\"steps\":[{\"do\":\"say\",\"text\":\"x\"}]}", "2027-01-05 10:00"}, {"{\"when\":\"yearly\",\"month\":2,\"day\":29,\"at\":\"10:00\",\"steps\":[{\"do\":\"say\",\"text\":\"x\"}]}", "2027-02-28 10:00"},
    {"{\"when\":\"every\",\"every\":45,\"at\":\"09:00\",\"to\":\"21:00\",\"steps\":[{\"do\":\"health\"}]}", "2026-12-26 15:45"}, {"{\"when\":\"every\",\"every\":60,\"steps\":[{\"do\":\"health\"}]}", "2026-12-26 16:00"},
    {"{\"when\":\"every\",\"every\":30,\"at\":\"22:00\",\"to\":\"02:00\",\"steps\":[{\"do\":\"health\"}]}", "2026-12-26 22:00"}, {"{\"when\":\"sunset\",\"shift\":-30,\"steps\":[{\"do\":\"screen\"}]}", "2026-12-26 16:30"},
    {"{\"when\":\"once\",\"at\":\"14:00\",\"steps\":[{\"do\":\"alarm\"}]}", "2026-12-27 14:00"}, {"{\"in\":90,\"steps\":[{\"do\":\"timer\"}]}", "2026-12-26 16:30"}};
  for (auto &n : N) { Task t; if (!parse(n.j, t, now)) { bad++; continue; } const std::string s = stamp(task_next(t, now, 17 * 60)); all++; if (s != n.next) { bad++; printf("FAIL %s: %s, want %s\n", n.j, s.c_str(), n.next); } }
  { Task t; parse("{\"when\":\"daily\",\"at\":\"02:30\",\"steps\":[{\"do\":\"brief\"}]}", t, now); time_t x = at(2027, 3, 26, 3, 0); for (int i = 0; i < 5; i++) { const time_t y = task_next(t, x, -1); CHECK(y > x && y - x <= 90000); x = y; } }      // over the summer's hour
  { Task t; parse("{\"when\":\"every\",\"every\":30,\"at\":\"22:00\",\"to\":\"02:00\",\"steps\":[{\"do\":\"health\"}]}", t, now); CHECK(stamp(task_next(t, at(2026, 12, 27, 1, 10), -1)) == "2026-12-27 01:30"); CHECK(stamp(task_next(t, at(2026, 12, 27, 2, 0), -1)) == "2026-12-27 22:00"); }
  const char *B[] = {"[]", "{}", "{\"when\":\"daily\",\"steps\":[{\"do\":\"brief\"}]}", "{\"when\":\"daily\",\"at\":\"25:00\",\"steps\":[{\"do\":\"brief\"}]}", "{\"when\":\"daily\",\"at\":\"09:00\",\"steps\":[]}", "{\"when\":\"daily\",\"at\":\"09:00\",\"steps\":[{\"do\":\"say\"}]}",
    "{\"when\":\"every\",\"every\":10,\"steps\":[{\"do\":\"ask\",\"text\":\"x\"}]}", "{\"when\":\"if\",\"what\":\"room_c\",\"steps\":[{\"do\":\"brief\"}]}", "{\"when\":\"if\",\"what\":\"api\",\"above\":3,\"steps\":[{\"do\":\"brief\"}]}", "{\"when\":\"once\",\"date\":\"2026-02-30\",\"at\":\"09:00\",\"steps\":[{\"do\":\"brief\"}]}", "{\"when\":\"once\",\"date\":\"2026-12-01\",\"at\":\"09:00\",\"steps\":[{\"do\":\"brief\"}]}"};
  for (const char *b : B) { Task t; const char *e = nullptr; CHECK(!parse(b, t, now, &e) && e && e[0]); }

  // ---- cron's lines, by crontab(5)
  struct { const char *c, *next; } R[] = {{"0 9 * * 1-5", "2026-12-28 09:00"}, {"*/15 * * * *", "2026-12-26 15:15"}, {"0 0 1 1 *", "2027-01-01 00:00"}, {"@daily", "2026-12-27 00:00"}, {"@hourly", "2026-12-26 16:00"}, {"30 8,20 * * *", "2026-12-26 20:30"}, {"0 8-18/2 * * mon,wed", "2026-12-28 08:00"},
    {"15 14 1 * *", "2027-01-01 14:15"}, {"30 4 1,15 * 5", "2027-01-01 04:30"}, {"5 4 * * sun", "2026-12-27 04:05"}, {"5 4 * * 7", "2026-12-27 04:05"}, {"0 12 29 2 *", "2028-02-29 12:00"}, {"0 10 13 * 5", "2027-01-01 10:00"}, {"0 0 * jan-mar *", "2027-01-01 00:00"}, {"59 23 31 dec *", "2026-12-31 23:59"}};
  for (auto &c : R) { char j[160]; snprintf(j, sizeof j, "{\"when\":\"cron\",\"cron\":\"%s\",\"steps\":[{\"do\":\"health\"}]}", c.c); Task t; all++; if (!parse(j, t, now)) { bad++; continue; } const std::string s = stamp(task_next(t, now, -1)); if (s != c.next) { bad++; printf("FAIL cron %s: %s, want %s\n", c.c, s.c_str(), c.next); } }
  for (const char *c : {"", "* * * *", "60 * * * *", "* 24 * * *", "0 9 0 * *", "0 9 * 13 *", "0 9 * * 8", "5-1 * * * *", "*/0 * * * *", "a b c d e", "0 9 * * 1-5 x", "0 9 31 2 *", "1, * * * *", "@never"}) { char j[160]; snprintf(j, sizeof j, "{\"when\":\"cron\",\"cron\":\"%s\",\"steps\":[{\"do\":\"health\"}]}", c); Task t; const char *e; all++; if (parse(j, t, now, &e)) { bad++; printf("FAIL cron took «%s»\n", c); } }
  { Task t; const char *e; CHECK(!parse("{\"when\":\"cron\",\"cron\":\"*/30 * * * *\",\"steps\":[{\"do\":\"ask\",\"text\":\"x\"}]}", t, now, &e)); CHECK(parse("{\"when\":\"cron\",\"cron\":\"0 */2 * * *\",\"steps\":[{\"do\":\"ask\",\"text\":\"x\"}]}", t, now));
    // the summer's lost hour and the autumn's double one: once a day all the same
    parse("{\"when\":\"cron\",\"cron\":\"30 2 * * *\",\"steps\":[{\"do\":\"health\"}]}", t, now); for (time_t x : {at(2027, 3, 26, 12, 0), at(2027, 10, 29, 12, 0)}) { int n = 0; const time_t end = x + 5 * 86400; for (time_t y = x; (y = task_next(t, y, -1)) && y < end;) n++; CHECK(n == 5); } }

  // ---- the phrases: when, what, next
  const char *screens = "CLOCK\nWORLD CLOCK\nFLIGHTS\nTRAINS\nFIREPLACE\nLAS VEGAS\n";
  struct { const char *q, *when, *what; } P[] = {
    {"Напомни в 9 выпить таблетку", "26 декабря в 21:00", "напомнить: Выпить таблетку"}, {"напомни завтра в 9 утра позвонить маме", "27 декабря в 09:00", "напомнить: Позвонить маме"},
    {"напомни мне через 10 минут выключить чайник", "26 декабря в 15:10", "напомнить: Выключить чайник"}, {"Напомни через полчаса, что пора выходить", "26 декабря в 15:30", "напомнить: Пора выходить"},
    {"напомни каждый день в 8:30 принять витамины", "каждый день в 08:30", "напомнить: Принять витамины"}, {"каждый вечер напоминай полить цветы", "каждый день в 19:00", "напомнить: Полить цветы"},
    {"напоминай по будням в 7 утра взять пропуск", "по будням в 07:00", "напомнить: Взять пропуск"}, {"напоминай по понедельникам и четвергам в 18:00 вынести мусор", "пн, чт в 18:00", "напомнить: Вынести мусор"},
    {"напомни в понедельник в 10 позвонить в банк", "28 декабря в 10:00", "напомнить: Позвонить в банк"}, {"напомни 5 марта в 10 утра про день рождения Анны", "5 марта в 10:00", "напомнить: Про день рождения Анны"},
    {"напоминай каждый год 8 марта в 9 утра купить цветы", "каждый год 8 марта в 09:00", "напомнить: Купить цветы"}, {"напоминай каждый месяц 20 числа в 12:00 передать показания счётчиков", "каждый месяц 20 числа в 12:00", "напомнить: Передать показания счётчиков"},
    {"напоминай каждые 2 часа размяться", "каждые 2 ч с 09:00 до 22:00", "напомнить: Размяться"}, {"разбуди меня в 7", "27 декабря в 07:00", "разбудить"}, {"Поставь будильник на 6:45", "27 декабря в 06:45", "разбудить"},
    {"поставь будильник на 6:45 утра", "27 декабря в 06:45", "разбудить"}, {"разбуди по будням в семь утра", "по будням в 07:00", "разбудить"}, {"таймер на 10 минут", "26 декабря в 15:10", "таймер"}, {"засеки полчаса", "26 декабря в 15:30", "таймер"},
    {"Поставь таймер на 1 час 20 минут пирог", "26 декабря в 16:20", "таймер: Пирог"}, {"спрашивай у Claude каждое утро в 8, что интересного сегодня в истории", "каждый день в 08:00", "спросить Claude: Интересного сегодня в истории"},
    {"спроси Клода завтра в 9 утра: какие новости в космонавтике?", "27 декабря в 09:00", "спросить Claude: Какие новости в космонавтике?"}, {"каждый день в 8 показывай сводку", "каждый день в 08:00", "показать сводку"},
    {"утренняя сводка по будням в 7:30", "по будням в 07:30", "показать сводку"}, {"покажи в 20:00 fireplace", "26 декабря в 20:00", "показать FIREPLACE на 10 мин"}, {"показывай каждый вечер в 9 график климата", "каждый день в 21:00", "показать график климата за 24 ч"},
    {"в 18:00 покажи поезда", "26 декабря в 18:00", "показать TRAINS на 10 мин"}, {"напомни в полдень обед", "27 декабря в 12:00", "напомнить: Обед"}, {"напомни через 2 дня в 10 оплатить счёт", "28 декабря в 10:00", "напомнить: Оплатить счёт"},
    {"напомни в пять вечера включить свет и поставить чайник", "26 декабря в 17:00", "напомнить: Включить свет и поставить чайник"}, {"напомни в пять вечера забрать Ёлку", "26 декабря в 17:00", "напомнить: Забрать Ёлку"}, {"напомни сегодня вечером в 8 посмотреть фильм", "26 декабря в 20:00", "напомнить: Посмотреть фильм"}};
  for (auto &p : P) { Phrase f; task_phrase(pool, p.q, now, screens, f); all++; const std::string a = f.said == Said::NewTask ? when(f.task) : "нет", b = f.said == Said::NewTask ? what(f.task) : "";
    if (a != p.when || b != p.what) { bad++; printf("FAIL «%s»: %s; %s\n", p.q, a.c_str(), b.c_str()); } }
  const char *NOT[] = {"напомни, как зовут кота", "что летит над домом?", "нарисуй маяк в шторм", "покажи завтра погоду в Париже", "который час", "почему в 9 вечера темно", "спроси меня о чём-нибудь", "напомни", "покажи поезда", "", "9", "напомни в 9",
    "напомни через двадцать минут про пирог и буди по будням в семь", "разбуди в 7 и включи свет", "напомни в 9 позвонить, а потом напомни в 10 обед", "поставь таймер на 5 минут и сыграй джаз"};
  for (const char *q : NOT) { Phrase f; task_phrase(pool, q, now, screens, f); all++; if (f.said != Said::NotMine) { bad++; printf("FAIL not mine «%s» %d %s\n", q, (int)f.said, what(f.task).c_str()); } }
  { Phrase f; task_phrase(pool, "какие у меня дела на сегодня", now, screens, f); CHECK(f.said == Said::List); task_phrase(pool, "отмени таймер", now, screens, f); CHECK(f.said == Said::Cancel && f.timers && !f.alarms);
    task_phrase(pool, "удали дело 12", now, screens, f); CHECK(f.said == Said::Cancel && f.id == 12); task_phrase(pool, "отмени все напоминания", now, screens, f); CHECK(f.said == Said::Cancel && f.all); task_phrase(pool, "разбуди меня", now, screens, f); CHECK(f.said == Said::AskWhen);
    task_phrase(pool, "выключи свет", now, screens, f); CHECK(f.said == Said::NotMine); }
  srand(3); for (int i = 0; i < 40000; i++) { std::string s = "напомни "; static const char *W[] = {"в", "9", "каждый", "день", "через", "минут", "5", "марта", "числа", "понедельник", "и", ":", "30", "часов", "вечера", "таблетку", "\xD0", "\xFF", "на", "году", "24", "завтра", "по", "99999999999", "месяц", "год"}; for (int k = rand() % 12; k--;) { s += W[rand() % 26]; s += rand() % 5 ? " " : ""; } Phrase f; task_phrase(pool, s.c_str(), now, screens, f); if (f.said == Said::NewTask) { Buf b(pool); task_write(f.task, b, true); Task t; const char *e; if (!json_valid(b.c_str(), b.size()) || !task_read(pool, Span(b.c_str(), b.size()), t, now, e)) { bad++; printf("FAIL round «%s» %s\n", s.c_str(), b.c_str()); break; } } }

  // ---- the brightness: a free step, and nothing the night holds back
  { Task t; CHECK(parse("{\"when\":\"daily\",\"at\":\"21:00\",\"steps\":[{\"do\":\"brightness\",\"value\":30}]}", t, now)); CHECK(!t.paid() && !t.seen() && t.steps[0].value == 30 && !strcmp(t.name, "Яркость"));
    CHECK(what(t) == "поставить яркость 30 %"); Buf b(pool); task_write(t, b, false); Task u; CHECK(parse(b.c_str(), u, now) && u.steps[0].value == 30);
    for (const char *j : {"0", "101", "-5", "\"x\""}) CHECK(!parse((std::string("{\"when\":\"daily\",\"at\":\"21:00\",\"steps\":[{\"do\":\"brightness\",\"value\":") + j + "}]}").c_str(), t, now));
    CHECK(!parse("{\"when\":\"daily\",\"at\":\"21:00\",\"steps\":[{\"do\":\"brightness\"}]}", t, now)); }

  // ---- the list as time goes
  { Tasks l(resize); Log go; Readings r; r.sunset = 17 * 60; Task t; time_t x = now;
    const char *J[] = {"{\"when\":\"daily\",\"at\":\"15:05\",\"steps\":[{\"do\":\"say\",\"text\":\"a\"}]}", "{\"in\":10,\"steps\":[{\"do\":\"timer\"}]}", "{\"when\":\"daily\",\"at\":\"23:30\",\"steps\":[{\"do\":\"say\",\"text\":\"b\"}]}", "{\"when\":\"daily\",\"at\":\"23:40\",\"steps\":[{\"do\":\"alarm\"}]}",
      "{\"when\":\"daily\",\"at\":\"23:50\",\"steps\":[{\"do\":\"backup\"}]}", "{\"when\":\"if\",\"what\":\"room_c\",\"above\":26,\"hold\":5,\"again\":60,\"steps\":[{\"do\":\"say\",\"text\":\"жарко\"}]}"};
    for (const char *j : J) { CHECK(parse(j, t, now)); CHECK(l.put(t, now)); }
    auto run = [&](time_t to, bool night) { go.s.clear(); for (; x <= to; x += 10) l.tick(x, r, night, go); return go.s; };
    CHECK(run(at(2026, 12, 26, 15, 4), false) == ""); CHECK(run(at(2026, 12, 26, 15, 30), false) == "1 2 "); CHECK(l.count() == 5);
    r.v[(int)What::RoomC] = 27; CHECK(run(at(2026, 12, 26, 15, 34), false) == ""); CHECK(run(at(2026, 12, 26, 15, 40), false) == "6 "); CHECK(run(at(2026, 12, 26, 16, 30), false) == ""); CHECK(run(at(2026, 12, 26, 16, 40), false) == "6 ");
    r.v[(int)What::RoomC] = 20; CHECK(run(at(2026, 12, 26, 22, 59), false) == ""); std::string s = run(at(2026, 12, 27, 6, 59), true); CHECK(s == "4 5 "); s = run(at(2026, 12, 27, 7, 1), false); CHECK(s == "3late ");
    // off for a day: what was missed by half an hour is not made up for
    x = at(2026, 12, 28, 15, 50); s = run(at(2026, 12, 28, 15, 55), false); CHECK(s == ""); CHECK(run(at(2026, 12, 29, 15, 10), false).find("1 ") != std::string::npos);
    Buf b(pool); l.save(pool, b); CHECK(!b.bad() && json_valid(b.c_str(), b.size())); Tasks k(resize); CHECK(k.load(pool, b.c_str(), b.size())); CHECK(k.count() == l.count()); Buf c(pool); k.save(pool, c); CHECK(!strcmp(b.c_str(), c.c_str())); if (strcmp(b.c_str(), c.c_str())) printf("%s\n%s\n", b.c_str(), c.c_str());
    CHECK(k.put(t, now) && k.at(k.count() - 1)->id == 7); CHECK(l.remove(1) && !l.remove(1)); }
  { Tasks l(resize); Log go; Readings r; Task t; parse("{\"when\":\"daily\",\"at\":\"04:00\",\"late\":720,\"steps\":[{\"do\":\"backup\"}]}", t, now); l.put(t, now); parse("{\"when\":\"daily\",\"at\":\"04:00\",\"steps\":[{\"do\":\"backup\"}]}", t, now); l.put(t, now);
    l.tick(at(2026, 12, 29, 11, 0), r, false, go); CHECK(go.s == "1late "); l.tick(at(2026, 12, 29, 11, 5), r, false, go); CHECK(go.s == "1late "); }      // three nights missed: one run, for the last of them
  { Tasks l(resize); const char *w; l.purse.runs_max = 2; l.purse.usd_max = 0.1f; CHECK(l.may_pay(now, w) && l.may_pay(now, w) && !l.may_pay(now, w) && w); CHECK(l.may_pay(now + 86400, w)); l.paid(0, 0.2f, now + 86400); CHECK(!l.may_pay(now + 86400, w)); CHECK(l.may_pay(now + 10 * 86400, w)); }
  { Tasks l(resize); Task t; parse("{\"when\":\"daily\",\"at\":\"09:00\",\"steps\":[{\"do\":\"brief\"}]}", t, now); int n = 0; while (l.put(t, now)) n++; CHECK(n == Tasks::MAX); CHECK(!l.load(pool, "{broken", 7)); }
  CHECK(pool.used() == 0);
  printf("tasks: %d checks, %d wrong\n", all, bad); return bad != 0;
}
