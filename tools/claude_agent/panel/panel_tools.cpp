// Инструменты Оракула для панели 128x64. Взято из oracle_core v0.4 (orc_tools.cpp), другой только draw_scene:
// вместо BeamLua и луча здесь px-API панели. Ядро отмечает вызовы в массиве на 8 мест, больше 8 инструментов нельзя.
#include "orc_tools.h"
#include <math.h>
#include <stdio.h>

namespace orc {

static void num(Buf &o, const char *key, float v, int prec) {
    if (isnan(v) || isinf(v)) return;
    char t[48]; int k = snprintf(t, sizeof t, ",\"%s\":%.*f", key, prec, (double)v);
    if (k > 0 && k < (int)sizeof t) o.put(t, (size_t)k);
}
static void str(Buf &o, const char *key, const char *v) {
    if (!v[0]) return;
    o.put(",\""); o.put(key); o.put("\":"); o.put_jstr(v);
}
static const char *side(float deg) {
    static const char *const N[8] = { "север", "северо-восток", "восток", "юго-восток", "юг", "юго-запад", "запад", "северо-запад" };
    if (isnan(deg) || isinf(deg)) return "";
    int i = (int)floorf(fmodf(deg, 360.0f) / 45.0f + 0.5f);
    return N[((i % 8) + 8) % 8];
}

void put_snapshot(const Snapshot &s, Buf &o) {
    static const char *const WD[7] = { "воскресенье", "понедельник", "вторник", "среда", "четверг", "пятница", "суббота" };
    o.put("{\"время\":\"");
    if (s.year) {
        char t[64]; int k = snprintf(t, sizeof t, "%04d-%02d-%02d %02d:%02d\"", s.year, s.month, s.day, s.hour, s.minute);
        if (k > 0 && k < (int)sizeof t) o.put(t, (size_t)k);
        str(o, "день", WD[((s.weekday % 7) + 7) % 7]);
    } else o.put("неизвестно\"");
    str(o, "место", s.place);
    num(o, "на_улице_C", s.temp_c, 0); num(o, "ощущается_C", s.feels_c, 0);
    str(o, "небо", s.sky);
    num(o, "ветер_м_с", s.wind_ms, 0); num(o, "дождь_мм", s.rain_mm, 1);
    num(o, "в_комнате_C", s.room_c, 1); num(o, "влажность_комнаты_%", s.room_rh, 0);
    if (s.room_iaq >= 0) { o.put(",\"индекс_воздуха_комнаты_0_500\":"); o.put_i32(s.room_iaq); }
    if (s.playing) { str(o, "играет", s.track); str(o, "исполнитель", s.artist); }
    o.putc('}');
}

static bool t_aircraft(ToolCtx &c, Span, Buf &o) {
    Aircraft a[8]; uint32_t age = 0;
    int n = c.world.aircraft(a, 8, age, c.budget_ms);
    if (n < 0) { o.put("нет свежих данных о самолётах"); return false; }
    o.put("{\"возраст_данных_с\":"); o.put_u32(age); o.put(",\"самолёты\":[");
    for (int i = 0; i < n && i < 8; i++) {
        if (i) o.putc(',');
        o.put("{\"рейс\":"); o.put_jstr(a[i].callsign[0] ? a[i].callsign : "неизвестен");
        str(o, "страна_регистрации", a[i].country); num(o, "до_него_км", a[i].dist_km, 0); str(o, "где", side(a[i].bearing_deg));
        num(o, "высота_м", a[i].alt_m, 0); num(o, "скорость_км_ч", a[i].speed_kmh, 0); str(o, "летит_на", side(a[i].track_deg));
        o.putc('}');
    }
    o.put("]}");
    return true;
}
static bool t_ships(ToolCtx &c, Span, Buf &o) {
    Ship a[8]; uint32_t age = 0;
    int n = c.world.ships(a, 8, age, c.budget_ms);
    if (n < 0 || age > 600) { o.put("нет свежих данных о судах"); return false; }
    o.put("{\"возраст_данных_с\":"); o.put_u32(age); o.put(",\"суда\":[");
    for (int i = 0; i < n && i < 8; i++) {
        if (i) o.putc(',');
        o.put("{\"имя\":"); o.put_jstr(a[i].name[0] ? a[i].name : "неизвестно");
        str(o, "тип", a[i].type); num(o, "до_него_км", a[i].dist_km, 1); str(o, "где", side(a[i].bearing_deg));
        num(o, "скорость_узлов", a[i].speed_kn, 1); num(o, "длина_м", a[i].length_m, 0);
        o.putc('}');
    }
    o.put("]}");
    return true;
}
static bool t_air(ToolCtx &c, Span, Buf &o) {
    Air a; uint32_t age = 0;
    if (c.world.air(a, age, c.budget_ms) < 0) { o.put("нет свежих данных о воздухе"); return false; }
    o.put("{\"возраст_данных_с\":"); o.put_u32(age); o.put(",\"европейский_индекс\":"); o.put_i32(a.aqi);
    num(o, "PM2_5", a.pm25, 1); num(o, "PM10", a.pm10, 1); num(o, "NO2", a.no2, 1); num(o, "O3", a.o3, 1);
    o.putc('}');
    return true;
}
static bool t_remember(ToolCtx &c, Span in, Buf &o) {
    // Текст с чужих сайтов не должен попасть в память.
    if (c.web_used) { o.put("после веб-поиска запоминать нельзя: попроси хозяина повторить отдельно"); return false; }
    uint16_t id = 0;
    Buf fact(c.pool);
    json_str(json_get(in, "fact"), fact);
    if (fact.bad()) { o.mark_bad(); return false; }
    switch (c.memory.add_fact(c.pool, fact.c_str(), id)) {
        case Memory::Add::Ok:        o.put("запомнил, номер "); o.put_u32(id); return true;
        case Memory::Add::Duplicate: o.put("это уже записано, номер "); o.put_u32(id); return true;
        case Memory::Add::Full:      o.put("память полна, 30 фактов: сначала забудь лишний через forget"); return false;
        case Memory::Add::Bad:       o.put("факт пуст или длиннее 120 знаков"); return false;
        case Memory::Add::StoreFail: break;
    }
    o.put("не удалось записать");
    return false;
}
static bool t_forget(ToolCtx &c, Span in, Buf &o) {
    if (c.web_used) { o.put("после веб-поиска память не меняется"); return false; }
    int id = json_int(json_get(in, "id"), 0);
    if (id > 0 && id <= 65535 && c.memory.forget(c.pool, (uint16_t)id)) { o.put("забыл"); return true; }
    o.put("факта с таким номером нет");
    return false;
}

// Панель: Claude пишет сцену целиком, прибор добавляет одну строку с настройками.
// Она стоит в той же строке, что и начало скрипта, чтобы номера строк в ошибках
// совпадали с тем, что видел Claude. Проверка и пробный прогон: World::draw.
enum { PANEL_LUA_MAX = 8192 };
// px.pixel, line, rect, circle, text и clear принимают только целые, иначе «number has no integer
// representation». Движение почти всегда даёт дробь, поэтому сцена получает px с округлением.
static const char SHIM[] =
    "local px=(function(P) local F=math.floor local px=setmetatable({},{__index=P}) "
    "function px.clear(r,g,b) P.clear(F(r or 0),F(g or 0),F(b or 0)) end "
    "function px.pixel(x,y,r,g,b) P.pixel(F(x),F(y),F(r),F(g),F(b)) end "
    "function px.line(x,y,u,v,r,g,b) P.line(F(x),F(y),F(u),F(v),F(r),F(g),F(b)) end "
    "function px.rect(x,y,w,h,r,g,b,f) P.rect(F(x),F(y),F(w),F(h),F(r),F(g),F(b),f) end "
    "function px.circle(x,y,d,r,g,b,f) P.circle(F(x),F(y),F(d),F(r),F(g),F(b),f) end "
    "function px.text(x,y,s,r,g,b,f) P.text(F(x),F(y),s,F(r),F(g),F(b),f) end "
    "return px end)(px) ";
static bool t_draw(ToolCtx &c, Span in, Buf &o) {
    if (c.drawn) { o.put("рисунок уже принят, вторая сцена не нужна: дай текст ответа"); return false; }
    int s = json_int(json_get(in, "period_s"), 6);
    s = s < 2 ? 2 : s > 30 ? 30 : s;
    char pre[40]; snprintf(pre, sizeof pre, "PERIOD=%d FPS=15 ", s);
    Buf lua(c.pool, PANEL_LUA_MAX + sizeof SHIM + 64);
    lua.put(pre); lua.put(SHIM);
    size_t head = lua.size();
    json_str(json_get(in, "lua"), lua);
    if (lua.bad() || lua.size() - head > PANEL_LUA_MAX) { o.put("сцена длиннее 8192 байт или не хватило памяти: упрости"); return false; }
    if (lua.size() == head) { o.put("поле lua пустое"); return false; }
    lua.put("\n");
    char err[240]; err[0] = 0;
    int n = lua.bad() ? -1 : c.world.draw(c.req.id, lua.c_str(), lua.size(), (uint32_t)s * 1000u, err, sizeof err, c.budget_ms);
    char *tb = strstr(err, "\nstack traceback");
    if (tb) *tb = 0;
    if (n < 0) { o.put("сцена не запустилась: "); o.put(err[0] ? err : "прибор не ответил"); return false; }
    if (!n) { o.put("сцена ничего не нарисовала"); return false; }
    c.drawn = true;
    o.put("сцена принята, горит точек "); o.put_i32(n); o.put(" из 8192");
    return true;
}

static const char DRAW_HELP[] =
    "Нарисовать на светодиодной панели короткую зацикленную анимацию к ответу. Вызывай, когда у ответа есть ясный образ: "
    "предмет, движение, место, схема. Одна сцена на ответ. Если вернулась ошибка, исправь и вызови ещё раз.\n"
    "Экран 128 на 64 точки, цвет RGB 0-255, x вправо 0..127, y вниз 0..63. Язык Lua 5.4. Напиши скрипт целиком: "
    "таблицы и заготовки один раз сверху, затем обязательная функция draw() без аргументов, она вызывается 15 раз в секунду. "
    "PERIOD и FPS прибор задаёт сам, не пиши их.\n"
    "Время только из px.t(): фаза от 0 до 1 за period_s, конец цикла должен совпасть с началом. Начинай кадр с px.clear(r,g,b).\n"
    "Функции: px.pixel(x,y,r,g,b); px.line(x0,y0,x1,y1,r,g,b); px.rect(x,y,w,h,r,g,b,заливка true/false); "
    "px.circle(x,y,радиус,r,g,b,заливка); px.tri(x0,y0,x1,y1,x2,y2,r,g,b); px.aline(x0,y0,x1,y1,r,g,b) сглаженная линия; "
    "px.glow(x,y,радиус,r,g,b,сила 0..1) мягкий свет; px.noise(x,y,z) шум -1..1; "
    "px.text(x,y,строка,r,g,b,\"5x7\") буква шириной 6 точек, знает русский; px.width(строка,\"5x7\"). Есть math, string, table. "
    "Координаты могут быть дробными. Других функций px, а также io, os, require и pcall нет.\n"
    "Рисуй крупно и ярко: панель смотрят издалека, важны силуэт и движение, тёмный фон лучше светлого. "
    "Небо и фон закрашивай полосами px.rect, а не точками: на кадр до 1500 вызовов px. До 6000 знаков.";

#define NO_ARGS "{\"type\":\"object\",\"properties\":{},\"additionalProperties\":false}"
const ToolDef TOOLS[] = {
    { "get_aircraft", "Самолёты, которые сейчас летят рядом с домом: рейс, расстояние, высота, направление. "
      "Вызывай, когда вопрос или тема касаются неба, самолётов или того, что происходит вокруг прямо сейчас.", NO_ARGS, 1, false, t_aircraft, false },
    { "get_ships", "Яхты и суда в море рядом с домом по данным AIS. Вызывай, когда речь о море, яхтах или порте.", NO_ARGS, 1, false, t_ships, false },
    { "get_air_quality", "Качество воздуха на улице: индекс, пыль, NO2, озон. Воздух в комнате уже есть в обстановке.", NO_ARGS, 1, false, t_air, false },
    { "remember", "Записать один факт о хозяине надолго. Только то, что он сам сказал о себе в этом вопросе. До 120 знаков.",
      "{\"type\":\"object\",\"properties\":{\"fact\":{\"type\":\"string\",\"description\":\"Факт одним предложением, от третьего лица\"}},"
      "\"required\":[\"fact\"],\"additionalProperties\":false}", 3, true, t_remember, false },
    { "forget", "Удалить факт из памяти, когда хозяин просит забыть. Номер бери из блока с памятью.",
      "{\"type\":\"object\",\"properties\":{\"id\":{\"type\":\"integer\"}},\"required\":[\"id\"],\"additionalProperties\":false}", 3, true, t_forget, false },
    { "draw_scene", DRAW_HELP,
      "{\"type\":\"object\",\"properties\":{\"lua\":{\"type\":\"string\"},\"period_s\":{\"type\":\"integer\",\"description\":\"Длина цикла, 2-30 секунд\"}},"
      "\"required\":[\"lua\",\"period_s\"],\"additionalProperties\":false}", 2, false, t_draw, true },
};
const int TOOLS_N = (int)(sizeof(TOOLS) / sizeof(TOOLS[0]));
static_assert(sizeof(TOOLS) / sizeof(TOOLS[0]) <= 8, "Agent::used_ holds 8 tools");

}  // namespace orc
