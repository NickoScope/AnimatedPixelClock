// See boot_screen.h.
#include "boot_screen.h"
#if defined(BOOT_SCREEN_ENABLED)
#include <Arduino.h>
#include <ArduinoJson.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include <math.h>
#include <time.h>
#include "../agent/agent.h"
#include "../climate/climate.h"
#include "../clips/clip_sd.h"
#include "../config/config.h"
#include "../display/display.h"
#include "../link/link.h"
#include "../lua/lua_effects.h"
#include "../mqtt/mqtt_bus.h"
#include "../util/psram_json.h"

namespace {
const int      kW = 128, kTop = 10, kRow = 9, kRows = 6;
const uint32_t kNameMs = 900, kLineMs = 260, kReadMs = 1300, kEndMs = 2600;
const uint32_t kSenseByMs = 20000;             // of uptime: a Sense that was here last time is waited for till then

enum How : uint8_t { OK, NONE, BAD };
struct Line { char what[13]; char value[14]; How how; };
const int kMost = 32;
Line    *s_lines = nullptr;                  // PSRAM, while the log runs
int      s_n = 0, s_item = 0, s_part = 0, s_late = 0;
enum Stage : uint8_t { SETUP, NAME, LOG, READ, END, OVER } s_stage = OVER;
uint32_t s_ms = 0, s_lineMs = 0;

constexpr uint16_t rgb(int r, int g, int b) { return (uint16_t)((r & 0xF8) << 8 | (g & 0xFC) << 3 | b >> 3); }
const uint16_t kAmber = rgb(255, 170, 50), kDim = rgb(120, 110, 150), kGreen = rgb(60, 230, 110), kRed = rgb(255, 70, 60), kText = rgb(225, 225, 235);

void add(const char *what, How how, const char *value) {
  if (!s_lines || s_n >= kMost) return;
  Line &l = s_lines[s_n++];
  strncpy(l.what, what, sizeof l.what - 1); l.what[sizeof l.what - 1] = 0;
  strncpy(l.value, value, sizeof l.value - 1); l.value[sizeof l.value - 1] = 0;
  for (char *c = l.what; *c; c++) *c = (char)toupper((uint8_t)*c);
  for (char *c = l.value; *c; c++) *c = (char)toupper((uint8_t)*c);
  l.how = how;
  const int room = 19 - (int)strlen(l.what);                               // a gap between them, always
  if (room >= 0 && (int)strlen(l.value) > room) l.value[room] = 0;
}

// The panel's own, one a call. false: there are no more.
bool own(int i) {
  char v[24];
  switch (i) {
  case 0: snprintf(v, sizeof v, "%s", FIRMWARE_VERSION); add("Firmware", OK, v); return true;
  case 1: snprintf(v, sizeof v, "%u MHz x2", (unsigned)getCpuFrequencyMhz()); add("CPU", OK, v); return true;
  case 2: snprintf(v, sizeof v, "%u MB", (unsigned)((ESP.getPsramSize() + (1 << 19)) >> 20)); add("Memory", ESP.getPsramSize() ? OK : BAD, v); return true;
  case 3: add("Display", OK, "128x64"); return true;
#if defined(CLIPS_SD_ENABLED)
  case 4: {
    if (clipSdMounted()) snprintf(v, sizeof v, "%.0f GB free", clipSdFreeBytes() / 1073741824.0); else strcpy(v, "no card");
    add("SD card", clipSdMounted() ? OK : NONE, v);
    return true;
  }
#endif
  case 5: {
    const bool up = WiFi.status() == WL_CONNECTED;
    if (up) { const IPAddress a = WiFi.localIP(); snprintf(v, sizeof v, "%u.%u.%u.%u", a[0], a[1], a[2], a[3]); } else strcpy(v, "offline");
    add("WiFi", up ? OK : BAD, up && strlen(v) > 13 ? strchr(v, '.') + 1 : v);
    return true;
  }
  case 6: {
    const time_t t = time(nullptr);
    struct tm l;
    const bool set = t > 1600000000;
    if (set) { localtime_r(&t, &l); snprintf(v, sizeof v, "%02d:%02d", l.tm_hour, l.tm_min); } else strcpy(v, "no sync");
    add("Time", set ? OK : NONE, v);
    return true;
  }
#if defined(IR_RX_ENABLED)
  case 9: add("IR remote", OK, "ready"); return true;
#endif
#if defined(LUA_EFFECTS_ENABLED)
  case 10: snprintf(v, sizeof v, "%u", luaEffectCount()); add("Effects", luaEffectCount() ? OK : NONE, v); return true;
#endif
#if defined(AGENT_ENABLED)
  case 11: add("AI agent", agentKeyStored() ? OK : NONE, agentKeyStored() ? "Claude" : "no key"); return true;
#endif
  default: return i < 12;
  }
}

// What answers some seconds after the start, so after the Sense.
bool late(int i) {
  char v[24];
  (void)v;
  switch (i) {
#if defined(MQTT_BUS_ENABLED)
  case 0: add("Home MQTT", mqttBusConnected() ? OK : NONE, mqttBusConnected() ? "online" : "waiting"); return true;
#endif
#if defined(CLIMATE_ENABLED)
  case 1: {
    float roomC, roomRh;
    const ClimateReading c = climateGet();
    if (c.state == ClimateState::Ok) snprintf(v, sizeof v, "%.0fC %.0f%%", c.tempC, c.humidity);
    else strcpy(v, c.state == ClimateState::Off ? "off" : c.state == ClimateState::Probing ? "starting" : "no data");
    add(linkRoom(roomC, roomRh) ? "Case" : "Climate", c.state == ClimateState::Ok ? OK : c.state == ClimateState::Absent ? BAD : NONE, v);
    return true;
  }
#endif
#if defined(XIAO_LINK_ENABLED)
  case 2: {
    float t, h;
    if (!linkRoom(t, h)) return true;
    snprintf(v, sizeof v, "%.0fC %.0f%%", t, h);
    add("Room", OK, v);
    return true;
  }
#endif
  default: return i < 3;
  }
}

// The Sense and its parts. false: not yet.
bool sense() {
#if defined(XIAO_LINK_ENABLED)
  if (!linkUp()) {
    if (linkExpected() && millis() < kSenseByMs) return false;
    add("Sense", linkExpected() ? BAD : NONE, "not found");
    s_part = -1;
    return true;
  }
  JsonDocument d(psramJson());
  linkSenseJson(d.to<JsonObject>());
  JsonArrayConst parts = d["parts"].as<JsonArrayConst>();
  if (!parts.size()) return millis() < kSenseByMs ? false : (s_part = -1, true);
  static const char *const N[][2] = {{"sound", "Microphone"}, {"i2c", "I2C bus"}, {"sense", "Sense"}};
  if (s_part >= (int)parts.size()) { s_part = -1; return true; }
  JsonObjectConst p = parts[s_part++];
  const char *name = p["name"] | "", *note = p["note"] | "";
  const int state = p["state"] | 0;
  const char *title = name;
  for (auto &n : N) if (!strcmp(n[0], name)) title = n[1];
  char v[24] = "ready";
  How how = state == 1 ? OK : state == 2 ? BAD : NONE;
  if (state != 1) strcpy(v, state == 2 ? "fault" : "absent");
  else if (!strcmp(name, "sense")) { JsonDocument i(psramJson()); linkInfoJson(i.to<JsonObject>()); snprintf(v, sizeof v, "%s", i["fw"] | "ready"); }
  else if (!strcmp(name, "i2c")) { if (!strcmp(note, "nothing on the bus")) { strcpy(v, "none"); how = NONE; } else { const char *sp = strchr(note, ' '); strncpy(v, sp ? sp + 1 : note, sizeof v - 1); if (char *c = strchr(v, ',')) *c = 0; } }   // "77 bme688, ..."
  else if (!strcmp(name, "camera")) strncpy(v, note, sizeof v - 1);
  v[sizeof v - 1] = 0;
  add(title, how, v);
#else
  s_part = -1;
#endif
  return true;
}

void text(int x, int y, const char *s, uint16_t c) { display.setCursor(x, y); display.setTextColor(c); display.print(s); }

// NICKOSCOPE, MATRIX, and the beam of a scope between them. run: 0..1, how far the beam has come.
void name(float run, uint32_t t) {
  display.setTextSize(2);
  static const char kName[] = "NICKOSCOPE";
  for (int i = 0; i < 10; i++) {
    const float k = i / 9.0f;
    char c[2] = {kName[i], 0};
    text(4 + i * 12, 6, c, rgb(255, (int)(190 - 110 * k), (int)(60 + 120 * k)));
  }
  display.setTextSize(1);
  static const char kMatrix[] = "MATRIX";
  for (int i = 0; i < 6; i++) { char c[2] = {kMatrix[i], 0}; text(22 + i * 15, 51, c, kText); }
  const int to = (int)(run * kW);
  int was = -1;
  for (int x = 0; x < to; x++) {
    const float a = sinf(x * 0.0495f) * 0.55f + 0.45f;                       // swells and sinks along the screen
    const int y = 36 - (int)lroundf(9.0f * a * sinf(x * 0.27f - t * 0.006f));
    const int near = to - x;                                                // the beam's head is white
    const uint16_t c = near < 4 && run < 1 ? rgb(255, 255, 255) : rgb(40, 255, 150);
    if (was >= 0 && abs(y - was) > 1) display.drawFastVLine(x, min(y, was), abs(y - was), rgb(16, 120, 70));
    display.drawPixel(x, y, c);
    was = y;
  }
}

void log(uint32_t now) {
  display.setTextSize(1);
  text(0, 0, "NICKOSCOPE", kAmber);
  text(66, 0, "MATRIX", kText);
  if (now / 400 % 2) display.fillRect(122, 0, 5, 7, kGreen);                // it works
  display.drawFastHLine(0, 8, kW, rgb(70, 50, 120));
  const int from = s_n > kRows ? s_n - kRows : 0;
  // A new line pushes the others up, a pixel at a time.
  const int slide = s_n > kRows ? max(0, kRow - (int)((now - s_lineMs) * kRow / 120)) : 0;
  for (int i = from; i < s_n; i++) {
    const Line &l = s_lines[i];
    const int y = kTop + (i - from) * kRow + slide;
    if (y > 57) continue;
    text(0, y, l.what, kText);
    const int w = (int)strlen(l.value) * 6, x = 120 - w, end = (int)strlen(l.what) * 6;
    for (int d = end + 2; d < x - 2; d += 4) display.drawPixel(d, y + 6, rgb(60, 55, 80));
    text(x, y, l.value, l.how == OK ? kGreen : l.how == BAD ? kRed : kDim);
    const uint16_t c = l.how == OK ? kGreen : l.how == BAD ? kRed : kDim;
    if (l.how == OK) display.fillRect(123, y + 2, 4, 4, c); else display.drawRect(123, y + 2, 4, 4, c);
  }
}

void go(Stage s) {
  s_stage = s;
  s_ms = millis();
  if (s == OVER) { heap_caps_free(s_lines); s_lines = nullptr; s_n = 0; }
}
}  // namespace

void bootBegin() {
  go(SETUP);
  display.clearDisplay();
  name(1, 0);
  display.display();
}

void bootStep(const char *what) {
  if (s_stage != SETUP) return;
  display.clearDisplay();
  name(1, millis());
  display.fillRect(0, 50, kW, 14, 0);
  display.setTextSize(1);
  text((kW - (int)strlen(what) * 6) / 2, 54, what, kDim);
  display.display();
}

void bootLogStart() { if (s_stage == SETUP) {
    s_lines = (Line *)heap_caps_calloc(kMost, sizeof(Line), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    s_n = s_item = s_part = s_late = 0;
    go(s_lines ? NAME : OVER);
  } }
bool bootActive() { return s_stage != OVER && s_stage != SETUP; }
void bootSkip() { if (bootActive()) go(OVER); }

void bootRender() {
  const uint32_t now = millis(), t = now - s_ms;
  switch (s_stage) {
  case NAME:
    name(min(1.0f, t / (float)kNameMs), now);
    if (t > kNameMs + 300) { go(LOG); s_lineMs = now - kLineMs; }
    break;
  case LOG:
    if (now - s_lineMs >= kLineMs) {
      const int before = s_n;
      while (s_n == before && s_item >= 0) if (!own(s_item++)) s_item = -1;            // a build without some of them has no such lines
      if (s_n != before) s_lineMs = now;
      else if (s_part >= 0) { if (sense() && s_n != before) s_lineMs = now; }
      if (s_part < 0 && s_n == before) {
        while (s_n == before && late(s_late)) s_late++;
        if (s_n != before) { s_late++; s_lineMs = now; } else go(READ);
      }
    }
    log(now);
    if (s_stage == LOG && s_n == 0) break;
    if (s_stage == LOG && now - s_lineMs > 1500) {                          // waiting for the Sense
      const int k = (int)(now / 300 % 4);
      display.fillRect(0, 55, kW, 9, 0);
      display.setTextSize(1);
      text(0, 56, "SENSE", kText);
      for (int i = 0; i < k; i++) text(32 + i * 6, 56, ".", kAmber);
    }
    break;
  case READ:
    log(now);
    if (t > kReadMs) go(END);
    break;
  case END:
    name(min(1.0f, t / (float)kNameMs), now);
    if (t > kEndMs) go(OVER);
    break;
  default: break;
  }
}
#endif
