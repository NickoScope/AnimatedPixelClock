// See tasks.h.
#include "tasks.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace orc {
Readings::Readings() : sunrise(-1), sunset(-1) { for (float &x : v) x = NAN; }

namespace {
const char *const WHEN[] = {"once", "daily", "every", "monthly", "yearly", "sunrise", "sunset", "if", "cron"};
const char *const ACT[]  = {"say", "alarm", "timer", "brief", "climate", "show", "light", "screen", "health", "backup", "api", "ask", "sound", "brightness"};
const char *const WHAT[] = {"room_c", "room_rh", "air", "press", "out_c", "rain_now", "rain_soon", "min_next", "api"};
const char *const WHAT_RU[] = {"температура в комнате", "влажность в комнате", "чистота воздуха", "давление", "температура на улице",
                               "дождь сейчас", "осадки завтра, мм", "минимум ночью и завтра", "показатель"};
const char *const MONTH[] = {"января", "февраля", "марта", "апреля", "мая", "июня", "июля", "августа", "сентября", "октября", "ноября", "декабря"};
const char *const DAY_AT[] = {"по понедельникам", "по вторникам", "по средам", "по четвергам", "по пятницам", "по субботам", "по воскресеньям"};
const char *const DAY_SHORT[] = {"пн", "вт", "ср", "чт", "пт", "сб", "вс"};

template <int N> int index_of(Span v, const char *const (&list)[N]) { for (int i = 0; i < N; i++) if (json_is(v, list[i])) return i; return -1; }
float number(Span v, float none) {
    char t[32];
    if (!v.ok() || v.n >= sizeof t || v.p[0] == '"' || v.p[0] == 'n') return none;
    memcpy(t, v.p, v.n); t[v.n] = 0;
    return (float)atof(t);
}
bool truth(Span v, bool none) { return v.ok() ? v.p[0] == 't' : none; }
// "HH:MM"; -1: it is something else.
int clock_of(Span v) {
    char t[8];
    if (!v.ok() || v.n < 6 || v.n > 7 || v.p[0] != '"') return -1;
    memcpy(t, v.p + 1, v.n - 2); t[v.n - 2] = 0;
    int h, m;
    return sscanf(t, "%d:%d", &h, &m) == 2 && h >= 0 && h < 24 && m >= 0 && m < 60 ? h * 60 + m : -1;
}
template <size_t N> bool text_of(MemPool &m, Span v, char (&d)[N]) {
    d[0] = 0;
    if (!v.ok()) return true;
    Buf b(m);
    if (!json_str(v, b) || b.bad() || b.size() >= N) return false;
    for (size_t i = 0; i < b.size(); i++) d[i] = (unsigned char)b.c_str()[i] < 0x20 ? ' ' : b.c_str()[i];
    d[b.size()] = 0;
    return true;
}
int last_day(int year, int month) {                                 // month 1..12
    static const uint8_t n[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return n[month - 1] + (month == 2 && year % 4 == 0 && (year % 100 != 0 || year % 400 == 0));
}
time_t make(int year, int month, int day, int minute) {             // mktime puts days past the month's end right
    struct tm t;
    memset(&t, 0, sizeof t);
    t.tm_year = year - 1900; t.tm_mon = month - 1; t.tm_mday = day; t.tm_hour = minute / 60; t.tm_min = minute % 60; t.tm_isdst = -1;
    return mktime(&t);
}
struct tm local(time_t t) { struct tm l; localtime_r(&t, &l); return l; }
void hhmm(Buf &o, int minute) { char t[8]; snprintf(t, sizeof t, "%02d:%02d", minute / 60 % 24, minute % 60); o.put(t); }
void put_float(Buf &o, float v) { char t[24]; snprintf(t, sizeof t, "%g", (double)v); o.put(t); }
}  // namespace

const char *what_name(What w) { return WHAT_RU[(int)w < (int)What::COUNT ? (int)w : 0]; }

time_t task_next(const Task &t, time_t after, int sun) {
    const struct tm a = local(after);
    const int y = a.tm_year + 1900, mo = a.tm_mon + 1;
    switch (t.when) {
    case When::Once: return make(t.year, t.month, t.day, t.at) + t.sec;
    case When::Sunrise: case When::Sunset: case When::Daily: {
        int at = t.at;
        if (t.when != When::Daily) { if (sun < 0) return 0; at = sun + t.shift; at = at < 0 ? 0 : at > 1439 ? 1439 : at; }
        for (int d = 0; d < 8; d++) {
            const time_t x = make(y, mo, a.tm_mday + d, at);
            if (x > after && t.days >> ((local(x).tm_wday + 6) % 7) & 1) return x;
        }
        return 0;
    }
    case When::Every: {
        if (!t.every) return 0;
        const int from = t.at == t.to ? 0 : t.at, to = t.at == t.to ? 1439 : t.to;
        for (int d = -1; d < 9; d++) {                              // a window may run over midnight: it is its first day's
            const time_t start = make(y, mo, a.tm_mday + d, from), end = make(y, mo, a.tm_mday + d + (to < from), to);
            if (!(t.days >> ((local(start).tm_wday + 6) % 7) & 1) || end <= after) continue;
            const time_t k = after < start ? 0 : (after - start) / (t.every * 60) + 1, x = start + k * t.every * 60;
            if (x <= end) return x;
        }
        return 0;
    }
    case When::Monthly:
        for (int m = 0; m < 3; m++) {
            const int mm = (mo - 1 + m) % 12 + 1, yy = y + (mo - 1 + m) / 12, last = last_day(yy, mm);
            const time_t x = make(yy, mm, t.day > last ? last : t.day, t.at);
            if (x > after) return x;
        }
        return 0;
    case When::Yearly:
        for (int k = 0; k < 2; k++) {
            const int last = last_day(y + k, t.month);
            const time_t x = make(y + k, t.month, t.day > last ? last : t.day, t.at);
            if (x > after) return x;
        }
        return 0;
    case When::Cron:
        for (int d = 0; d < 366 * 5; d++) {                         // 29 February on a Monday may be years ahead
            const time_t noon = make(y, mo, a.tm_mday + d, 720);
            const struct tm l = local(noon);
            const bool dom = t.cdom >> l.tm_mday & 1, dow = t.cdow >> l.tm_wday & 1;
            if (!(t.cmon >> (l.tm_mon + 1) & 1) || !(t.ceither ? dom || dow : dom && dow)) continue;
            for (int h = 0; h < 24; h++) {
                if (!(t.chour >> h & 1)) continue;
                for (int m = 0; m < 60; m++) {
                    if (!(t.cmin >> m & 1)) continue;
                    const time_t x = make(l.tm_year + 1900, l.tm_mon + 1, l.tm_mday, h * 60 + m);
                    if (x > after) return x;
                }
            }
        }
        return 0;
    case When::If: break;
    }
    return 0;
}

// A field of a cron line: *, 5, 1-5, */10, 8-18/2, mon,wed and lists of them.
static bool cron_field(const char *&p, int lo, int hi, const char *names, uint64_t &mask, bool &star) {
    mask = 0; star = *p == '*';
    auto value = [&](int &v) {
        if (*p >= '0' && *p <= '9') { v = 0; int n = 0; while (*p >= '0' && *p <= '9' && n++ < 3) v = v * 10 + (*p++ - '0'); return true; }
        for (int i = 0; names && names[i * 3]; i++) {
            bool same = true;
            for (int k = 0; k < 3; k++) same = same && (p[k] | 32) == names[i * 3 + k];
            if (same) { p += 3; v = lo + i; return true; }
        }
        return false;
    };
    for (;;) {
        int a, b, step = 1;
        if (*p == '*') { p++; a = lo; b = hi; }
        else { if (!value(a)) return false; b = a; if (*p == '-') { p++; if (!value(b)) return false; } else if (*p == '/') b = hi; }
        if (*p == '/') { p++; if (!value(step) || step < 1) return false; }
        if (a < lo || b > hi || a > b) return false;
        for (int v = a; v <= b; v += step) mask |= (uint64_t)1 << v;
        if (*p != ',') break;
        p++;
    }
    return *p == 0 || *p == ' ';
}
bool task_cron(const char *line, Task &t) {
    static const struct { const char *n, *l; } NICK[] = {{"@yearly", "0 0 1 1 *"}, {"@annually", "0 0 1 1 *"}, {"@monthly", "0 0 1 * *"}, {"@weekly", "0 0 * * 0"}, {"@daily", "0 0 * * *"}, {"@midnight", "0 0 * * *"}, {"@hourly", "0 * * * *"}};
    const char *p = line;
    while (*p == ' ') p++;
    for (auto &n : NICK) if (!strcmp(p, n.n)) p = n.l;
    static const struct { int lo, hi; const char *names; } F[5] = {{0, 59, nullptr}, {0, 23, nullptr}, {1, 31, nullptr}, {1, 12, "janfebmaraprmayjunjulaugsepoctnovdec"}, {0, 7, "sunmontuewedthufrisat"}};
    uint64_t m[5]; bool star[5];
    for (int i = 0; i < 5; i++) { if (!cron_field(p, F[i].lo, F[i].hi, F[i].names, m[i], star[i])) return false; while (*p == ' ') p++; if (!*p && i < 4) return false; }
    if (*p) return false;
    t.cmin = m[0]; t.chour = (uint32_t)m[1]; t.cdom = (uint32_t)m[2]; t.cmon = (uint16_t)m[3];
    t.cdow = (uint8_t)((m[4] | m[4] >> 7) & 0x7F);                  // 7 is Sunday too
    t.ceither = !star[2] && !star[4];                               // crontab(5): both days given, either will do
    return true;
}

// ------------------------------------------------------------ the JSON
bool task_read(MemPool &m, Span j, Task &t, time_t now, const char *&err) {
    memset(&t, 0, sizeof t);
    err = "это не задание: нужен объект с полями when и steps";
    if (!j.ok() || !json_valid(j.p, j.n) || j.p[0] != '{') return false;
    t.id = (uint16_t)json_int(json_get(j, "id"), 0);
    t.on = truth(json_get(j, "on"), true);
    if (!text_of(m, json_get(j, "name"), t.name)) { err = "name длиннее 60 байт"; return false; }
    const Span in = json_get(j, "in");
    const int w = index_of(json_get(j, "when"), WHEN);
    if (w < 0 && !in.ok()) { err = "when: once, daily, every, monthly, yearly, sunrise, sunset, if или cron"; return false; }
    t.when = w < 0 ? When::Once : (When)w;
    t.days = 0x7F;
    const Span days = json_get(j, "days");
    if (days.ok() && days.n > 2) {
        t.days = 0;
        for (size_t i = 1; i + 1 < days.n; i++) if (days.p[i] >= '1' && days.p[i] <= '7') t.days |= (uint8_t)(1 << (days.p[i] - '1'));
        if (!t.days) { err = "days: цифры от 1 (понедельник) до 7 (воскресенье)"; return false; }
    }
    const int at = clock_of(json_get(j, "at")), to = clock_of(json_get(j, "to"));
    t.at = (uint16_t)(at < 0 ? 0 : at); t.to = (uint16_t)(to < 0 ? (at < 0 ? 0 : 1439) : to);
    if (at < 0 && !in.ok() && (t.when == When::Daily || t.when == When::Monthly || t.when == When::Yearly || t.when == When::Once)) { err = "нужно время: at ЧЧ:ММ"; return false; }
    t.shift = (int16_t)json_int(json_get(j, "shift"), 0);
    if (t.shift < -720 || t.shift > 720) { err = "shift: от -720 до 720 минут"; return false; }
    t.day = (uint8_t)json_int(json_get(j, "day"), 0); t.month = (uint8_t)json_int(json_get(j, "month"), 0);
    if ((t.when == When::Monthly || t.when == When::Yearly) && (t.day < 1 || t.day > 31)) { err = "day: от 1 до 31"; return false; }
    if (t.when == When::Yearly && (t.month < 1 || t.month > 12)) { err = "month: от 1 до 12"; return false; }
    if (t.when == When::Once) {
        int y = 0, mo = 0, d = 0;
        const Span date = json_get(j, "date");
        const long left = json_int(in, -1);
        if (in.ok()) {
            if (left < 1 || left > 525600) { err = "in: через сколько минут, от 1 до 525600"; return false; }
            const struct tm l = local(now + left * 60);
            y = l.tm_year + 1900; mo = l.tm_mon + 1; d = l.tm_mday; t.at = (uint16_t)(l.tm_hour * 60 + l.tm_min); t.sec = (uint8_t)l.tm_sec;
        } else if (date.ok() && date.n == 12) sscanf(date.p + 1, "%d-%d-%d", &y, &mo, &d);
        else if (!date.ok()) {                                       // today, or tomorrow if the time has passed
            const struct tm l = local(now), n = local(now + 86400);
            const bool past = make(l.tm_year + 1900, l.tm_mon + 1, l.tm_mday, t.at) <= now;
            y = (past ? n : l).tm_year + 1900; mo = (past ? n : l).tm_mon + 1; d = (past ? n : l).tm_mday;
        }
        if (y < 2026 || y > 2099 || mo < 1 || mo > 12 || d < 1 || d > last_day(y, mo)) { err = "date: ГГГГ-ММ-ДД"; return false; }
        t.year = (uint16_t)y; t.month = (uint8_t)mo; t.day = (uint8_t)d;
        if (!in.ok()) { const int k = json_int(json_get(j, "sec"), 0); t.sec = (uint8_t)(k > 0 && k < 60 ? k : 0); }
        if (!t.id && make(y, mo, d, t.at) < now - 90) { err = "это время уже прошло"; return false; }
    }
    if (t.when == When::Cron) {
        if (!text_of(m, json_get(j, "cron"), t.cron) || !task_cron(t.cron, t)) { err = "cron: пять полей, например 0 9 * * 1-5"; return false; }
        if (!task_next(t, now ? now : 1800000000, -1)) { err = "такого дня по этой строке cron не бывает"; return false; }
    }
    { const int l = json_int(json_get(j, "late"), 0); if (l < 0 || l > 10080) { err = "late: от 0 до 10080 минут"; return false; } t.late = (uint16_t)l; }
    if (t.when == When::Every) {
        const int e = json_int(json_get(j, "every"), 0);
        if (e < 1 || e > 1440) { err = "every: от 1 до 1440 минут"; return false; }
        t.every = (uint16_t)e;
    }
    if (t.when == When::If) {
        const int k = index_of(json_get(j, "what"), WHAT);
        if (k < 0) { err = "what: room_c, room_rh, air, press, out_c, rain_now, rain_soon, min_next или api"; return false; }
        t.what = (What)k;
        const float a = number(json_get(j, "above"), NAN), b = number(json_get(j, "below"), NAN);
        if (isnan(a) == isnan(b)) { err = "нужно одно из двух: above или below"; return false; }
        t.above = !isnan(a); t.than = t.above ? a : b;
        if (!text_of(m, json_get(j, "source"), t.source)) { err = "source длиннее 20 знаков"; return false; }
        if (t.what == What::Api && !t.source[0]) { err = "для what api нужен source: имя подключённого API"; return false; }
        const int hold = json_int(json_get(j, "hold"), 3), again = json_int(json_get(j, "again"), 180);
        if (hold < 0 || hold > 1440 || again < 5 || again > 10080) { err = "hold: 0-1440 минут, again: 5-10080 минут"; return false; }
        t.hold = (uint16_t)hold; t.again = (uint16_t)again;
    }
    const Span steps = json_get(j, "steps");
    if (!steps.ok() || steps.p[0] != '[') { err = "нужен массив steps"; return false; }
    for (JsonIter it(steps); it.next();) {
        if (t.nsteps == Task::STEPS) { err = "шагов не больше четырёх"; return false; }
        Step &s = t.steps[t.nsteps++];
        const int k = index_of(json_get(it.val, "do"), ACT);
        if (k < 0) { err = "do: say, alarm, timer, brief, climate, show, light, screen, brightness, sound, health, backup, api или ask"; return false; }
        s.act = (Act)k;
        s.on = truth(json_get(it.val, "on"), true);
        const int min = json_int(json_get(it.val, "minutes"), s.act == Act::Climate ? 24 : s.act == Act::Show || s.act == Act::Light ? 10 : 0);
        s.minutes = (uint16_t)(min < 0 ? 0 : min > 1440 ? 1440 : min);
        if (!text_of(m, json_get(it.val, "text"), s.text)) { err = "text шага длиннее 600 байт"; return false; }
        if (!text_of(m, json_get(it.val, "name"), s.name)) { err = "name шага длиннее 38 байт"; return false; }
        if (!text_of(m, json_get(it.val, "color"), s.color)) { err = "color: #RRGGBB"; return false; }
        if ((s.act == Act::Say || s.act == Act::Ask) && !s.text[0]) { err = "шагу say и ask нужен text"; return false; }
        if ((s.act == Act::Show || s.act == Act::Api || s.act == Act::Sound) && !s.name[0]) { err = "шагу show, api и sound нужен name"; return false; }
        if (s.act == Act::Bright) {
            const int v = json_int(json_get(it.val, "value"), 0);
            if (v < 1 || v > 100) { err = "шагу brightness нужен value от 1 до 100"; return false; }
            s.value = (uint8_t)v;
        }
        if (s.act == Act::Light && !s.name[0] && !s.color[0]) { err = "шагу light нужен name или color"; return false; }
    }
    if (!t.nsteps) { err = "steps пуст: что делать?"; return false; }
    if (t.paid()) {
        if (t.when == When::Every && t.every < 60) { err = "платное дело: не чаще раза в час"; return false; }
        if (t.when == When::Cron) {                                  // the next few must be an hour apart
            time_t x = now ? now : 1800000000;
            for (int i = 0; i < 26; i++) { const time_t y = task_next(t, x, -1); if (!y) break; if (i && y - x < 3600) { err = "платное дело: не чаще раза в час"; return false; } x = y; }
        }
        if (t.when == When::If && t.again < 60) { err = "платное дело: again не меньше 60 минут"; return false; }
    }
    if (!t.name[0]) {                                                // the words themselves, cut at a letter
        const char *n = t.steps[0].text[0] ? t.steps[0].text : t.steps[0].act == Act::Brief ? "Сводка" : t.steps[0].act == Act::Climate ? "График климата" :
                        t.steps[0].act == Act::Health ? "Проверка панели" : t.steps[0].act == Act::Backup ? "Копия настроек" : t.steps[0].act == Act::Bright ? "Яркость" : t.steps[0].name[0] ? t.steps[0].name : "Дело";
        size_t k = strlen(n);
        if (k > sizeof t.name - 1) { k = sizeof t.name - 1; while (k && ((unsigned char)n[k] & 0xC0) == 0x80) k--; }
        memcpy(t.name, n, k); t.name[k] = 0;
    }
    t.made = (int64_t)number(json_get(j, "made"), 0); t.last = 0;
    { const Span a = json_get(j, "made"), b = json_get(j, "last"); if (a.ok()) t.made = strtoll(a.p, nullptr, 10); if (b.ok()) t.last = strtoll(b.p, nullptr, 10); }
    t.runs = (uint32_t)json_int(json_get(j, "runs"), 0);
    t.usd = number(json_get(j, "usd"), 0);
    err = nullptr;
    return true;
}

void task_write(const Task &t, Buf &o, bool story) {
    char b[48];
    o.put("{\"id\":"); o.put_u32(t.id); o.put(",\"on\":"); o.put(t.on ? "true" : "false"); o.put(",\"name\":"); o.put_jstr(t.name);
    o.put(",\"when\":\""); o.put(WHEN[(int)t.when]); o.putc('"');
    if (t.when == When::Cron) { o.put(",\"cron\":"); o.put_jstr(t.cron); }
    if (t.late) { o.put(",\"late\":"); o.put_u32(t.late); }
    if (t.when != When::If && t.when != When::Sunrise && t.when != When::Sunset && t.when != When::Cron) { o.put(",\"at\":\""); hhmm(o, t.at); o.putc('"'); }
    if (t.when == When::Every) { o.put(",\"to\":\""); hhmm(o, t.to); o.put("\",\"every\":"); o.put_u32(t.every); }
    if (t.when == When::Once) { snprintf(b, sizeof b, ",\"date\":\"%04u-%02u-%02u\"", (unsigned)t.year, (unsigned)t.month, (unsigned)t.day); o.put(b); if (t.sec) { o.put(",\"sec\":"); o.put_u32(t.sec); } }
    if (t.when == When::Monthly || t.when == When::Yearly) { o.put(",\"day\":"); o.put_u32(t.day); }
    if (t.when == When::Yearly) { o.put(",\"month\":"); o.put_u32(t.month); }
    if (t.when == When::Sunrise || t.when == When::Sunset) { o.put(",\"shift\":"); o.put_i32(t.shift); }
    if (t.when == When::If) {
        o.put(",\"what\":\""); o.put(WHAT[(int)t.what]); o.put(t.above ? "\",\"above\":" : "\",\"below\":"); put_float(o, t.than);
        if (t.source[0]) { o.put(",\"source\":"); o.put_jstr(t.source); }
        o.put(",\"hold\":"); o.put_u32(t.hold); o.put(",\"again\":"); o.put_u32(t.again);
    }
    if (t.days != 0x7F) { o.put(",\"days\":\""); for (int i = 0; i < 7; i++) if (t.days >> i & 1) o.putc((char)('1' + i)); o.putc('"'); }
    o.put(",\"steps\":[");
    for (int i = 0; i < t.nsteps; i++) {
        const Step &s = t.steps[i];
        if (i) o.putc(',');
        o.put("{\"do\":\""); o.put(ACT[(int)s.act]); o.putc('"');
        if (s.text[0]) { o.put(",\"text\":"); o.put_jstr(s.text); }
        if (s.name[0]) { o.put(",\"name\":"); o.put_jstr(s.name); }
        if (s.color[0]) { o.put(",\"color\":"); o.put_jstr(s.color); }
        if (s.act == Act::Show || s.act == Act::Light || s.act == Act::Climate) { o.put(",\"minutes\":"); o.put_u32(s.minutes); }
        if (s.act == Act::Bright) { o.put(",\"value\":"); o.put_u32(s.value); }
        if (s.act == Act::Screen) o.put(s.on ? ",\"on\":true" : ",\"on\":false");
        o.putc('}');
    }
    o.putc(']');
    if (story) {
        snprintf(b, sizeof b, ",\"made\":%lld,\"last\":%lld", (long long)t.made, (long long)t.last); o.put(b);
        o.put(",\"runs\":"); o.put_u32(t.runs); snprintf(b, sizeof b, ",\"usd\":%.4f", (double)t.usd); o.put(b);
    }
    o.putc('}');
}

// ------------------------------------------------------------ in words
static void put_days(Buf &o, uint8_t d) {
    if (d == 0x7F) { o.put("каждый день"); return; }
    if (d == 0x1F) { o.put("по будням"); return; }
    if (d == 0x60) { o.put("по выходным"); return; }
    int n = 0;
    for (int i = 0; i < 7; i++) n += d >> i & 1;
    bool first = true;
    for (int i = 0; i < 7; i++) if (d >> i & 1) { if (!first) o.put(", "); first = false; o.put(n == 1 ? DAY_AT[i] : DAY_SHORT[i]); }
}
static void put_span(Buf &o, int min) {
    if (min % 1440 == 0) { o.put_i32(min / 1440); o.put(" сут"); } else if (min % 60 == 0) { o.put_i32(min / 60); o.put(" ч"); } else { o.put_i32(min); o.put(" мин"); }
}
void task_when(const Task &t, Buf &o) {
    switch (t.when) {
    case When::Once: o.put_u32(t.day); o.putc(' '); o.put(MONTH[(t.month + 11) % 12]); o.put(" в "); hhmm(o, t.at); break;
    case When::Daily: put_days(o, t.days); o.put(" в "); hhmm(o, t.at); break;
    case When::Every: o.put("каждые "); put_span(o, t.every); if (t.at != t.to) { o.put(" с "); hhmm(o, t.at); o.put(" до "); hhmm(o, t.to); } if (t.days != 0x7F) { o.put(", "); put_days(o, t.days); } break;
    case When::Monthly: o.put("каждый месяц "); o.put_u32(t.day); o.put(" числа в "); hhmm(o, t.at); break;
    case When::Yearly: o.put("каждый год "); o.put_u32(t.day); o.putc(' '); o.put(MONTH[(t.month + 11) % 12]); o.put(" в "); hhmm(o, t.at); break;
    case When::Sunrise: case When::Sunset:
        if (t.shift) { o.put("за "); if (t.shift > 0) { o.truncate(o.size() - strlen("за ")); o.put("через "); } put_span(o, t.shift < 0 ? -t.shift : t.shift); o.putc(' '); }
        o.put(t.shift < 0 ? (t.when == When::Sunrise ? "до рассвета" : "до заката") : t.shift > 0 ? (t.when == When::Sunrise ? "после рассвета" : "после заката") : t.when == When::Sunrise ? "на рассвете" : "на закате");
        if (t.days != 0x7F) { o.put(", "); put_days(o, t.days); }
        break;
    case When::Cron: o.put("по расписанию cron "); o.put(t.cron); break;
    case When::If:
        o.put("когда "); o.put(t.what == What::Api ? t.source : what_name(t.what)); o.put(t.above ? " больше " : " меньше "); put_float(o, t.than);
        if (t.hold) { o.put(" дольше "); put_span(o, t.hold); }
        break;
    }
}
void task_what(const Task &t, Buf &o) {
    for (int i = 0; i < t.nsteps; i++) {
        const Step &s = t.steps[i];
        if (i) o.put(", затем ");
        switch (s.act) {
        case Act::Say:     o.put("напомнить: "); o.put(s.text); break;
        case Act::Alarm:   o.put("разбудить"); if (s.text[0]) { o.put(": "); o.put(s.text); } break;
        case Act::Timer:   o.put("таймер"); if (s.text[0]) { o.put(": "); o.put(s.text); } break;
        case Act::Brief:   o.put("показать сводку"); break;
        case Act::Climate: o.put("показать график климата за "); o.put_u32(s.minutes); o.put(" ч"); break;
        case Act::Show:    o.put("показать "); o.put(s.name); if (s.minutes) { o.put(" на "); put_span(o, s.minutes); } break;
        case Act::Light:   o.put("включить свет "); o.put(s.name[0] ? s.name : s.color); if (s.minutes) { o.put(" на "); put_span(o, s.minutes); } break;
        case Act::Screen:  o.put(s.on ? "включить экран" : "погасить экран"); break;
        case Act::Bright:  o.put("поставить яркость "); o.put_u32(s.value); o.put(" %"); break;
        case Act::Health:  o.put("проверить панель"); break;
        case Act::Backup:  o.put("сделать копию настроек"); break;
        case Act::Api:     o.put("узнать "); o.put(s.name); break;
        case Act::Sound:   o.put(!strcmp(s.name, "stop") ? "выключить звук" : "включить "); if (strcmp(s.name, "stop")) o.put(s.name); break;
        case Act::Ask:     o.put("спросить Claude: "); o.put(s.text); break;
        }
    }
}

// ------------------------------------------------------------ the list
Task *Tasks::find(uint16_t id) { for (int i = 0; i < n_; i++) if (t_[i].id == id) return t_ + i; return nullptr; }
Task *Tasks::put(const Task &t, time_t now) {
    Task *d = t.id ? find(t.id) : nullptr;
    if (!d) {
        if (n_ >= MAX) return nullptr;
        Task *p = (Task *)resize_(t_, (size_t)(n_ + 1) * sizeof(Task));
        if (!p) return nullptr;
        t_ = p; d = t_ + n_++;
        *d = t;
        if (!d->id) d->id = ++id_; else if (d->id > id_) id_ = d->id;
        if (!d->made) d->made = now;
    } else {
        const int64_t made = d->made; const uint32_t runs = d->runs; const float usd = d->usd;
        *d = t; d->made = made; d->runs = runs; d->usd = usd; d->last = now;      // from now on: an hour set back is not a missed one
    }
    d->next = d->since = 0; d->put_off = false;
    dirty = true;
    return d;
}
bool Tasks::remove(uint16_t id) {
    Task *t = find(id);
    if (!t) return false;
    memmove(t, t + 1, (size_t)(t_ + n_ - (t + 1)) * sizeof(Task));
    n_--; dirty = true;
    return true;
}
bool Tasks::load(MemPool &m, const char *j, size_t n) {
    n_ = 0; id_ = 0;
    if (!json_valid(j, n)) return false;
    const Span all(j, n), p = json_get(all, "purse");
    if (p.ok()) {
        purse.runs_max = (uint16_t)json_int(json_get(p, "runsMax"), purse.runs_max); purse.usd_max = number(json_get(p, "usdMax"), purse.usd_max);
        purse.runs = (uint16_t)json_int(json_get(p, "runs"), 0); purse.usd = number(json_get(p, "usd"), 0);
        purse.day = json_int(json_get(p, "day"), 0); purse.month = json_int(json_get(p, "month"), 0);
    }
    id_ = (uint16_t)json_int(json_get(all, "lastId"), 0);
    Task *t = (Task *)m.allocate(sizeof(Task));
    if (!t) return false;
    const Span l = json_get(all, "tasks");
    if (l.ok() && l.p[0] == '[') for (JsonIter it(l); it.next();) { const char *err; if (task_read(m, it.val, *t, 0, err) && t->id) { const int64_t last = t->last; Task *d = put(*t, 0); if (d) d->last = last; } }
    m.deallocate(t);
    dirty = false;
    return true;
}
void Tasks::save(MemPool &, Buf &o) const {
    char b[160];
    snprintf(b, sizeof b, "{\"purse\":{\"runsMax\":%u,\"usdMax\":%g,\"runs\":%u,\"usd\":%.4f,\"day\":%ld,\"month\":%ld},\"lastId\":%u,\"tasks\":[",
             (unsigned)purse.runs_max, (double)purse.usd_max, (unsigned)purse.runs, (double)purse.usd, (long)purse.day, (long)purse.month, (unsigned)id_);
    o.put(b);
    for (int i = 0; i < n_; i++) { if (i) o.put(",\n"); task_write(t_[i], o, true); }
    o.put("]}");
}
void Tasks::turn(time_t now) {
    const struct tm l = local(now);
    const int32_t d = l.tm_year * 366 + l.tm_yday, m = l.tm_year * 12 + l.tm_mon;
    if (d != purse.day) { purse.day = d; purse.runs = 0; dirty = true; }
    if (m != purse.month) { purse.month = m; purse.usd = 0; dirty = true; }
}
bool Tasks::may_pay(time_t now, const char *&why) {
    turn(now);
    if (purse.runs >= purse.runs_max) { why = "дневной предел платных дел"; return false; }
    if (purse.usd >= purse.usd_max) { why = "месячный предел расходов на дела"; return false; }
    why = nullptr;
    purse.runs++; dirty = true;                    // counted as it starts: a crash half way does not make it free
    return true;
}
void Tasks::paid(uint16_t id, float usd, time_t now) {
    turn(now);
    purse.usd += usd; dirty = true;
    if (Task *t = find(id)) t->usd += usd;
}

bool Tasks::tick(time_t now, const Readings &r, bool night, TaskRunner &go) {
    if (now < 1700000000) return false;            // no time yet
    turn(now);
    for (int i = 0; i < n_; i++) {
        Task &t = t_[i];
        if (!t.on) { t.next = 0; continue; }
        const bool wait = night && t.seen() && !t.wakes();
        if (t.when == When::If) {
            const float v = t.what == What::Api ? go.api(t.source) : r.v[(int)t.what];
            if (isnan(v) || (t.above ? v <= t.than : v >= t.than)) { t.since = 0; continue; }
            if (!t.since) t.since = now;
            if (wait || now - t.since < t.hold * 60 || (t.last && now - t.last < t.again * 60)) continue;
            t.last = now; t.runs++; dirty = true;
            go.run(t, 0);
            continue;
        }
        const int sun = t.when == When::Sunrise ? r.sunrise : t.when == When::Sunset ? r.sunset : -1;
        if (!t.next) { t.next = task_next(t, t.last ? t.last : t.made ? t.made : now, sun); if (!t.next) continue; }
        if (now < t.next) { if (t.next - now > 8 * 86400 + 90 && t.when != When::Once && t.when != When::Monthly && t.when != When::Yearly && t.when != When::Cron) t.next = 0; continue; }      // the clock was set back
        if (wait) { t.put_off = true; continue; }
        const int grace = t.late ? t.late : t.when == When::Once ? 1440 : t.put_off ? 720 : t.when == When::Every ? (t.every < 30 ? t.every : 30) : 30;
        if (now - t.next > (int64_t)grace * 60 && t.when != When::Once) {      // several were missed: the last of them, if it is not too old
            time_t x = task_next(t, now - grace * 60 - 1, sun);
            for (int k = 0; x && x <= now && k < 200; k++) { t.next = x; x = task_next(t, x, sun); }
        }
        const int64_t late = (now - t.next) / 60;
        const bool do_it = late <= grace;
        t.put_off = false; t.last = now; t.next = 0; dirty = true;
        if (do_it) t.runs++;
        if (t.when == When::Once) {                // done with: a copy goes, the row is free
            Task *c = (Task *)resize_(nullptr, sizeof(Task));
            if (!c) return dirty;
            *c = t;
            remove(t.id); i--;
            if (do_it) go.run(*c, (int)late);
            resize_(c, 0);
        } else if (do_it) go.run(t, (int)late);
    }
    return dirty;
}
}  // namespace orc
