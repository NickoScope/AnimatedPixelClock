// PANEL.md by chapters: guide_book.h over the real file.
#include <stdio.h>
#include "guide_book.h"
extern const char kSkillGuide[];
static int n = 0, bad = 0;
#define CHECK(c) do { n++; if (!(c)) { bad++; printf("FAIL %d %s\n", __LINE__, #c); } } while (0)
static std::string f(const char *q) { return guide::find(kSkillGuide, q); }
static bool is(const char *q, const char *head) { const std::string s = f(q); if (s.compare(0, strlen(head), head)) { printf("  %s -> %.60s\n", q, s.c_str()); return false; } return s.size() <= 6100; }
int main() {
  const guide::Part c = guide::core(kSkillGuide), d = guide::draw(kSkillGuide);
  CHECK(c.n > 4000 && c.n < guide::kCoreMax && !strncmp(c.p + c.n, "# Часть Б", strlen("# Часть Б")));
  CHECK(d.n > 9000 && d.n < guide::kDrawMax && !strncmp(d.p + d.n, "## 11.5 ", 8));
  CHECK(is("10.15", "## 10.15 Радио")); CHECK(is("10.1", "## 10.1 Экраны")); CHECK(is("глава 13", "## 13.") || is("13", "## 13."));
  CHECK(is("9", "## 9. ")); CHECK(is("10.15.", "## 10.15 ")); CHECK(is(" 16 ", "## 16. "));
  CHECK(is("радио", "## 10.15 ")); CHECK(is("РАДИО", "## 10.15 ")); CHECK(is("ноты", "## 11.8 ")); CHECK(is("неполадки", "## 13."));
  CHECK(is("яркость", "## 10.4 ")); CHECK(is("поезда", "## 10.7 ")); CHECK(is("датчиков", "## 10.23 ")); CHECK(is("лицо", "## 10.21 "));
  CHECK(is("биржа", "## 10.8 ")); CHECK(is("music assistant", "## 10.16 ")); CHECK(is("ошибка lua", "## 11.5 ")); CHECK(is("композиция", "## 11.9 "));
  CHECK(is("шлейф", "## "));                                              // in no heading: by the text
  CHECK(f("шлейф").find("шлейф") != std::string::npos);
  CHECK(f("радио").find("Ещё об этом: ") != std::string::npos);
  CHECK(f("10").find("10.34 ") != std::string::npos && f("10").find("## ") == std::string::npos);      // a section: its headings
  CHECK(f("").find("16. Примеры") != std::string::npos && f("").size() < 5900);
  CHECK(f("77").find("Такой главы нет") == 0); CHECK(f("абракадабра").find("ничего нет") != std::string::npos);
  CHECK(f("11.2").find("draw_scene") != std::string::npos && f("11.2").size() < 300);
  for (const guide::Chapter &x : guide::chapters(kSkillGuide)) {           // every one opens by its number, and fits
    const std::string h(x.head.p, x.head.n), num = h.substr(0, h.find(' ')), s = f(num.c_str());
    CHECK(s.size() <= 6100); CHECK(s.find(h) == 3 || h.compare(0, 3, "11.") == 0);
  }
  // an owner's own file, whatever is in it
  CHECK(guide::find("", "радио").find("ничего нет") != std::string::npos); CHECK(guide::core("нет частей").n == 0); CHECK(guide::draw("x").n == 0);
  const std::string longOne = "# Часть Б\n## 1. Моё\n" + std::string(9000, 'x') + "\n## 2. Лампа\nМаяк";
  CHECK(guide::find(longOne.c_str(), "1").size() <= 5900); CHECK(guide::find(longOne.c_str(), "лампу").find("Маяк") != std::string::npos);
  printf("guide_book: %d checks, %d wrong\n", n, bad);
  return bad != 0;
}
