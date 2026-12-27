// The owner's words into a task, without Claude. Careful rather than clever: it must begin with a word it knows ("напомни",
// "разбуди", "таймер", "спроси Claude", "покажи") and have a time in it; what is not a time is what to say. Anything else is
// not its business, and the question goes the usual way.
#include "tasks.h"
#include "words.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace orc {
namespace {
enum { TOKENS = 64 };
struct Token { Word w; const char *a, *b; int num; bool used; };      // num -1: not a number
struct Text {
    Token t[TOKENS]; int n = 0; const char *end = nullptr;
    bool is(int i, const char *list) const { return i >= 0 && i < n && in(t[i].w, list); }
    int  num(int i) const { return i >= 0 && i < n ? t[i].num : -1; }
    void use(int a, int b) { for (int i = a; i <= b && i < n; i++) if (i >= 0) t[i].used = true; }
};
int number_word(const Word &w) {
    static const struct { const char *l; int v; } W[] = {
        {"час", -1}, {"один одну одного первого", 1}, {"два две двух второго", 2}, {"три трех третьего", 3}, {"четыре четырех", 4}, {"пять пяти пятого", 5}, {"шесть шести", 6}, {"семь семи", 7},
        {"восемь восьми", 8}, {"девять девяти", 9}, {"десять десяти", 10}, {"одиннадцать одиннадцати", 11}, {"двенадцать двенадцати", 12}, {"пятнадцать пятнадцати", 15},
        {"двадцать двадцати", 20}, {"тридцать тридцати", 30}, {"сорок сорока", 40}, {"пятьдесят пятидесяти", 50}, {"девяносто", 90}};
    for (auto &x : W) if (in(w, x.l)) return x.v;
    return -1;
}
bool read(const char *text, Text &x) {
    const char *p = text, *end = text + strlen(text);
    x.end = end;
    Word w;
    for (;;) {
        // where the word begins: next() skips to it, so find it again from its own letters
        const char *from = p;
        if (!next(p, end, w)) return true;
        if (x.n == TOKENS) return false;
        while (from < p) {                                            // skip what is not a letter or a digit
            const uint8_t c = (uint8_t)*from;
            if (c >= 0x80 ? (c == 0xD0 || c == 0xD1) : (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) break;
            from++;
        }
        const char *to = p;
        while (to > from) {
            const uint8_t c = (uint8_t)to[-1];
            if (c >= 0x80 ? to - from >= 2 && ((uint8_t)to[-2] == 0xD0 || (uint8_t)to[-2] == 0xD1) : (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) break;
            to--;
        }
        Token &t = x.t[x.n++];
        t.w = w; t.a = from; t.b = to; t.used = false; t.num = -1;
        if (w.digit) { int v = 0; bool all = true; for (int i = 0; i < w.n; i++) { if (w.c[i] < '0' || w.c[i] > '9') all = false; else if (v < 100000) v = v * 10 + (w.c[i] - '0'); } if (all) t.num = v; }
        else t.num = number_word(w);
    }
}
int weekday(const Word &w) {
    static const char *const D[] = {"понедельник*", "вторник*", "среда среду средам средой среды", "четверг*", "пятниц*", "суббот*", "воскресен*"};
    for (int i = 0; i < 7; i++) if (in(w, D[i])) return i;
    return -1;
}
int month(const Word &w) {
    static const char *const M[] = {"января", "февраля", "марта", "апреля", "мая", "июня", "июля", "августа", "сентября", "октября", "ноября", "декабря"};
    for (int i = 0; i < 12; i++) if (in(w, M[i])) return i + 1;
    return 0;
}

struct Found { int at = -1, in = 0, every = 0, days = 0, day = 0, month = 0, ahead = -1, half = 0; bool monthly = false, yearly = false, daily = false; };

// Every time in the words, marked as used.
void times(Text &x, Found &f) {
    int today = -1;
    for (int i = 0; i < x.n; i++) {
        if (x.t[i].used) continue;
        // через полчаса, через час, через 10 минут, через 2 дня
        if (x.is(i, "через")) {
            if (x.is(i + 1, "полчаса")) { f.in += 30; x.use(i, i + 1); continue; }
            if (x.is(i + 1, "полтора") && x.is(i + 2, "часа")) { f.in += 90; x.use(i, i + 2); continue; }
            int k = i + 1, v = 1;
            if (x.num(k) > 0) v = x.num(k++);
            const int unit = x.is(k, "минут* мин") ? 1 : x.is(k, "час*") ? 60 : x.is(k, "день дня дней сутки суток") ? 1440 : x.is(k, "недел*") ? 10080 : 0;
            if (!unit || v > 525600 / unit || f.in > 525600) continue;
            f.in += v * unit; x.use(i, k);
            if (unit == 60 && x.num(k + 1) > 0 && x.is(k + 2, "минут* мин")) { f.in += x.num(k + 1); x.use(k + 1, k + 2); }
            if (unit == 60 && x.is(k + 1, "и") && x.num(k + 2) > 0 && x.is(k + 3, "минут* мин")) { f.in += x.num(k + 2); x.use(k + 1, k + 3); }
            continue;
        }
        if (x.is(i, "ежедневно")) { f.daily = true; x.use(i, i); continue; }
        if (x.is(i, "ежегодно")) { f.yearly = true; x.use(i, i); continue; }
        if (x.is(i, "ежемесячно")) { f.monthly = true; x.use(i, i); continue; }
        if (x.is(i, "каждый каждую каждое каждые")) {
            if (x.is(i + 1, "день")) { f.daily = true; x.use(i, i + 1); continue; }
            if (x.is(i + 1, "год")) { f.yearly = true; x.use(i, i + 1); continue; }
            if (x.is(i + 1, "месяц")) { f.monthly = true; x.use(i, i + 1); continue; }
            if (x.is(i + 1, "утро")) { f.daily = true; f.half = 1; x.use(i, i + 1); continue; }
            if (x.is(i + 1, "вечер")) { f.daily = true; f.half = 3; x.use(i, i + 1); continue; }
            if (x.is(i + 1, "час")) { f.every = 60; x.use(i, i + 1); continue; }
            if (x.is(i + 1, "полчаса")) { f.every = 30; x.use(i, i + 1); continue; }
            if (x.num(i + 1) > 0 && x.is(i + 2, "минут* мин час*")) { f.every = x.num(i + 1) * (x.is(i + 2, "час*") ? 60 : 1); x.use(i, i + 2); continue; }
        }
        if (x.is(i, "будни будням") || (x.is(i, "рабочим рабочие") && x.is(i + 1, "дням дни"))) { f.days |= 0x1F; x.use(x.is(i - 1, "по в") ? i - 1 : i, x.is(i, "рабочим рабочие") ? i + 1 : i); f.daily = true; continue; }
        if (x.is(i, "выходным выходные")) { f.days |= 0x60; x.use(x.is(i - 1, "по в") ? i - 1 : i, i); f.daily = true; continue; }
        const int wd = weekday(x.t[i].w);
        if (wd >= 0 && (x.is(i - 1, "в во по каждый каждую каждое и") || (i && x.t[i - 1].used))) {
            const bool each = x.is(i - 1, "по каждый каждую каждое") || (f.days && f.daily);
            f.days |= 1 << wd; if (each) f.daily = true;
            x.use(x.is(i - 1, "в во по каждый каждую каждое и") ? i - 1 : i, i);
            continue;
        }
        if (x.is(i, "сегодня")) { f.ahead = 0; today = i; x.use(i, i); continue; }
        if (x.is(i, "завтра")) { f.ahead = 1; x.use(i, i); continue; }
        if (x.is(i, "послезавтра")) { f.ahead = 2; x.use(i, i); continue; }
        if (x.is(i, "утром утра")) { f.half = 1; x.use(i, i); continue; }
        if (x.is(i, "днем дня")) { f.half = 2; x.use(i, i); continue; }
        if (x.is(i, "вечером вечера")) { f.half = 3; x.use(i, i); continue; }
        if (x.is(i, "ночью ночи")) { f.half = 4; x.use(i, i); continue; }
        // 5 марта; каждый месяц 5 числа
        if (x.num(i) > 0 && x.num(i) <= 31 && i + 1 < x.n) {
            if (const int m = month(x.t[i + 1].w)) { f.day = x.num(i); f.month = m; x.use(i, i + 1); continue; }
            if (x.is(i + 1, "числа")) { f.day = x.num(i); f.monthly = true; x.use(i, i + 1); continue; }
        }
        // в 9, в 9:30, в 9 часов 30 минут, к восьми, в час
        if (f.at < 0 && x.is(i, "в к на")) {
            if (x.is(i + 1, "полдень")) { f.at = 720; f.half = 2; x.use(i, i + 1); continue; }
            if (x.is(i + 1, "полночь")) { f.at = 0; f.half = 4; x.use(i, i + 1); continue; }
            if (x.is(i + 1, "час")) { f.at = 60; x.use(i, i + 1); continue; }
            const int h = x.num(i + 1);
            if (h < 0 || h > 24) continue;
            if (x.is(i, "на") && x.is(i + 2, "минут* мин час*")) continue;      // for so long, not at
            int m = 0, k = i + 1;
            if (x.num(k + 1) >= 0 && x.num(k + 1) < 60 && x.t[k + 1].a == x.t[k].b + 1 && strchr(":.-", *x.t[k].b)) { m = x.num(k + 1); k++; }
            else {
                if (x.is(k + 1, "час часов часа ч")) k++;
                if (x.num(k + 1) >= 0 && x.num(k + 1) < 60 && (x.is(k + 2, "минут* мин") || (x.t[k + 1].w.digit && x.t[k + 1].w.n == 2 && !month(x.t[k + 2 < x.n ? k + 2 : k].w) && !x.is(k + 2, "числа")))) { m = x.num(k + 1); k += x.is(k + 2, "минут* мин") ? 2 : 1; }
            }
            f.at = (h % 24) * 60 + m; x.use(i, k);
            continue;
        }
    }
    if (today >= 0 && (f.daily || f.every || f.monthly || f.yearly)) { x.t[today].used = false; f.ahead = -1; }      // it is a word of the errand then
}
// What is left of the words, as they were written.
void rest(const Text &x, char *d, size_t cap) {
    size_t n = 0; int prev = -2;
    for (int i = 0; i < x.n; i++) {
        if (x.t[i].used) continue;
        const char *a = prev == i - 1 ? x.t[prev].b : x.t[i].a, *b = x.t[i].b;
        if (prev >= 0 && prev != i - 1 && n + 1 < cap) d[n++] = ' ';
        const size_t k = (size_t)(b - a);
        if (n + k + 4 >= cap) break;
        memcpy(d + n, a, k); n += k; prev = i;
    }
    if (prev == x.n - 1 && prev >= 0 && x.t[prev].b < x.end && strchr("?!)", *x.t[prev].b) && n + 1 < cap) d[n++] = *x.t[prev].b;
    d[n] = 0;
}
void capital(char *s) {                                               // ё and the rest stay as they are
    const uint8_t a = (uint8_t)s[0], b = (uint8_t)s[1];
    if (a >= 'a' && a <= 'z') s[0] = (char)(a - 32);
    else if (a == 0xD0 && b >= 0xB0 && b <= 0xBF) s[1] = (char)(b - 32);
    else if (a == 0xD1 && b >= 0x80 && b <= 0x8F) { s[0] = (char)0xD0; s[1] = (char)(b + 32); }
}
// The hour as it was meant: 9 with "вечера" is 21; alone, the nearest that is still ahead today.
int meant(int at, int half, int now, bool today) {
    if (at < 0) return -1;
    const int h = at / 60;
    if (half == 3 && h >= 1 && h < 12) return at + 720;
    if (half == 2 && h >= 1 && h < 7) return at + 720;
    if (half == 4 && h >= 8 && h < 12) return at + 720;
    if (half == 4 && h == 12) return at - 720;
    if (!half && today && h >= 1 && h < 12 && at <= now && at + 720 > now) return at + 720;
    return at;
}
// The panel's own page of that name, or one it is usually called by.
bool page_of(const char *want, const char *screens, char *d, size_t cap) {
    static const struct { const char *ru, *en; } A[] = {{"часы", "CLOCK"}, {"мировое мировые", "WORLD CLOCK"}, {"самолеты рейсы", "FLIGHTS"}, {"поезда", "TRAINS"}, {"яхты корабли", "YACHTS"},
        {"рынки акции", "MARKETS"}, {"плеер музыку", "MEDIA"}, {"камеру", "CAMERA"}};
    Word w; const char *p = want, *e = want + strlen(want);
    const char *name = want;
    if (next(p, e, w)) { Word none; const char *q = p; if (!next(q, e, none) || in(none, "часы")) for (auto &a : A) if (in(w, a.ru)) { name = a.en; break; } }
    for (const char *s = screens; s && *s;) {
        const char *n = strchr(s, '\n');
        const size_t k = n ? (size_t)(n - s) : strlen(s);
        if (k && k < cap && strlen(name) == k) {
            bool same = true;
            for (size_t i = 0; i < k && same; i++) { char a = s[i], b = name[i]; if (a >= 'a' && a <= 'z') a -= 32; if (b >= 'a' && b <= 'z') b -= 32; same = a == b; }
            if (same) { memcpy(d, s, k); d[k] = 0; return true; }
        }
        s = n ? n + 1 : nullptr;
    }
    return false;
}
}  // namespace

void task_phrase(MemPool &m, const char *text, time_t now, const char *screens, Phrase &out) {
    memset((void *)&out, 0, sizeof out);
    out.said = Said::NotMine;
    if (now < 1700000000) return;
    Text *x = (Text *)m.allocate(sizeof(Text));
    if (!x) return;
    struct Free { MemPool &m; void *p; ~Free() { m.deallocate(p); } } done{m, x};
    x->n = 0;
    if (!read(text, *x) || !x->n) return;
    int i = 0;
    while (x->is(i, "пожалуйста а и ну же эй привет оракул агент ты можешь") && i < x->n - 1) x->use(i, i), i++;
    const int n = x->n;

    // what is there, and away with it
    if ((x->is(i, "покажи список какие что") && n - i <= 6)) {
        bool all = true, about = false;
        for (int k = i; k < n; k++) { if (x->is(k, "дел дела дело напоминания напоминаний запланировано расписание расписания заданий задания таймеры будильники")) about = true; else if (!x->is(k, "покажи список какие что у меня нас есть на сегодня завтра все мои")) all = false; }
        if (all && about) { out.said = Said::List; return; }
    }
    if (x->is(i, "отмени удали убери выключи останови забудь сними") && n - i <= 5) {
        bool all = true, about = false;
        for (int k = i + 1; k < n; k++) {
            if (x->is(k, "таймер таймеры")) about = out.timers = true;
            else if (x->is(k, "будильник будильники")) about = out.alarms = true;
            else if (x->is(k, "дело напоминание задание дела напоминания задания")) about = true;
            else if (x->is(k, "все")) out.all = true;
            else if (x->t[k].w.digit && x->num(k) > 0) out.id = x->num(k);
            else if (!x->is(k, "номер пожалуйста мой мои")) all = false;
        }
        if (all && about && (out.timers || out.alarms || out.all || out.id)) { out.said = Said::Cancel; return; }
    }

    Task &t = out.task;
    t.on = true; t.days = 0x7F; t.nsteps = 1;
    Step &s = t.steps[0];
    enum { SAY, ALARM, TIMER, ASK, SHOW, BRIEF } kind;
    if (x->is(i, "напомни напоминай напомните напомнить")) { kind = SAY; x->use(i, i); }
    else if (x->is(i, "разбуди буди")) { kind = ALARM; x->use(i, i); }
    else if (x->is(i, "будильник")) { kind = ALARM; x->use(i, i); }
    else if (x->is(i, "поставь заведи установи включи") && x->is(i + 1, "будильник")) { kind = ALARM; x->use(i, i + 1); }
    else if (x->is(i, "поставь заведи установи включи запусти") && x->is(i + 1, "таймер")) { kind = TIMER; x->use(i, i + 1); }
    else if (x->is(i, "таймер засеки")) { kind = TIMER; x->use(i, i); }
    else if (x->is(i, "спроси спрашивай") && x->is(i + 1, "claude клода клод")) { kind = ASK; x->use(i, i + 1); }
    else if (x->is(i, "спроси спрашивай") && x->is(i + 1, "у") && x->is(i + 2, "claude клода")) { kind = ASK; x->use(i, i + 2); }
    else {
        // the time may stand first: "каждый день в 8 показывай сводку", "завтра в 9 напомни позвонить"
        int v = -1;
        for (int k = i; k < n && k < i + 12 && v < 0; k++) if (x->is(k, "напомни напоминай разбуди буди спроси спрашивай покажи показывай присылай включай")) v = k;
        if (v < 0 && !x->is(n - 1, "сводка сводку") && !x->is(i, "сводка сводку утренняя вечерняя")) return;
        if (v < 0) kind = BRIEF;
        else if (x->is(v, "напомни напоминай")) { kind = SAY; x->use(v, v); }
        else if (x->is(v, "разбуди буди")) { kind = ALARM; x->use(v, v); }
        else if (x->is(v, "спроси спрашивай")) { const int u = x->is(v + 1, "у") ? 1 : 0; if (!x->is(v + 1 + u, "claude клода клод")) return; kind = ASK; x->use(v, v + 1 + u); }
        else { kind = SHOW; x->use(v, v); }
    }
    // Two errands in one breath, "напомни про пирог и буди по будням": one task cannot be both, and half of it must not be lost.
    // Claude makes two of them.
    for (int k = i + 1; k < n; k++) {
        if (x->t[k].used) continue;
        if (x->is(k, "напомни напоминай разбуди буди")) return;
        if (x->is(k - 1, "и а потом затем") && x->is(k, "включи выключи поставь заведи покажи показывай спроси сделай сыграй скажи запиши погаси зажги")) return;
    }
    // the first words after it that say nothing: "мне", "нам", "меня", ", что", "чтобы"
    for (int k = 0; k < n; k++) { if (x->t[k].used) continue; if (x->is(k, "мне нам меня нас")) { x->use(k, k); continue; } break; }

    Found f;
    if (kind == TIMER) {                                             // таймер на 10 минут; засеки полчаса
        int total = 0;
        for (int k = i; k < n; k++) {
            if (x->is(k, "полчаса")) { total += 30; x->use(x->is(k - 1, "на через") ? k - 1 : k, k); }
            else if (x->num(k) > 0 && x->is(k + 1, "минут* мин час*")) { total += x->num(k) * (x->is(k + 1, "час*") ? 60 : 1); x->use(x->is(k - 1, "на через и") ? k - 1 : k, k + 1); k++; }
            else if (x->is(k, "минуту")) { total += 1; x->use(x->is(k - 1, "на через") ? k - 1 : k, k); }
            else if (x->is(k, "час")) { total += 60; x->use(x->is(k - 1, "на через") ? k - 1 : k, k); }
        }
        if (!total || total > 1440) { out.said = Said::AskWhen; return; }
        f.in = total;
    } else times(*x, f);

    const struct tm l = [&] { struct tm a; localtime_r(&now, &a); return a; }();
    const int today = l.tm_hour * 60 + l.tm_min;
    char left[sizeof s.text];
    for (int k = 0; k < n; k++) { if (x->t[k].used) continue; if (x->is(k, "что чтобы чтоб о об про")) { if (!x->is(k, "о об про")) x->use(k, k); } break; }
    rest(*x, left, sizeof left);

    const bool dated = f.at >= 0 || f.in || f.every || f.month || f.day || f.ahead >= 0 || f.days || f.daily || f.half;
    if (!dated) { if (kind == ALARM) out.said = Said::AskWhen; return; }      // "напомни, как зовут кота" is a question
    if (kind == SHOW || kind == BRIEF) {
        Text *y = (Text *)m.allocate(sizeof(Text));
        if (!y) return;
        Free also{m, y};
        y->n = 0;
        if (!read(left, *y)) return;
        bool brief = y->n > 0, climate = false;
        for (int k = 0; k < y->n; k++) { if (!y->is(k, "сводка сводку утренняя утреннюю вечерняя вечернюю дня")) brief = false; if (y->is(k, "климата климат")) climate = true; }
        if (climate && y->is(0, "график")) { s.act = Act::Climate; s.minutes = 24; left[0] = 0; }
        else if (brief) { s.act = Act::Brief; left[0] = 0; }
        else if (kind == SHOW && page_of(left, screens, s.name, sizeof s.name)) { s.act = Act::Show; s.minutes = 10; left[0] = 0; }
        else return;
    } else s.act = kind == SAY ? Act::Say : kind == ALARM ? Act::Alarm : kind == TIMER ? Act::Timer : Act::Ask;
    capital(left);
    strcpy(s.text, left);
    if ((kind == SAY || kind == ASK) && !left[0]) { out.said = Said::NotMine; return; }

    // when
    const int def = f.half == 1 ? 8 * 60 : f.half == 2 ? 13 * 60 : f.half == 3 ? 19 * 60 : f.half == 4 ? 23 * 60 : kind == BRIEF ? 8 * 60 : 9 * 60;
    if (f.every) {
        t.when = When::Every; t.every = (uint16_t)(f.every > 1440 ? 1440 : f.every); if (f.days) t.days = (uint8_t)f.days;
        if (kind == SAY && f.every < 1440) { t.at = 9 * 60; t.to = 22 * 60; }                 // nobody wants it at three in the night
    } else if (f.yearly || f.monthly) {
        if (!f.day) { out.said = Said::AskWhen; return; }
        if (f.yearly && !f.month) { out.said = Said::AskWhen; return; }
        t.when = f.yearly ? When::Yearly : When::Monthly; t.day = (uint8_t)f.day; t.month = (uint8_t)f.month; t.at = (uint16_t)(f.at < 0 ? def : meant(f.at, f.half, 0, false));
    } else if (f.daily) {
        t.when = When::Daily; if (f.days) t.days = (uint8_t)f.days;
        t.at = (uint16_t)(f.at < 0 ? def : meant(f.at, f.half, 0, false));
    } else {
        t.when = When::Once;
        time_t when;
        if (f.in) { when = now + f.in * 60; if (f.at >= 0 && f.in % 1440 == 0) { struct tm a; localtime_r(&when, &a); a.tm_hour = f.at / 60; a.tm_min = f.at % 60; a.tm_sec = 0; a.tm_isdst = -1; when = mktime(&a); } }
        else {
            struct tm a = l;
            a.tm_sec = 0; a.tm_isdst = -1;
            int at = f.at < 0 ? def : meant(f.at, f.half, today, kind != ALARM && f.ahead <= 0 && !f.month && !f.days);      // one is woken in the morning
            if (f.month) { a.tm_mon = f.month - 1; a.tm_mday = f.day; }
            else if (f.days) { int d = 1; while (d < 8 && !(f.days >> ((l.tm_wday + 6 + d) % 7) & 1)) d++; if (f.days >> ((l.tm_wday + 6) % 7) & 1 && at > today) d = 0; a.tm_mday += d; }
            else a.tm_mday += f.ahead > 0 ? f.ahead : 0;
            a.tm_hour = at / 60; a.tm_min = at % 60;
            when = mktime(&a);
            if (when <= now) {
                if (f.month) { a.tm_year++; a.tm_isdst = -1; when = mktime(&a); }
                else if (f.ahead == 0) { out.said = Said::AskWhen; return; }                     // "сегодня в 9" and it is ten
                else when += 86400;
            }
        }
        struct tm a; localtime_r(&when, &a);
        t.year = (uint16_t)(a.tm_year + 1900); t.month = (uint8_t)(a.tm_mon + 1); t.day = (uint8_t)a.tm_mday; t.at = (uint16_t)(a.tm_hour * 60 + a.tm_min);
        t.sec = (uint8_t)(f.in ? a.tm_sec : 0);
    }
    if (kind == ASK && t.when == When::Every && t.every < 60) { out.said = Said::AskWhen; return; }
    const char *nm = s.text[0] ? s.text : s.act == Act::Timer ? "Таймер" : s.act == Act::Alarm ? "Будильник" : s.act == Act::Brief ? "Сводка" : s.act == Act::Climate ? "График климата" : s.name;
    size_t k = strlen(nm);
    if (k > sizeof t.name - 1) { k = sizeof t.name - 1; while (k && ((unsigned char)nm[k] & 0xC0) == 0x80) k--; }
    memcpy(t.name, nm, k); t.name[k] = 0;
    out.said = Said::NewTask;
}
}  // namespace orc
