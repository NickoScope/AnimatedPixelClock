// See quick.h.
#include "quick.h"
#include "orc_json.h"
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace orc {
QuickNow::QuickNow() : room_c(NAN), room_rh(NAN), room_hpa(NAN), room_air(NAN), out_c(NAN) {}

namespace {
enum { WORDS = 16, LETTERS = 24, NOTE_WORDS = 80 };
struct Word { uint16_t c[LETTERS]; uint8_t n; bool digit; };

// The next word in small letters, ё as е; false: there is none.
bool next(const char *&p, const char *end, Word &w) {
    w.n = 0; w.digit = false;
    while (p < end) {
        const uint8_t a = (uint8_t)*p;
        uint32_t c = a; int k = 1;
        if (a >= 0xF0) k = 4; else if (a >= 0xE0) k = 3; else if (a >= 0xC0) k = 2;
        if (p + k > end) { p = end; break; }
        if (k == 2) c = (uint32_t)(a & 0x1F) << 6 | ((uint8_t)p[1] & 0x3F); else if (k > 2) c = ' ';
        if (c >= 'A' && c <= 'Z') c += 32;
        if (c >= 0x410 && c <= 0x42F) c += 32;
        if (c == 0x401 || c == 0x451) c = 0x435;
        const bool digit = c >= '0' && c <= '9';
        if (!digit && !(c >= 'a' && c <= 'z') && !(c >= 0x430 && c <= 0x44F)) { p += k; if (w.n) return true; continue; }
        p += k;
        if (digit) w.digit = true;
        if (w.n < LETTERS) w.c[w.n++] = (uint16_t)c;
    }
    return w.n > 0;
}
// Is it one of these? "погод*" is a beginning.
bool in(const Word &w, const char *list) {
    const char *p = list, *end = list + strlen(list);
    while (p < end) {
        const char *q = p;
        while (q < end && *q != ' ') q++;
        const bool open = q > p && q[-1] == '*';
        const char *a = p;
        Word x;
        if (next(a, open ? q - 1 : q, x) && (open ? w.n >= x.n : w.n == x.n) && !memcmp(w.c, x.c, x.n * sizeof x.c[0])) return true;
        p = q + (q < end);
    }
    return false;
}
// The same word in another case: ключи, ключами.
bool same(const Word &a, const Word &b) {
    const int lo = a.n < b.n ? a.n : b.n, hi = a.n < b.n ? b.n : a.n;
    int k = 0;
    while (k < lo && a.c[k] == b.c[k]) k++;
    if (a.digit || b.digit) return k == hi;
    return hi - lo <= 3 && k >= (lo - 2 > 3 ? lo - 2 : 3);
}

const char *const POLITE = "а и ну же ка мне нам скажи скажите подскажи подскажите назови напомни пожалуйста привет сейчас ты знаешь помнишь есть ли это там";
const char *const SMALL = "в во на с со за к ко о об у по от до из для под при мой моя мое мои моего моей моих моему моим нас меня наш наша наше наши "
                          "нашего нашей наших он она оно они был была были быть находится находятся лежит лежат стоит стоят зовут звать называется такой такая такое такие";

struct Out {
    char *p; size_t cap, n;
    void add(const char *f, ...) __attribute__((format(printf, 2, 3))) {
        va_list v; va_start(v, f);
        const int k = vsnprintf(p + n, cap - n, f, v);
        va_end(v);
        if (k > 0) n = n + (size_t)k < cap ? n + (size_t)k : cap - 1;
    }
    void num(float v, int prec) {                   // 23,4: a comma, as it is written in Russian
        const size_t at = n;
        add("%.*f", prec, (double)v);
        for (size_t i = at; i < n; i++) if (p[i] == '.') p[i] = ',';
    }
};

enum { TIME = 1, DATE = 2, TEMP = 4, HUM = 8, PRESS = 16, AIR = 32, ALL = 64 };

size_t readings(const Word *w, int n, const QuickNow &now, char *buf, size_t cap) {
    unsigned what = 0;
    bool room = false, street = false, day = false, week = false, today = false;
    for (int i = 0; i < n; i++) {
        const Word &x = w[i];
        if (in(x, "время времени час часов часа")) what |= TIME;
        else if (in(x, "число дата дату")) what |= DATE;
        else if (in(x, "день")) day = true;
        else if (in(x, "недели")) week = true;
        else if (in(x, "сегодня")) today = true;
        else if (in(x, "температур* градус*")) what |= TEMP;
        else if (in(x, "влажност*")) what |= HUM;
        else if (in(x, "давлени*")) what |= PRESS;
        else if (in(x, "воздух* качеств* чистот*")) what |= AIR;
        else if (in(x, "климат* погод* показани* датчик*")) what |= ALL;
        else if (in(x, "комнат* дома доме здесь внутри помещени* квартир*")) room = true;
        else if (in(x, "улице снаружи окном")) street = true;
        else if (!in(x, POLITE) && !in(x, "какая какой какое какие каков какова каково который сколько что как в на за у нас меня")) return 0;
    }
    if (day && (week || today)) what |= DATE;
    else if (day || week) return 0;
    Out o = {buf, cap, 0};
    if (what & (TIME | DATE)) {
        static const char *const M[] = {"января", "февраля", "марта", "апреля", "мая", "июня", "июля", "августа", "сентября", "октября", "ноября", "декабря"};
        static const char *const D[] = {"воскресенье", "понедельник", "вторник", "среда", "четверг", "пятница", "суббота"};
        if ((what & ~(unsigned)(TIME | DATE)) || room || street || !now.year || now.month < 1 || now.month > 12) return 0;
        if (what & TIME) o.add("Сейчас %d:%02d. ", now.hour, now.minute);
        if (what & DATE) o.add("Сегодня %s, %d %s %d года.", D[((now.weekday % 7) + 7) % 7], now.day, M[now.month - 1], now.year);
        while (o.n && buf[o.n - 1] == ' ') buf[--o.n] = 0;
        return o.n;
    }
    if (!what) return 0;
    if (street) {                                    // the forecast and the street's air are Claude's
        if (room || what != TEMP || isnan(now.out_c)) return 0;
        o.add("На улице "); o.num(now.out_c, 0); o.add(" °C.");
        return o.n;
    }
    if ((what & ALL) && !room) return 0;             // "какая погода" alone is about the street
    if (what & ALL) what |= TEMP | HUM | PRESS | AIR;
    // One of the things asked for is not known: Claude will say why.
    const bool all = what & ALL;
    if (((what & TEMP) && isnan(now.room_c)) || ((what & HUM) && isnan(now.room_rh) && !all) ||
        ((what & PRESS) && isnan(now.room_hpa) && !all) || ((what & AIR) && isnan(now.room_air) && !all)) return 0;
    o.add("В комнате");
    const char *sep = " ";
    if (what & TEMP) { o.add("%s", sep); o.num(now.room_c, 1); o.add(" °C"); sep = ", "; }
    if ((what & HUM) && !isnan(now.room_rh)) { o.add("%sвлажность ", sep); o.num(now.room_rh, 0); o.add("%%"); sep = ", "; }
    if ((what & PRESS) && !isnan(now.room_hpa)) { o.add("%sдавление ", sep); o.num(now.room_hpa * 0.750062f, 0); o.add(" мм рт. ст."); sep = ", "; }
    if ((what & AIR) && !isnan(now.room_air)) {
        const float a = now.room_air;
        o.add("%sвоздух %s: ", sep, a >= 80 ? "чистый" : a >= 60 ? "хороший" : a >= 35 ? "так себе" : "тяжёлый, пора проветрить");
        o.num(a, 0); o.add(" из 100");
    }
    if ((what & TEMP) && !room && what == TEMP && !isnan(now.out_c)) { o.add(", на улице "); o.num(now.out_c, 0); o.add(" °C"); }
    if (buf[o.n - 1] != '.') o.add(".");
    return o.n;
}

size_t from_notes(const Word *w, int n, const char *notes, size_t len, char *buf, size_t cap) {
    enum { NONE, WHERE, WHO, WHEN, MANY } ask = NONE;
    int need[WORDS], k = 0;
    for (int i = 0; i < n; i++) {
        const Word &x = w[i];
        const bool open = ask == NONE;
        if (open && in(x, "где куда")) ask = WHERE;
        else if (open && in(x, "кто")) ask = WHO;
        else if (open && in(x, "когда")) ask = WHEN;
        else if (open && in(x, "сколько")) ask = MANY;
        else if (open && in(x, "как") && i + 1 < n && in(w[i + 1], "зовут")) ask = WHO;
        else if (!in(x, POLITE) && !in(x, SMALL)) need[k++] = i;
    }
    if (ask == NONE || !k) return 0;
    const char *found = nullptr;
    size_t foundN = 0;
    for (const char *p = notes, *end = notes + len; p < end;) {
        const char *e = (const char *)memchr(p, '\n', (size_t)(end - p));
        if (!e) e = end;
        const char *t = nullptr, *x = nullptr;        // the raw text between the quotes; a \" inside ends the search for a plain note
        for (const char *q = p; q + 5 < e; q++) {
            if (!t && !memcmp(q, "\"t\":\"", 5)) t = q + 5;
            if (!memcmp(q, "\"x\":\"", 5)) { x = q + 5; break; }
        }
        const char *stop = x ? (const char *)memchr(x, '"', (size_t)(e - x)) : nullptr;
        p = e + 1;
        if (!stop || memchr(x, '\\', (size_t)(stop - x)) || (t && !strncmp(t, "правил", 12))) continue;
        bool hit[WORDS] = {}, place = false, date = false, digit = false;
        Word y;
        for (const char *q = x; next(q, stop, y);) {
            for (int i = 0; i < k; i++) hit[i] |= same(w[need[i]], y);
            place |= in(y, "в во на под над за у возле около рядом между внутри лежит лежат стоит стоят висит хранит* хранятся");
            digit |= y.digit;
            date |= y.digit || in(y, "январ* феврал* март* апрел* мая май июн* июл* август* сентябр* октябр* ноябр* декабр* понедельник* вторник* сред* "
                                     "четверг* пятниц* суббот* воскресен*");
        }
        bool all = true;
        for (int i = 0; i < k; i++) all &= hit[i];
        if (!all) continue;
        if (found) return 0;                          // two notes speak of it: which one is right is not for here
        if ((ask == WHERE && !place) || (ask == WHEN && !date) || (ask == MANY && !digit)) return 0;
        found = x; foundN = (size_t)(stop - x);
    }
    if (!found || foundN + 32 > cap) return 0;
    Out o = {buf, cap, 0};
    o.add("Записано: %.*s", (int)foundN, found);
    if (o.n && !strchr(".!?", buf[o.n - 1])) o.add(".");
    return o.n;
}
}  // namespace

size_t quick_answer(const char *question, const QuickNow &now, const char *notes, size_t len, char *out, size_t cap) {
    Word w[WORDS], x;
    int n = 0;
    if (cap) out[0] = 0;
    if (cap < 64) return 0;
    for (const char *p = question, *end = p + strlen(p); next(p, end, x);) { if (n == WORDS) return 0; w[n++] = x; }
    if (!n) return 0;
    size_t k = readings(w, n, now, out, cap);
    if (!k && notes && len) k = from_notes(w, n, notes, len, out, cap);
    if (!k) out[0] = 0;
    return k;
}

bool quick_light(const char *q, QuickLight &o) {
    static const struct { const char *words; int rgb; } COLOURS[] = {
        {"красн*", 0xFF0000}, {"оранжев*", 0xFF6A00}, {"желт*", 0xFFC800}, {"зелен*", 0x00FF20}, {"голуб*", 0x20B0FF}, {"бирюзов*", 0x00FFC0},
        {"син*", 0x0020FF}, {"фиолетов*", 0xB000FF}, {"сиренев*", 0xB060FF}, {"розов*", 0xFF3080}, {"бел*", 0xFFFFFF}, {"тепл*", 0xFFC87F}, {"холодн*", 0xC8DCFF}};
    static const struct { const char *words, *effect; } EFFECTS[] = {
        {"радуг* радужн*", "rainbow"}, {"огонь огня огнем пламя", "fire"}, {"камин*", "fireplace"}, {"телевизор*", "tv"}, {"матриц*", "matrix"}, {"фейерверк* салют*", "fireworks"},
        {"громкост*", "vu"}, {"центр*", "center"}, {"удар*", "beats"}, {"окружающ* экран*", "screen"}, {"цветомузык*", "flow"}, {"комет*", "comet"}, {"мерцан* мерцай* звезд*", "twinkle"},
        {"дыши дыхан*", "breathe"}, {"волн*", "wave"}, {"музык*", "music"}};
    Word x;
    bool strip = false, off = false, percent = false, verb = false;
    int n = 0, number = -1, colours = 0, effects = 0;
    for (const char *p = q, *end = p + strlen(p); next(p, end, x); n++) {
        if (n == WORDS) return false;
        bool known = in(x, POLITE) || in(x, "на в под как цвет цветом цвета свет светом эффект режим яркость яркостью ровный ровно");
        if (in(x, "лент* подсветк* окружающ*")) known = strip = true;
        if (in(x, "включи включить зажги")) known = verb = o.on = true;
        if (in(x, "сделай поставь установи")) known = verb = true;
        if (in(x, "выключи выключить погаси потуши")) known = off = true;
        if (in(x, "ярче поярче")) { known = true; o.step += 20; }
        if (in(x, "тише темнее потемнее тусклее")) { known = true; o.step -= 20; }
        if (in(x, "процентов процента процент")) known = percent = true;
        if (x.digit) {
            if (number >= 0) return false;
            number = 0;
            for (int i = 0; i < x.n; i++) { if (x.c[i] < '0' || x.c[i] > '9' || number > 100) return false; number = number * 10 + x.c[i] - '0'; }
            known = true;
        }
        for (auto &c : COLOURS) if (in(x, c.words)) { known = true; o.rgb = c.rgb; colours++; }
        for (auto &e : EFFECTS) if (in(x, e.words)) { known = true; o.effect = e.effect; effects++; }
        if (!known) return false;
    }
    if (!strip || colours > 1 || effects > 1 || (off && (verb || colours || effects || o.step || number >= 0))) return false;
    if (off) { o.effect = "off"; return true; }
    if (number > 100 || number == 0 || (number > 0 && o.step)) return false;
    (void)percent;
    if (number > 0) o.bright = number;
    return o.on || colours || effects || o.step || number > 0;
}

bool quick_light_own(const char *q, const char *names, char *out, size_t cap) {
    Word w[WORDS], x;
    int n = 0;
    bool strip = false;
    for (const char *p = q, *end = p + strlen(p); next(p, end, x);) {
        if (n == WORDS) return false;
        if (in(x, "лент* подсветк*")) { strip = true; continue; }
        if (in(x, "включи включить зажги поставь запусти покажи эффект на и в во с") || in(x, POLITE)) continue;
        w[n++] = x;
    }
    if (!strip || !n) return false;
    const char *found = nullptr;
    size_t len = 0;
    for (const char *p = names; *p;) {
        const char *e = strchr(p, '\n');
        if (!e) e = p + strlen(p);
        int k = 0;
        bool all = true;
        for (const char *c = p; next(c, e, x);) {
            if (in(x, "на и в во с")) continue;
            bool hit = false;
            for (int i = 0; i < n; i++) hit |= same(w[i], x);
            all &= hit; k++;
        }
        if (all && k == n) { if (found) return false; found = p; len = (size_t)(e - p); }
        p = *e ? e + 1 : e;
    }
    if (!found || len >= cap) return false;
    memcpy(out, found, len); out[len] = 0;
    return true;
}

int quick_mark(const char *q) {
    Word x;
    int n = 0, out = 0;
    for (const char *p = q, *end = p + strlen(p); next(p, end, x); n++) {
        if (n > 5) return 0;
        if (in(x, "ухожу ушел ушла уезжаю выхожу вышел вышла")) { if (out) return 0; out = -1; }
        else if (in(x, "вернулся вернулась пришел пришла приехал приехала")) { if (out) return 0; out = 1; }
        else if (!in(x, "я уже все привет пока домой из дома") && !in(x, POLITE)) return 0;
    }
    return out;
}
}  // namespace orc
