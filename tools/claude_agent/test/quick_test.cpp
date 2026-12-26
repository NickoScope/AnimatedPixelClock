// The panel's own instant answers (src/agent/panel/quick.h): what is answered, and above all what is not.
#include "quick.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <string>
using namespace orc;
static int bad = 0, all = 0;
static const char NOTES[] =
    "{\"id\":1001,\"d\":\"2026-12-26\",\"t\":\"люди\",\"x\":\"Кота хозяина зовут Барсик\"}\n"
    "{\"id\":1002,\"d\":\"2026-12-26\",\"t\":\"дом\",\"x\":\"Запасные ключи лежат в синей коробке в прихожей\"}\n"
    "{\"id\":1003,\"d\":\"2026-12-26\",\"t\":\"события\",\"x\":\"День рождения Анны 14 марта\"}\n"
    "{\"id\":1004,\"d\":\"2026-12-26\",\"t\":\"вкусы\",\"x\":\"Хозяин хочет купить новые очки\"}\n"
    "{\"id\":1005,\"d\":\"2026-12-26\",\"t\":\"правила\",\"x\":\"Паспорт не рисовать на экране\"}\n"
    "{\"id\":1006,\"d\":\"2026-12-26\",\"t\":\"дом\",\"x\":\"Лодка стоит в порту Антиб\"}\n"
    "{\"id\":1007,\"d\":\"2026-12-26\",\"t\":\"дом\",\"x\":\"Лодка летом была в Каннах\"}\n";
static void is(const char *q, const char *want, const QuickNow &n) {
    char b[700];
    quick_answer(q, n, NOTES, sizeof NOTES - 1, b, sizeof b);
    all++;
    if (strcmp(b, want)) { bad++; printf("FAIL %s\n  got  [%s]\n  want [%s]\n", q, b, want); }
}
int main() {
    QuickNow n;
    n.year = 2026; n.month = 12; n.day = 26; n.hour = 17; n.minute = 5; n.weekday = 6;
    n.room_c = 23.44f; n.room_rh = 41; n.room_hpa = 1025; n.room_air = 88; n.out_c = 9.6f;
    is("Который час?", "Сейчас 17:05.", n);
    is("Сколько сейчас времени", "Сейчас 17:05.", n);
    is("Какой сегодня день недели?", "Сегодня суббота, 26 декабря 2026 года.", n);
    is("какое сегодня ЧИСЛО", "Сегодня суббота, 26 декабря 2026 года.", n);
    is("Какая температура в комнате?", "В комнате 23,4 °C.", n);
    is("Какая температура?", "В комнате 23,4 °C, на улице 10 °C.", n);
    is("Сколько градусов на улице?", "На улице 10 °C.", n);
    is("Какая погода в комнате?", "В комнате 23,4 °C, влажность 41%, давление 769 мм рт. ст., воздух чистый: 88 из 100.", n);
    is("Качество воздуха дома", "В комнате воздух чистый: 88 из 100.", n);
    is("Скажи пожалуйста, влажность и давление", "В комнате влажность 41%, давление 769 мм рт. ст.", n);
    is("Как зовут кота?", "Записано: Кота хозяина зовут Барсик.", n);
    is("Где запасные ключи?", "Записано: Запасные ключи лежат в синей коробке в прихожей.", n);
    is("Когда день рождения у Анны?", "Записано: День рождения Анны 14 марта.", n);
    // Claude's: more is asked than is known here, or it is not sure.
    for (const char *q : {"Какая погода?", "Какая погода на улице?", "Какая температура завтра?", "Почему в комнате такая температура?", "Нарисуй время",
                          "Сколько времени лететь до Лондона?", "Какой сегодня праздник?", "Где мои очки?", "Где лодка?", "Где паспорт?", "Кто это?", "Кто перед тобой?",
                          "Где ключи от машины?", "Сколько котов у Анны?", "Какая влажность на улице?", "Качество воздуха на улице", "Температура воды в море", "Привет", "",
                          "Запомни, запасные ключи у Анны", "Как зовут собаку?", "Который час в Токио?", "Что ты видишь?", "день", "Расскажи про кота", "What time is it"}) is(q, "", n);
    QuickNow none;
    for (const char *q : {"Который час?", "Какая температура в комнате?", "Качество воздуха в комнате"}) is(q, "", none);
    n.room_air = NAN; is("Какая погода в комнате?", "В комнате 23,4 °C, влажность 41%, давление 769 мм рт. ст.", n); is("Какой воздух в комнате", "", n);
    struct { const char *q, *effect; int rgb, bright, step; bool on, yes; } L[] = {
        {"Включи ленту", nullptr, -1, -1, 0, true, true}, {"выключи ленту пожалуйста", "off", -1, -1, 0, false, true}, {"Сделай ленту синей", nullptr, 0x0020FF, -1, 0, false, true},
        {"лента ярче", nullptr, -1, -1, 20, false, true}, {"Включи радугу на ленте", "rainbow", -1, -1, 0, true, true}, {"поставь ленту на 40 процентов", nullptr, -1, 40, 0, false, true},
        {"Лента под музыку", "music", -1, -1, 0, false, true}, {"Включи тёплый свет на ленте", nullptr, 0xFFC87F, -1, 0, true, true},
        {"Включи камин на ленте", "fireplace", -1, -1, 0, true, true}, {"поставь на ленту телевизор", "tv", -1, -1, 0, false, true}, {"цветомузыка на ленте", "flow", -1, -1, 0, false, true},
        {"Включи окружающий свет", "screen", -1, -1, 0, true, true}, {"лента как на экране", "screen", -1, -1, 0, false, true}, {"выключи подсветку", "off", -1, -1, 0, false, true},
        {"выключи экран", nullptr, 0, 0, 0, false, false}, {"выключи телевизор", nullptr, 0, 0, 0, false, false}, {"Включи свет", nullptr, 0, 0, 0, false, false}, {"Сделай ленту как закат", nullptr, 0, 0, 0, false, false}, {"лента новостей", nullptr, 0, 0, 0, false, false},
        {"Почему лента красная?", nullptr, 0, 0, 0, false, false}, {"Сделай ленту красной и синей", nullptr, 0, 0, 0, false, false}, {"лента", nullptr, 0, 0, 0, false, false},
        {"не включай ленту", nullptr, 0, 0, 0, false, false}, {"поставь ленту на 400", nullptr, 0, 0, 0, false, false}, {"выключи ленту в 10", nullptr, 0, 0, 0, false, false}};
    for (auto &l : L) { QuickLight o; const bool y = quick_light(l.q, o); all++;
        if (y != l.yes || (y && ((l.effect ? !o.effect || strcmp(o.effect, l.effect) : o.effect != nullptr) || o.rgb != l.rgb || o.bright != l.bright || o.step != l.step || o.on != l.on))) { bad++; printf("FAIL %s: %d %s %d %d %d %d\n", l.q, y, o.effect ? o.effect : "-", o.rgb, o.bright, o.step, o.on); } }
    { const char *names = "Морской прибой\nЗакат\nЗакат в Каннах\nПульс\n"; char o[64];
      struct { const char *q, *name; } O[] = {{"Включи морской прибой на ленте", "Морской прибой"}, {"поставь на ленту закат", "Закат"}, {"закат в Каннах на ленте", "Закат в Каннах"}, {"лента пульс", "Пульс"},
          {"включи закат", nullptr}, {"сделай ленту как закат", nullptr}, {"включи прибой на ленте", nullptr}, {"лента", nullptr}, {"придумай морской прибой для ленты", nullptr}};
      for (auto &l : O) { const bool y = quick_light_own(l.q, names, o, sizeof o); all++; if (y != (l.name != nullptr) || (y && strcmp(o, l.name))) { bad++; printf("FAIL %s: %s\n", l.q, y ? o : "-"); } } }
    { struct { const char *q; int m; } M[] = {{"Я ухожу", -1}, {"я вернулась", 1}, {"привет, я пришёл", 1}, {"я ушёл из дома", -1}, {"кто вернулся?", 0}, {"я ухожу завтра", 0}, {"пока", 0}, {"я", 0}};
      for (auto &l : M) { all++; if (quick_mark(l.q) != l.m) { bad++; printf("FAIL mark %s\n", l.q); } } }
    char tiny[64]; if (quick_answer("Где запасные ключи?", n, NOTES, sizeof NOTES - 1, tiny, sizeof tiny)) { bad++; puts("FAIL a small buffer"); }
    printf("quick: %d questions, %d wrong\n", all, bad);
    return bad ? 1 : 0;
}
