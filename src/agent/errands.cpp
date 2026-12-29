// See errands.h.
#include "errands.h"
#if defined(AGENT_ENABLED)
#include <ArduinoJson.h>
#include <LittleFS.h>
#include <WebServer.h>
#include <WiFi.h>
#include <atomic>
#include <esp_heap_caps.h>
#include <math.h>
#include <time.h>
#include "agent.h"
#include "tasks.h"
#include "links.h"
#include "../sound/sound.h"
#include "panel/links.h"
#include "panel_lua.h"
#include "tasks_page.h"
#include "../climate/climate.h"
#include "../config/config.h"
#include "../control/carousel.h"
#include "../control/control.h"
#include "../debug/dbg_log.h"
#include "../debug/sd_journal.h"
#include "../display/display.h"
#include "../link/link.h"
#include "../link/lights.h"
#include "../link/sense.h"
#include "../night/night_clock.h"
#include "../panel/panel.h"
#include "../sdfiles/sd_files.h"
#include "../weather/weather.h"
#include "../web/web.h"
#include "../web/web_panel.h"

using namespace nc;
String exportConfigJson(bool keys);              // web.cpp

namespace {
const char *kFile = "/agent/tasks.json", *kStory = "/agent/errands.jsonl";
void *psNew(size_t n) { return heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }
void *psMore(void *p, size_t n) { if (n) return heap_caps_realloc(p, n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); heap_caps_free(p); return nullptr; }
void *psGrow(void *p, size_t n) { return heap_caps_realloc(p, n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }
struct Pool : MemPool { Pool() : MemPool(RawHeap{psNew, psGrow, heap_caps_free}, 256 * 1024) {} };

// ---- the room, a point every five minutes, a week of them
struct Point { uint32_t t; int16_t c, rh, mm, air, out; };      // tenths, but mm; -32768: not known
const int kPoints = 7 * 288;
const int16_t kNone = -32768;
Point *s_points = nullptr; int s_n = 0; bool s_read = false;
int16_t tenth(float v) { return isnan(v) ? kNone : (int16_t)lroundf(v * 10); }
void keepPoint(const Point &p) {
  if (!s_points && !(s_points = (Point *)psNew(kPoints * sizeof(Point)))) return;
  if (s_n && p.t <= s_points[s_n - 1].t) return;
  if (s_n == kPoints) { memmove(s_points, s_points + 1, (kPoints - 1) * sizeof(Point)); s_n--; }
  s_points[s_n++] = p;
}
void readPoints() {                              // once, when there is a card and a time
  const time_t now = time(nullptr);
  for (int d = 6; d >= 0; d--) {
    const time_t t = now - d * 86400;
    struct tm l; localtime_r(&t, &l);
    char path[32]; strftime(path, sizeof path, "/climate/%Y-%m-%d.csv", &l);
    size_t n; char *b = sdFileRead(path, 24 * 1024, n);
    for (char *p = b; p && *p;) {
      Point x; unsigned long at; int v[5];
      if (sscanf(p, "%lu,%d,%d,%d,%d,%d", &at, v, v + 1, v + 2, v + 3, v + 4) == 6 && at > 1700000000UL) { x.t = at; x.c = v[0]; x.rh = v[1]; x.mm = v[2]; x.air = v[3]; x.out = v[4]; keepPoint(x); }
      p = strchr(p, '\n'); if (p) p++;
    }
    heap_caps_free(b);
  }
  dbgLogf("[tasks] the room's story: %d points\n", s_n);
}

Tasks *s_tasks = nullptr;                        // PSRAM
Readings s_now;
float s_c = NAN, s_rh = NAN, s_mm = NAN, s_air = NAN;
struct Notice { String lua; uint32_t ms; uint8_t again; bool alarm, light; };
Notice *s_queue[6] = {}, *s_shown = nullptr;     // the one on the screen, until somebody touches the knob
uint32_t s_shownMs = 0, s_shownTouch = 0;
int s_backTo = -1, s_there = -1; uint32_t s_backMs = 0;      // a page shown for a while
struct Paid { uint16_t question, task; bool again; char name[64]; } s_paid[4] = {};
struct Retry { uint16_t task; uint32_t ms; } s_retry[4] = {};      // the network was down: once more in ten minutes
struct Done { std::atomic<uint16_t> question{0}; float usd = 0; bool ok = false; } s_done[4];

void read() {
  s_c = s_rh = s_mm = s_air = NAN;
#if defined(XIAO_LINK_ENABLED)
  if (linkRoom(s_c, s_rh)) {
    float v;
    if (linkValue("i2c", "press", v, 60000)) s_mm = v * 0.750062f;
    if (linkValue("i2c", "air", v, 60000)) s_air = v;
  } else s_c = s_rh = NAN;
#endif
  Readings r;
  r.v[(int)What::RoomC] = s_c; r.v[(int)What::RoomRh] = s_rh; r.v[(int)What::Press] = s_mm; r.v[(int)What::Air] = s_air;
  const WeatherData w = getWeather();
  if (w.valid && weatherConfigured() && millis() - w.fetchedAt < 3 * 3600000UL) {
    r.v[(int)What::OutC] = w.tempC;
    const WeatherIconKind k = weatherIconFromCode(w.weatherCode);
    r.v[(int)What::RainNow] = k == WICON_RAIN || k == WICON_SNOW || k == WICON_STORM;
    r.v[(int)What::RainSoon] = w.wetNextMm; r.v[(int)What::MinNext] = w.minNextC;
  }
  int h, m;
  if (w.valid && sscanf(w.sunrise, "%d:%d", &h, &m) == 2) r.sunrise = h * 60 + m;
  if (w.valid && sscanf(w.sunset, "%d:%d", &h, &m) == 2) r.sunset = h * 60 + m;
  s_now = r;
}
uint32_t s_ran = 0;                               // grows with every line of the story: whoever reads the list sees that something has run
void story(const char *name, const char *note) {
  s_ran++;
  JsonDocument d(webJsonAllocator());
  d["t"] = (uint32_t)time(nullptr); d["n"] = name; d["x"] = note;
  String s; serializeJson(d, s); s += "\n";
  if (const char *e = sdFileAppend(kStory, (const uint8_t *)s.c_str(), s.length())) dbgLogf("[tasks] %s: %s (not written: %s)\n", name, note, e);
}
String lua(const char *s) {                      // a string of Lua's
  String o = "\"";
  for (; *s; s++) { if (*s == '"' || *s == '\\') o += '\\'; o += (uint8_t)*s < 0x20 ? ' ' : *s; }
  return o + "\"";
}
String withData(const char *script, const String &data) {       // the line of the script that holds its example
  const char *a = strstr(script, "local D="), *b = a ? strstr(a, "--@DATA@") : nullptr;
  if (!b) return "";
  String o;
  o.reserve(strlen(script) + data.length() + 16);
  o.concat(script, (unsigned)(a - script));
  o += "local D="; o += data; o += b + 8;
  return o;
}
void push(const String &script, uint32_t ms, uint8_t again, bool alarm, bool light) {
  if (!script.length()) return;
  for (auto &q : s_queue) if (!q) { q = new Notice{script, ms, again, alarm, light}; return; }
  dbgLogf("[tasks] too many notices at once\n");
}
void notice(const char *kind, const char *text, int late) {
  char at[8] = "";
  const time_t now = time(nullptr);
  struct tm l; localtime_r(&now, &l); strftime(at, sizeof at, "%H:%M", &l);
  const bool alarm = kind[0] == 'a';
  push(withData(kNoticeLua, String("{kind=\"") + kind + "\",at=\"" + at + "\",late=" + late + ",text=" + lua(text) + "}"), alarm ? 600000 : 180000, alarm ? 0 : 2, alarm, true);
}
const char *const DAYS[] = {"Воскресенье", "Понедельник", "Вторник", "Среда", "Четверг", "Пятница", "Суббота"};
const char *const MONTHS[] = {"января", "февраля", "марта", "апреля", "мая", "июня", "июля", "августа", "сентября", "октября", "ноября", "декабря"};
String num(float v) { return isnan(v) ? String("-999") : String((int)lroundf(v)); }
void brief() {
  const time_t now = time(nullptr);
  struct tm l; localtime_r(&now, &l);
  const WeatherData w = getWeather();
  const bool sky = !isnan(s_now.v[(int)What::OutC]);
  String o = String("{day=\"") + DAYS[l.tm_wday] + "\",date=\"" + l.tm_mday + " " + MONTHS[l.tm_mon] + "\",out=" + num(s_now.v[(int)What::OutC]) +
             ",lo=" + num(sky ? w.tempMinC : NAN) + ",hi=" + num(sky ? w.tempMaxC : NAN) + ",sky=" + (int)(sky ? weatherIconFromCode(w.weatherCode) : WICON_CLOUD) + ",wet=" + num(sky ? w.wetMm : 0) +
             ",rise=\"" + (sky ? w.sunrise : "") + "\",set=\"" + (sky ? w.sunset : "") + "\",room=" + num(s_c) + ",rh=" + num(s_rh) + ",mm=" + num(s_mm) + ",air=" + num(s_air);
  // what is still ahead today, the nearest three
  struct Item { time_t t; const char *name; } it[3] = {}; int n = 0;
  l.tm_hour = 23; l.tm_min = 59; l.tm_isdst = -1;
  const time_t end = mktime(&l);
  for (int i = 0; i < s_tasks->count(); i++) {
    const Task &t = *s_tasks->at(i);
    if (!t.on || t.when == When::If || t.when == When::Every || !(t.has(Act::Say) || t.has(Act::Alarm))) continue;
    const time_t x = task_next(t, now, t.when == When::Sunrise ? s_now.sunrise : s_now.sunset);
    if (x <= now || x > end) continue;
    n++;
    Item a = {x, t.name};
    for (Item &b : it) if (!b.t || a.t < b.t) { const Item c = b; b = a; a = c; if (!a.t) break; }
  }
  o += String(",n=") + n + ",items={";
  for (const Item &x : it) if (x.t) { char h[8]; struct tm a; localtime_r(&x.t, &a); strftime(h, sizeof h, "%H:%M", &a); o += String("{\"") + h + "\"," + lua(x.name) + "},"; }
  push(withData(kBriefLua, o + "}}"), 63000, 0, false, false);
}
void climate(int hours) {
  hours = hours > 24 ? 168 : 24;
  const uint32_t now = (uint32_t)time(nullptr), from = now - hours * 3600UL;
  const int kCols = 96;
  float c[kCols] = {}, h[kCols] = {}; int nc[kCols] = {}, nh[kCols] = {};
  for (int i = 0; i < s_n; i++) {
    const Point &p = s_points[i];
    if (p.t < from || p.t > now) continue;
    const int k = min(kCols - 1, (int)((uint64_t)(p.t - from) * kCols / (hours * 3600UL)));
    if (p.c != kNone) { c[k] += p.c / 10.0f; nc[k]++; }
    if (p.rh != kNone) { h[k] += p.rh / 10.0f; nh[k]++; }
  }
  auto label = [&](uint32_t t) { char b[16]; const time_t x = t; struct tm l; localtime_r(&x, &l); strftime(b, sizeof b, hours > 24 ? "%d.%m" : "%H:%M", &l); return String(b); };
  String o = String("{hours=") + hours + ",first=\"" + label(from) + "\",last=\"" + label(now) + "\",t={";
  for (int k = 0; k < kCols; k++) o += nc[k] ? String(c[k] / nc[k], 1) + "," : String("-999,");
  o += "},h={";
  for (int k = 0; k < kCols; k++) o += nh[k] ? String(h[k] / nh[k], 0) + "," : String("-999,");
  push(withData(kClimateLua, o + "}}"), 48000, 0, false, false);
}
String health() {
  String o;
  auto add = [&](const String &s) { if (o.length()) o += "; "; o += s; };
  if (!sdCardIn()) add("нет SD-карты");
#if defined(XIAO_LINK_ENABLED)
  if (!linkUp()) add("модуль Sense не отвечает");
  else if (isnan(s_c)) add("датчик в комнате молчит");
#endif
  if (WiFi.RSSI() < -75) add(String("слабый Wi-Fi, ") + WiFi.RSSI() + " дБм");
  const size_t low = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
  if (low < 2500) add(String("памяти для Wi-Fi оставалось ") + (unsigned)low + " байт");
  if (weatherConfigured() && isnan(s_now.v[(int)What::OutC])) add("нет свежей погоды");
  if (LittleFS.totalBytes() - LittleFS.usedBytes() < 800 * 1024) add("мало места для файлов");
  if (sdCardIn() && s_n && time(nullptr) - s_points[s_n - 1].t > 1800) add("журнал климата не пишется");
  return o;
}
String backup() {
  if (!sdCardIn()) return "нет SD-карты";
  char dir[32]; const time_t now = time(nullptr); struct tm l; localtime_r(&now, &l); strftime(dir, sizeof dir, "/backup/%Y-%m-%d", &l);
  int n = 0; String bad;
  auto put = [&](const String &name, const uint8_t *p, size_t k) { if (const char *e = sdFileReplace((String(dir) + "/" + name).c_str(), p, k)) bad = e; else n++; };
  { const String s = exportConfigJson(false); put("settings.json", (const uint8_t *)s.c_str(), s.length()); }
  // No PIN, no key and no source with its secret: whoever takes the card out would have them.
  for (const char *f : {"/agent/tasks.json", "/agent/oracle_facts.json", "/sound/stations.tsv"}) {
    File o = LittleFS.exists(f) ? LittleFS.open(f, "r") : File();
    if (!o) continue;
    const size_t k = o.size(); uint8_t *b = (uint8_t *)psNew(k + 1);
    if (b && o.read(b, k) == k) put(strrchr(f, '/') + 1, b, k);
    heap_caps_free(b); o.close();
  }
  { String s; if (linksSkill("panel_guide", s)) put("PANEL.md", (const uint8_t *)s.c_str(), s.length()); }      // the agent's guide, for the owner to read
  // What was made here and is nowhere else: the lights, the owner's screens, the composed music.
  for (const char *folder : {"/lights", "/lua", "/music", "/transit"}) {
    File d = LittleFS.open(folder);
    for (File o = d ? d.openNextFile() : File(); o; o = d.openNextFile()) {
      const size_t k = o.size();
      if (o.isDirectory() || k > 262144 || strstr(o.name(), ".tmp") || o.name()[0] == '.') continue;
      uint8_t *b = (uint8_t *)psNew(k + 1);
      if (b && o.read(b, k) == k) put(String(folder + 1) + "/" + o.name(), b, k);
      heap_caps_free(b);
    }
  }
  return bad.length() ? "не записалось: " + bad : String("файлов ") + n;
}

#if defined(SOUND_ENABLED)
// The signal, and the words after it if there is a voice to say them.
void ring(const char *signal, const char *text, SoundBy by) { String why; if (soundSignal(signal, by, why) && text[0] && soundHasVoice()) soundSay(text, by, why); }
#else
enum { SOUND_OWNER, SOUND_TIMER };
void ring(const char *, const char *, int) {}
#endif

// The owner's word of 2026-12-27: a fresh copy is always on the card. Once a day after four, nobody has to ask for it; a panel
// that was off at four does it two minutes after it starts.
void backupDaily() {
  static uint32_t nextMs = 120000; static int done = -1;
  if ((int32_t)(millis() - nextMs) < 0) return;
  nextMs = millis() + 60000;
  const time_t now = time(nullptr); struct tm l; localtime_r(&now, &l);
  if (now < 1700000000 || l.tm_hour < 4 || l.tm_yday == done || !sdCardIn()) return;
  char p[48]; strftime(p, sizeof p, "/backup/%Y-%m-%d/settings.json", &l);
  size_t n = 0; char *had = sdFileRead(p, 16, n); heap_caps_free(had);
  if (!n) { const String r = backup(); dbgLogf("[errands] daily copy: %s\n", r.c_str()); if (r.startsWith("не ")) { nextMs = millis() + 3600000; return; } }
  done = l.tm_yday;
}

struct Runner : TaskRunner {
  float api(const char *source) override { return linksNumber(source); }
  void run(Task &t, int late) override {
    String note;
    for (int i = 0; i < t.nsteps; i++) {
      const Step &s = t.steps[i];
      String x = "сделано";
      switch (s.act) {
      case Act::Say: notice("say", s.text, late); x = s.text; ring("message", s.text, SOUND_TIMER); break;
      case Act::Alarm: notice("alarm", s.text, late); x = "будильник"; ring("alarm", s.text[0] ? s.text : t.name, SOUND_OWNER); break;      // asked for by name: the night does not hush it
      case Act::Timer: notice("timer", s.text, late); x = "таймер"; ring("timer", s.text[0] ? s.text : "Время вышло.", SOUND_OWNER); break;
      case Act::Sound: {
#if defined(SOUND_ENABLED)
        soundTask(s.name, x);
#else
        x = "звука нет";
#endif
        break;
      }
      case Act::Brief: brief(); x = "сводка"; break;
      case Act::Climate: climate(s.minutes); x = "график"; break;
      case Act::Health: x = health(); if (x.length()) notice("say", ("Проверка панели: " + x).c_str(), 0); else x = "панель в порядке"; break;
      case Act::Backup: x = "копия: " + backup(); break;
      case Act::Screen: setDisplayForcedOff(!s.on); x = s.on ? "экран включён" : "экран погашен"; break;
      case Act::Bright: {                          // the day's; a screen put out by hand stays dark
        const bool dark = isDisplayForcedOff();
        setDisplayBrightnessPercent(s.value);
        if (dark) setDisplayForcedOff(true);
        x = String("яркость ") + s.value + " %";
        break;
      }
      case Act::Show: {
        x = String("экрана ") + s.name + " нет";
        for (int p = 0; p < panelPageCount(); p++) {
          const char *n = panelPageName((uint8_t)p);
          if (!n || strcasecmp(n, s.name)) continue;
          if (agentOnScreen() && agentFree()) agentDismiss();
          if (s_backTo < 0) s_backTo = panelCurrentPage();
          panelShowPage((uint8_t)p); s_there = p; s_backMs = s.minutes ? millis() + s.minutes * 60000UL : 0; if (!s.minutes) s_backTo = -1;
          x = String("экран ") + n;
          break;
        }
        break;
      }
      case Act::Light: {
#if defined(XIAO_LINK_ENABLED)
        LightWish w; bool own = false;
        if (s.color[0]) w.rgb = senseColor(s.color);
        if (s.name[0]) { w.effect = lights::byName(s.name); own = w.effect < 0; }
        if (s.minutes) senseLightFor(w, own ? s.name : nullptr, s.minutes * 60, x); else if (own) senseLightPlay(s.name, x); else senseLight(w, x);
#else
        x = "ленты нет";
#endif
        break;
      }
      case Act::Api: x = linksAsk(s.name, t.id, s.text, t.name) ? String("спрошено у ") + s.name : String("источника ") + s.name + " нет или очередь полна"; break;
      case Act::Ask: x = ask(t, s); break;
      }
      if (note.length()) note += "; ";
      note += x;
    }
    if (late > 1) note += String(" (позже на ") + late + " мин)";
    dbgLogf("[tasks] %u ran, %d min late\n", (unsigned)t.id, late);
    story(t.name, note.c_str());
  }
  String ask(Task &t, const Step &s, bool again = false) {
    const char *why;
    if (!agentKeyStored()) return "нет ключа Anthropic";
    Paid *free = nullptr;
    for (Paid &p : s_paid) { if (p.question && p.task == t.id) return "прошлый такой вопрос ещё не закончен"; if (!p.question) free = &p; }
    if (!free) return "агент занят";
    if (!s_tasks->may_pay(time(nullptr), why)) return String("не спрошено: ") + why;
    const uint16_t q = agentAskFor((String(kByClock ", дело «") + t.name + "»] " + s.text).c_str());
    if (!q) return "агент занят";
    free->question = q; free->task = t.id; free->again = again; strcpy(free->name, t.name);
    return "спрошено у Claude";
  }
} s_run;

bool save() {
  Pool pool; Buf b(pool);
  s_tasks->save(pool, b);
  if (b.bad()) return false;
  LittleFS.mkdir("/agent");
  File o = LittleFS.open("/agent/tasks.tmp", "w");
  if (!o) return false;
  const bool ok = o.write((const uint8_t *)b.c_str(), b.size()) == b.size();
  o.close();
  if (ok && LittleFS.rename("/agent/tasks.tmp", kFile)) { s_tasks->dirty = false; return true; }
  return false;
}
String describe(const Task &t) {
  Pool pool; Buf a(pool), b(pool);
  task_when(t, a); task_what(t, b);
  String w = a.c_str(), x = b.c_str();
  if (t.when == When::Once) {                    // today and tomorrow in words
    const time_t now = time(nullptr), next = now + 86400;
    struct tm l, m; localtime_r(&now, &l); localtime_r(&next, &m);
    char h[8]; snprintf(h, sizeof h, "%02u:%02u", t.at / 60, t.at % 60);
    if (l.tm_mday == t.day && l.tm_mon + 1 == t.month) w = String("сегодня в ") + h; else if (m.tm_mday == t.day && m.tm_mon + 1 == t.month) w = String("завтра в ") + h;
  }
  return w + ": " + x;
}
String accepted(const Task &t) {
  String s = "Готово: " + describe(t);
  if (!strchr(".?!", s[s.length() - 1])) s += ".";
  if (t.paid()) s += String(" Это платный вопрос, обычно 3-9 центов за раз; предел ") + s_tasks->purse.runs_max + " в день и $" + (int)lroundf(s_tasks->purse.usd_max) + " в месяц.";
  if (t.has(Act::Say) && nightAt(t.at) && t.when != When::If && t.when != When::Every && t.when != When::Cron) s += " В это время ночь: покажу утром. Чтобы сразу, скажите «будильник».";
  return s;
}
String listed() {
  if (!s_tasks->count()) return "Дел пока нет.";
  String o;
  for (int i = 0; i < s_tasks->count() && o.length() < 1400; i++) { const Task &t = *s_tasks->at(i); if (i) o += "\n"; o += String(t.id) + ". " + describe(t) + (t.on ? "" : " (на паузе)"); }
  return o;
}
bool usesWeather() {
  for (int i = 0; i < s_tasks->count(); i++) {
    const Task &t = *s_tasks->at(i);
    if (t.on && (t.has(Act::Brief) || t.when == When::Sunrise || t.when == When::Sunset || (t.when == When::If && (int)t.what >= (int)What::OutC && t.what != What::Api))) return true;
  }
  return false;
}
void reply(int code, JsonDocument &d) { String s; serializeJson(d, s); server.sendHeader("Cache-Control", "no-store"); server.send(code, "application/json", s); }
void refuse(int code, const char *why) { JsonDocument d(webJsonAllocator()); d["success"] = false; d["error"] = why; reply(code, d); }

void handle() {
  if (webOriginForeign() || webHostForeign()) return refuse(403, "refused: this request came from another origin");
  if (server.clientContentLength() > 8192) return refuse(413, "body too large");
  const String &body = server.arg("plain");
  JsonDocument in(webJsonAllocator());
  if (deserializeJson(in, body) || !in.is<JsonObject>()) return refuse(400, "invalid JSON");
  if (!agentPinOk(in["pin"] | (const char *)nullptr)) return;
  JsonDocument d(webJsonAllocator());
  d["success"] = true;
  const String op = in["op"] | "list";
  if (op == "put") {
    Pool pool; const char *err = nullptr;
    Task *t = (Task *)pool.allocate(sizeof(Task));
    if (!t) return refuse(503, "out of memory");
    const bool ok = task_read(pool, json_get(Span(body.c_str(), body.length()), "task"), *t, time(nullptr), err);
    const Task *k = ok ? s_tasks->put(*t, time(nullptr)) : nullptr;
    if (k) { d["id"] = k->id; d["said"] = accepted(*k); save(); }
    pool.deallocate(t);
    if (!k) return refuse(400, ok ? "дел уже 40, удалите лишние" : err);
  } else if (op == "words") {
    String said;
    if (!errandsPhrase(in["text"] | "", said)) return refuse(400, "Не понял время или что сделать. Например: «напомни завтра в 9 позвонить маме». Сложное попросите у агента обычным вопросом.");
    d["said"] = said;
  } else if (op == "remove") {
    if (!s_tasks->remove((uint16_t)(in["id"] | 0))) return refuse(404, "такого дела нет");
    save();
  } else if (op == "pause") {
    Task *t = s_tasks->find((uint16_t)(in["id"] | 0));
    if (!t) return refuse(404, "такого дела нет");
    t->on = in["on"] | false; t->last = time(nullptr); t->next = t->since = 0; save();
  } else if (op == "run") {
    Task *t = s_tasks->find((uint16_t)(in["id"] | 0));
    if (!t) return refuse(404, "такого дела нет");
    s_run.run(*t, 0); t->runs++; save();
  } else if (op == "purse") {
    s_tasks->purse.runs_max = constrain(in["runs"] | (int)s_tasks->purse.runs_max, 0, 20);
    s_tasks->purse.usd_max = constrain(in["usd"] | s_tasks->purse.usd_max, 0.0f, 100.0f);
    save();
  } else if (op == "story") {
    size_t n = 0; char *b = sdFileRead(kStory, 200 * 1024, n);
    JsonArray l = d["story"].to<JsonArray>();
    int left = 40;
    for (char *e = b ? b + n : nullptr; b && e > b && left--;) { char *a = e - 1; while (a > b && a[-1] != '\n') a--; JsonDocument x(webJsonAllocator()); if (!deserializeJson(x, a, (size_t)(e - a))) l.add(x); e = a; }
    heap_caps_free(b);
    return reply(200, d);
  } else if (op != "list") return refuse(400, "one of list, put, words, remove, pause, run, purse, story");
  d["ran"] = s_ran;
  JsonArray l = d["tasks"].to<JsonArray>();
  const time_t now = time(nullptr);
  for (int i = 0; i < s_tasks->count(); i++) {
    const Task &t = *s_tasks->at(i);
    Pool pool; Buf b(pool); task_write(t, b, true);
    JsonDocument x(webJsonAllocator());
    if (deserializeJson(x, b.c_str(), b.size())) continue;
    x["words"] = describe(t); x["paid"] = t.paid();
    if (t.on && t.when != When::If) { const time_t k = task_next(t, now, t.when == When::Sunrise ? s_now.sunrise : s_now.sunset); if (k > now) x["next"] = (uint32_t)k; }
    l.add(x);
  }
  JsonObject p = d["purse"].to<JsonObject>();
  p["runs"] = s_tasks->purse.runs; p["runsMax"] = s_tasks->purse.runs_max; p["usd"] = s_tasks->purse.usd; p["usdMax"] = s_tasks->purse.usd_max;
  JsonArray pages = d["pages"].to<JsonArray>();
  for (int i = 0; i < panelPageCount(); i++) { const char *n = panelPageName((uint8_t)i); if (n && n[0]) pages.add(n); }
  linksNames(d["sources"].to<JsonArray>());
  d["points"] = s_n;
  reply(200, d);
}
}  // namespace

void errandsBegin() {
  void *p = psNew(sizeof(Tasks));
  if (!p) return;
  s_tasks = new (p) Tasks(psMore);
}
void errandsLoop() {
  if (!s_tasks) return;
  static bool loaded = false;
  static uint32_t tickMs = 0, pointMs = 0, saveMs = 0;
  if (!loaded) {
    loaded = true;
    File o = LittleFS.exists(kFile) ? LittleFS.open(kFile, "r") : File();
    if (o) {
      const size_t n = o.size(); char *b = (char *)psNew(n + 1);
      if (b && o.read((uint8_t *)b, n) == n) { b[n] = 0; Pool pool; if (!s_tasks->load(pool, b, n)) dbgLogf("[tasks] %s is not readable\n", kFile); }
      heap_caps_free(b); o.close();
    }
    dbgLogf("[tasks] %d errands\n", s_tasks->count());
  }
  const uint32_t now = millis();
  const time_t t = time(nullptr);
  backupDaily();
  // Claude's answers that were paid for by the clock
  for (Done &d : s_done) if (const uint16_t q = d.question.load()) {
    for (Paid &p : s_paid) if (p.question == q) { s_tasks->paid(p.task, d.usd, t); story(p.name, (String(d.ok ? "ответ получен, $" : "ответа нет, $") + String(d.usd, 3)).c_str()); if (!d.ok && d.usd <= 0 && !p.again) for (Retry &r : s_retry) if (!r.task) { r.task = p.task; r.ms = now | 1; break; } p.question = 0; }
    d.question.store(0);
  }
  for (Retry &r : s_retry) if (r.task && now - r.ms > 600000) {
    Task *k = s_tasks->find(r.task);
    r.task = 0;
    if (k && k->on) for (int i = 0; i < k->nsteps; i++) if (k->steps[i].act == Act::Ask) story(k->name, ("ещё раз: " + s_run.ask(*k, k->steps[i], true)).c_str());
  }
  if (now - tickMs >= 1000 || !tickMs) {
    tickMs = now | 1;
    if (usesWeather()) weatherNoteShown();
    read();
    if (now > 20000) s_tasks->tick(t, s_now, nightHolds(), s_run);
    if (s_tasks->dirty && now - saveMs > 5000) { saveMs = now; save(); }
  }
  if (t > 1700000000 && sdCardIn() && now > 40000) {
    if (!s_read) { s_read = true; readPoints(); }
    if (now - pointMs >= 300000 || !pointMs) {
      pointMs = now | 1;
      const Point p = {(uint32_t)t, tenth(s_c), tenth(s_rh), isnan(s_mm) ? kNone : (int16_t)lroundf(s_mm), tenth(s_air), tenth(s_now.v[(int)What::OutC])};
      if (p.c != kNone || p.out != kNone) {
        keepPoint(p);
        char path[32], line[64]; struct tm l; localtime_r(&t, &l); strftime(path, sizeof path, "/climate/%Y-%m-%d.csv", &l);
        const int n = snprintf(line, sizeof line, "%lu,%d,%d,%d,%d,%d\n", (unsigned long)p.t, p.c, p.rh, p.mm, p.air, p.out);
        sdFileAppend(path, (const uint8_t *)line, (size_t)n);
      }
    }
  }
  // ---- the screen
  const bool gone = s_shown && !agentOnScreen() && now - s_shownMs > 1500 && now - s_shownMs < s_shown->ms;      // taken away on the page
  if (s_shown && (gone || ctrlTouches() != s_shownTouch)) { delete s_shown; s_shown = nullptr; }      // seen
  if (s_shown && now - s_shownMs > s_shown->ms + (s_shown->again ? 240000UL : 0)) {         // nobody has: once more, some minutes later
    Notice *n = s_shown; s_shown = nullptr;
    if (n->again) { n->again--; bool put = false; for (auto &q : s_queue) if (!q) { q = n; put = true; break; } if (!put) delete n; } else delete n;
  }
  if (!s_shown && agentFree())
    for (auto &q : s_queue) if (q) {
      if (nightHolds() && !q->alarm && q->light && strstr(q->lua.c_str(), "kind=\"say\"")) continue;      // a repeat that the night has caught up with
      char *c = (char *)agentAlloc(q->lua.length() + 1);
      if (!c) break;
      memcpy(c, q->lua.c_str(), q->lua.length() + 1);
      if (isDisplayForcedOff() && q->alarm) setDisplayForcedOff(false);
      if (agentShow(c, q->lua.length(), q->ms)) {
        s_shown = q; q = nullptr; s_shownMs = now; s_shownTouch = ctrlTouches();
#if defined(XIAO_LINK_ENABLED)
        if (s_shown->light) { LightWish w; String said; w.effect = lights::byName("breathe"); w.rgb = s_shown->alarm ? 0xFF7828 : 0xFFBA54; w.speed = s_shown->alarm ? 70 : 45; if (s_shown->alarm) w.bright = 80; senseLightFor(w, nullptr, s_shown->alarm ? 600 : 25, said); }
#endif
      }
      break;
    }
  if (s_there >= 0) {
#if defined(CAROUSEL_ENABLED)
    if (panelCurrentPage() == s_there && s_backMs) carouselNote();
#endif
    if (panelCurrentPage() != s_there) s_there = s_backTo = -1;                              // somebody turned it
    else if (s_backMs && (int32_t)(now - s_backMs) > 0) { if (s_backTo >= 0) panelShowPage((uint8_t)s_backTo); s_there = s_backTo = -1; }
  }
}
bool errandsRinging() { return s_shown && s_shown->alarm; }
void errandsPaidDone(uint16_t q, float usd, bool ok) {
  for (Paid &p : s_paid) if (p.question == q) { for (Done &d : s_done) if (!d.question.load()) { d.usd = usd; d.ok = ok; d.question.store(q); return; } }
}
void errandsNext(JsonArray out) {
  if (!s_tasks) return;
  const int64_t now = time(nullptr);
  int64_t after = 0;
  uint16_t last = 0;
  for (int k = 0; k < 12; k++) {                          // the next after the last one put, 40 tasks at the most
    const Task *b = nullptr;
    for (int i = 0; i < s_tasks->count(); i++) {
      const Task *t = s_tasks->at(i);
      if (!t->on || t->next < now || t->next < after || (t->next == after && t->id <= last)) continue;
      if (!b || t->next < b->next || (t->next == b->next && t->id < b->id)) b = t;
    }
    if (!b) return;
    after = b->next; last = b->id;
    JsonObject o = out.add<JsonObject>();
    const time_t at = (time_t)b->next; struct tm l; char hm[6];
    localtime_r(&at, &l); strftime(hm, sizeof hm, "%H:%M", &l);
    o["time"] = String(hm); o["min"] = (int)((b->next - now) / 60);
    o["kind"] = b->has(Act::Alarm) ? "alarm" : b->has(Act::Timer) ? "timer" : b->has(Act::Say) ? "reminder" : "other";
    String s = b->name;
    for (int i = 0; i < b->nsteps && !s.length(); i++) s = b->steps[i].text;
    o["text"] = s.substring(0, 160);
  }
}

void errandsBrief(String &out) {
  out = "";
  if (!s_tasks) return;
  for (int i = 0; i < s_tasks->count() && out.length() < 700; i++) { const Task &t = *s_tasks->at(i); if (!t.on) continue; if (out.length()) out += "; "; out += String(t.id) + ": " + describe(t); }
}

bool errandsPhrase(const char *text, String &said) {
  if (!s_tasks) return false;
  String pages;
  for (int i = 0; i < panelPageCount(); i++) { const char *n = panelPageName((uint8_t)i); if (n && n[0]) { pages += n; pages += '\n'; } }
  Pool pool;
  Phrase *p = (Phrase *)pool.allocate(sizeof(Phrase));
  if (!p) return false;
  task_phrase(pool, text, time(nullptr), pages.c_str(), *p);
  bool mine = true;
  switch (p->said) {
  case Said::NotMine: mine = false; break;
  case Said::List: said = listed(); break;
  case Said::AskWhen: said = "Когда? Скажите время, например: «напомни завтра в 9 утра …» или «таймер на 10 минут»."; break;
  case Said::NewTask:
    if (const Task *t = s_tasks->put(p->task, time(nullptr))) { said = accepted(*t); save(); } else said = "Дел уже 40, сначала удалите лишние.";
    break;
  case Said::Cancel: {
    int n = 0;
    for (int i = s_tasks->count() - 1; i >= 0; i--) {
      const Task &t = *s_tasks->at(i);
      const bool plain = t.has(Act::Say) || t.has(Act::Alarm) || t.has(Act::Timer);
      if (p->id ? t.id == p->id : (p->timers && t.has(Act::Timer)) || (p->alarms && t.has(Act::Alarm)) || (p->all && !p->timers && !p->alarms && plain)) { s_tasks->remove(t.id); n++; }
    }
    if (n) save();
    said = n ? String("Убрал, дел: ") + n + "." : String("Такого нет.");
    break;
  }
  }
  pool.deallocate(p);
  return mine;
}
void errandsApi(uint16_t, const char *name, const char *text, const char *value, bool ok) {
  String s = text;
  if (!s.length()) s = "{}";
  if (s.indexOf("{}") < 0) s += " {}";
  String v = value;
  if (v.length() > 200) v = v.substring(0, nc::utf8_cut(v.c_str(), v.length(), 197)) + "...";
  s.replace("{}", v);
  if (ok) notice("say", s.c_str(), 0);
  story(name, ok ? s.c_str() : (String("источник: ") + value).c_str());
}
bool errandsAct(const char *a, Span in, String &said) {
  if (!s_tasks) { said = "дела недоступны"; return false; }
  if (!strcmp(a, "tasks")) { said = listed(); return true; }
  for (const Paid &p : s_paid) if (p.question) { said = "сейчас выполняется поручение по расписанию: дела из него не меняются"; return false; }
  if (!strcmp(a, "task_remove")) { const bool ok = s_tasks->remove((uint16_t)json_int(json_get(in, "id"), 0)); if (ok) save(); said = ok ? "дело удалено" : "дела с таким номером нет"; return ok; }
  Pool pool; const char *err = nullptr;
  Task *t = (Task *)pool.allocate(sizeof(Task));
  if (!t) { said = "не хватило памяти"; return false; }
  const bool ok = task_read(pool, json_get(in, "task"), *t, time(nullptr), err);
  if (ok) for (int i = 0; i < t->nsteps; i++) if (t->steps[i].act == Act::Show) {
    bool there = false;
    for (int p = 0; p < panelPageCount(); p++) { const char *n = panelPageName((uint8_t)p); there |= n && !strcasecmp(n, t->steps[i].name); }
    if (!there) { said = "такого экрана нет: спроси список через screens"; pool.deallocate(t); return false; }
  }
  // Words of strangers may have asked for it: a reminder does no harm, a paid question by the clock would.
  if (ok && g_foreign && t->has(Act::Ask)) { said = "после чтения чужих данных платные дела не создаются: попроси хозяина повторить отдельно"; pool.deallocate(t); return false; }
  if (ok) for (int i = -1; i < t->nsteps; i++) {
    const char *src = i < 0 ? (t->when == When::If && t->what == What::Api ? t->source : "") : t->steps[i].act == Act::Api ? t->steps[i].name : "";
    if (src[0] && !linksKnown(src)) { said = "такого источника нет: имена в поле «источники»"; pool.deallocate(t); return false; }
  }
  const Task *k = ok ? s_tasks->put(*t, time(nullptr)) : nullptr;
  said = k ? String("записано, номер ") + k->id + ". " + accepted(*k) : String(ok ? "дел уже 40" : err);
  if (k) save();
  pool.deallocate(t);
  return k != nullptr;
}
void errandsWebBegin() {
  server.on("/api/tasks", HTTP_POST, handle);
  server.on("/tasks", HTTP_GET, []() { webSendPage(kTasksPage); });
}
#endif
