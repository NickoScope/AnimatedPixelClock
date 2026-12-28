#include "yachtradar.h"
#include "../util/psram_state.h"

#if defined(YACHTRADAR_ENABLED)

#include <Arduino.h>
#include <ArduinoJson.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include "../config/key_file.h"
#include <HTTPClient.h>
#include <LittleFS.h>
#include <esp_heap_caps.h>
#include <math.h>
#include <string.h>

#include "../display/display.h"
#include "../net/net_broker.h"
#include "../agent/agent_roots.h"
#include "ports.h"
#include "../fonts/picopixel_fb.h"

#include "../util/psram_json.h"
#include "../fonts/sys_text.h"


// ---------------------------------------------------------------- the ports
// Each has a chart of its own, made by tools/yr_ports.py; the ring is as many km out as the port says.
static const uint8_t YR_PORTS = sizeof kYrPorts / sizeof kYrPorts[0];
static const uint8_t YR_CANNES = 4;
static const char *const YR_PORT_FILE = "/yr_port";
static uint8_t s_port = YR_CANNES;
static inline const YrPort &port() { return kYrPorts[s_port]; }

// Panel layout. Left half is the plot, right half the table.
static const int16_t YR_CX      = 31;
static const int16_t YR_CY      = 32;
static const int16_t YR_R_PX    = 31;
static const int16_t YR_X_TABLE = 66;
static const int16_t YR_X_RIGHT = 126;
static const int16_t YR_GAP     = 3;
static const int16_t YR_Y_TITLE = 1;
static const int16_t YR_Y_SUB   = 7;
static const int16_t YR_Y_RULE  = 15;
static const int16_t YR_Y_ROW0  = 17;
static const int16_t YR_ROW_H   = 7;

// A vessel drops off the plot after this long without a position report.
// fx34 uses five minutes: under ITU-R M.1371 an anchored vessel reports about
// every three, so this is under two periods and a lost packet can blink a
// stationary boat. Kept deliberately - a ghost of a departed vessel is worse.
static const uint32_t YR_TTL_MS = 5UL * 60UL * 1000UL;

// AIS ship types: 36 sailing, 37 pleasure craft. Not an admission filter - type
// and length arrive with ShipStaticData, minutes after the first position, so
// filtering on them at the door is the empty-screen bug all over again. They
// decide who gets evicted when the table is full instead.
static const uint8_t  YR_TYPE_SAIL     = 36;
static const uint8_t  YR_TYPE_PLEASURE = 37;
static const uint16_t YR_MIN_LENGTH_M  = 24;

struct YrVessel {
  uint32_t mmsi;
  float    lat, lon;
  float    sog;
  uint16_t length_m;
  uint8_t  ship_type;
  char     name[YR_NAME_LEN];
  uint32_t last_seen;
  float    cog;                // degrees, or -1
  uint32_t first_seen;
  uint32_t last_ping;          // millis() when the sweep last crossed it, 0 = never
};

// A table for each port, so that a port looked at a minute ago is there at once.
static PSRAM_ARRAY(YrVessel, s_all, [sizeof kYrPorts / sizeof kYrPorts[0]][YR_MAX_VESSELS]);
static uint8_t      s_counts[sizeof kYrPorts / sizeof kYrPorts[0]] = {};
#define s_v     (s_all[s_port])
#define s_count (s_counts[s_port])
// Vessels admitted to a table since boot. A boat that leaves and returns is counted twice.
static uint32_t     s_logged   = 0;
// What the server says, so that an empty screen can be told apart.
static uint32_t     s_asked    = 0;          // questions answered since boot, well or badly
static uint32_t     s_good     = 0;
static PSRAM_ARRAY(uint16_t, s_heard, [sizeof kYrPorts / sizeof kYrPorts[0]]);       // vessels in the last answer; the table keeps YR_MAX_VESSELS of them
static PSRAM_ARRAY(uint32_t, s_goodMs, [sizeof kYrPorts / sizeof kYrPorts[0]]);      // when each port was last heard, 0 never
static int32_t      s_code     = 0;
static PSRAM_ARRAY(char, s_err, [64]);
static bool         s_open     = false;
static bool         s_noKey    = false;
static uint8_t      s_scroll   = 0;      // first table row shown
// By length, longest first: the owner's order for the list (2026-09-14). The
// knob and the portal can still switch to range.
static bool         s_bySize   = true;    // false = by range
static String       s_key;                   // loop() only, as everything here

// ---------------------------------------------------------------- vessels
static YrVessel *find(uint32_t mmsi) {
  for (uint8_t i = 0; i < s_count; i++)
    if (s_v[i].mmsi == mmsi) return &s_v[i];
  return NULL;
}

static void kmFrom(const YrVessel &v, uint32_t now, float *x, float *y) {      // east and north of the middle of the port
  *x = (v.lon - port().lon) * 111.320f * cosf(port().lat * (float)DEG_TO_RAD);
  *y = (v.lat - port().lat) * 110.574f;
  if (v.sog < 0.5f || v.cog < 0) return;
  // Heard every half a minute: meanwhile it goes on as it went, two minutes at the most.
  const uint32_t ms = now - v.last_seen;
  const float km = v.sog * 1.852f * (float)(ms < 120000 ? ms : 120000) / 3600000.0f;
  *x += km * sinf(v.cog * (float)DEG_TO_RAD); *y += km * cosf(v.cog * (float)DEG_TO_RAD);
}
static float distKm(const YrVessel &v) { float x, y; kmFrom(v, millis(), &x, &y); return sqrtf(x * x + y * y); }

// ---------------------------------------------------------------- the kinds
// What the owner wants to see. By the type a vessel gives of itself (ITU-R M.1371, table 53) and its length: neither is checked by
// anybody. A yacht of 24 m that says "other", or nothing, is a yacht here: at the Riviera most of those are.
struct YrKind { const char *id, *name; };
static const YrKind kKinds[] = {{"all", "ALL"}, {"yachts", "YACHTS"}, {"super", "YACHTS 24M+"}, {"mega", "YACHTS 60M+"}, {"sail", "SAIL"},
  {"passenger", "PASSENGER"}, {"cargo", "CARGO"}, {"military", "MILITARY"}, {"police", "POLICE"}, {"rescue", "RESCUE"}, {"work", "WORK"}, {"fishing", "FISHING"}, {"moving", "UNDER WAY"}};
static const uint8_t YR_KINDS = sizeof kKinds / sizeof kKinds[0];
static uint8_t s_kind = 0;
static bool ofKind(const YrVessel &v, uint8_t k) {
  const uint8_t t = v.ship_type;
  const bool vague = t < 20 || t >= 90;                              // not given, reserved, "other"
  const bool yacht = t == YR_TYPE_SAIL || t == YR_TYPE_PLEASURE || (vague && v.length_m >= YR_MIN_LENGTH_M);
  switch (k) {
  case 0:  return true;
  case 1:  return yacht;
  case 2:  return yacht && v.length_m >= YR_MIN_LENGTH_M;
  case 3:  return yacht && v.length_m >= 60;
  case 4:  return t == YR_TYPE_SAIL;
  case 5:  return (t >= 40 && t < 50) || (t >= 60 && t < 70);        // high speed craft are ferries here
  case 6:  return t >= 70 && t < 90;                                 // cargo and tankers
  case 7:  return t == 35;
  case 8:  return t == 55;
  case 9:  return t == 51 || t == 58;                                // search and rescue, medical
  case 10: return (t >= 31 && t <= 34) || t == 50 || (t >= 52 && t <= 54) || t == 56 || t == 57 || t == 59;      // tugs, pilots, tenders, divers
  case 11: return t == 30;
  default: return v.sog >= 0.5f;
  }
}

static YrVessel *slotFor(uint32_t mmsi) {
  if (YrVessel *v = find(mmsi)) return v;
  if (s_count >= YR_MAX_VESSELS) return nullptr;            // as many as are asked for
  YrVessel *v = &s_v[s_count++];
  memset(v, 0, sizeof(*v));
  v->mmsi = mmsi;
  v->first_seen = millis();
  s_logged++;
  return v;
}

// The ones of the chosen kind, in the order of the list: made anew when something changed, not every frame.
static PSRAM_ARRAY(uint8_t, s_order, [YR_MAX_VESSELS]);
static uint8_t s_shown = 0;
static bool    s_stale = true;
static void expire() {
  const uint32_t now = millis();
  uint8_t w = 0;
  for (uint8_t i = 0; i < s_count; i++)
    if (now - s_v[i].last_seen < YR_TTL_MS) s_v[w++] = s_v[i];
  if (w != s_count) s_stale = true;
  s_count = w;
}

static YrMotion motionOf(const YrVessel &v) {
  if (v.sog < 0.5f) return YR_ANCHORED;
  if (v.sog < 3.0f) return YR_MANOEUVRE;
  return YR_UNDERWAY;
}

// ---------------------------------------------------------------- the feed
// Pelyr's HTTPS API (dashboard.pelyr.com/en/docs/api): every vessel in a box, a question at a time by the network broker, no
// connection that stays. Free for non-commercial use with the owner's own key, two questions a minute, and Pelyr has to be
// named (the portal does). aisstream.io, which was here until 2.25.0, ends on 2026-12-31 and had given nothing for Cannes since
// 2 October. Only the port on the screen is asked about, and only while the page is up. Measured 2026-12-28: 36 to 171 vessels
// a port, 450 B each, nearly all with a name and a length.
#if defined(AGENT_TEST_HOST)
#define YR_HOST AGENT_TEST_HOST ":8797"                     // the twin's: tools/yr_fake_pelyr.py
#define YR_ROOTS nullptr
#else
#define YR_HOST "api.pelyr.com"
#define YR_ROOTS kAgentRootsPem
#endif
static const uint32_t YR_EVERY_MS = 32000;                  // two a minute, with a little to spare
static const uint16_t YR_ASK_MAX  = YR_MAX_VESSELS;                    // 113 KB of the mailbox's 128
static uint32_t s_askMs[2] = {0, 0};                        // the last two questions: a third within a minute is refused there
static uint32_t s_nextMs = 0, s_seq = 0;
static uint8_t  s_askPort = 0, s_fails = 0;
static bool     s_busy = false, s_fromTop = false;            // s_fromTop: the first ships of this port: the list begins at its head
static uint32_t s_saveMs = 0;                               // the port is written down once the knob rests

static bool askNow(uint32_t now) {
  if (s_askMs[0] && now - s_askMs[0] < 61000) return false;
  char url[NB_URL_MAX], auth[140];
  const YrPort &p = port();
  const float k = p.km * 1.12f, la = k / 110.574f, lo = k / (111.320f * cosf(p.lat * (float)DEG_TO_RAD));      // the corners of the chart too
  snprintf(url, sizeof url, "https://" YR_HOST "/v1/vessels?bbox=%.4f,%.4f,%.4f,%.4f&max=%u", p.lon - lo, p.lat - la, p.lon + lo, p.lat + la, YR_ASK_MAX);
  snprintf(auth, sizeof auth, "Bearer %s", s_key.c_str());
  NbRequest q = {};
  q.url = url; q.auth = auth; q.caCert = YR_ROOTS; q.timeoutMs = 12000;
  const bool ok = nbSubmitRequest(NB_SHIPS, q, true);
  memset(auth, 0, sizeof auth);
  if (!ok) return false;
  s_askMs[0] = s_askMs[1]; s_askMs[1] = now ? now : 1;
  s_askPort = s_port; s_busy = true;
  return true;
}

// The whole picture each time: who is not in it has left.
static bool takeAnswer(const char *body, size_t len, uint32_t now) {
  JsonDocument only(psramJson());
  JsonObject o = only["vessels"][0].to<JsonObject>();
  o["mmsi"] = true;
  for (const char *k : {"lat", "lon", "sog", "cog"}) o["position"][k] = true;
  for (const char *k : {"name", "type", "length"}) o["static"][k] = true;
  JsonDocument d(psramJson());
  if (deserializeJson(d, body, len, DeserializationOption::Filter(only)) || !d["vessels"].is<JsonArray>()) return false;
  const uint8_t shown = s_port;
  s_port = s_askPort;                                       // the owner may have turned on meanwhile: it is that port's answer
  uint16_t heard = 0;
  for (JsonObjectConst x : d["vessels"].as<JsonArrayConst>()) {
    JsonObjectConst p = x["position"], s = x["static"];
    const uint32_t mmsi = x["mmsi"] | 0U;
    if (!mmsi || p["lat"].isNull() || p["lon"].isNull()) continue;
    heard++;
    YrVessel in = {};
    in.lat = p["lat"]; in.lon = p["lon"]; in.sog = p["sog"] | 0.0f; in.cog = p["cog"] | -1.0f; in.last_seen = now;
    in.length_m = s["length"] | 0; in.ship_type = s["type"] | 0;
    YrVessel *v = slotFor(mmsi);
    if (!v) continue;
    v->lat = in.lat; v->lon = in.lon; v->sog = in.sog; v->cog = in.cog;
    if (in.length_m)  v->length_m  = in.length_m;
    if (in.ship_type) v->ship_type = in.ship_type;
    if (const char *n = s["name"] | (const char *)nullptr) {
      strncpy(v->name, n, sizeof(v->name) - 1);
      v->name[sizeof(v->name) - 1] = '\0';
      utf8TrimPartial(v->name);
      for (int i = (int)strlen(v->name) - 1; i >= 0 && v->name[i] == ' '; i--) v->name[i] = '\0';
    }
    v->last_seen = now;
  }
  uint8_t w = 0;
  for (uint8_t i = 0; i < s_count; i++) if (s_v[i].last_seen == now) s_v[w++] = s_v[i];
  s_count = w;
  s_heard[s_port] = heard;
  s_stale = true;
  s_goodMs[s_port] = now ? now : 1;
  s_port = shown;
  return true;
}

static void collect(uint32_t now) {
  NbMailbox *mb = nbMailbox(NB_SHIPS);
  if (!mb) return;
  const uint32_t seq = mb->seq.load(std::memory_order_acquire);
  if (seq == s_seq) return;
  s_seq = seq;
  s_busy = false;
  s_asked++;
  s_code = mb->code;
  const bool first = !s_counts[s_askPort];
  if (s_code == HTTP_CODE_OK && takeAnswer(mb->body, mb->bodyLen, now)) {
    s_good++; s_fails = 0; s_err[0] = 0;
    if (s_askPort == s_port && first) s_fromTop = true;
    s_nextMs = s_askPort == s_port ? now + YR_EVERY_MS : now;                                 // turned on meanwhile: now that one
    return;
  }
  const bool key = s_code == 401 || s_code == 403;
  if (key)                snprintf(s_err, sizeof s_err, "Pelyr does not take this key");
  else if (s_code == 429) snprintf(s_err, sizeof s_err, "Pelyr: too many questions in a minute");
  else                    snprintf(s_err, sizeof s_err, "no good answer from Pelyr: %ld", (long)s_code);
  if (s_fails < 4) s_fails++;
  s_nextMs = now + (key ? 300000 : YR_EVERY_MS << s_fails);                                   // up to eight minutes and a half
}

static void readKey() {
  char key[130] = "";
  keyFileGet("yr", "ais", key, sizeof(key));
  // Pelyr's begin with pk_. The same drawer held aisstream's key: that one is nobody's business there.
  s_key = !strncmp(key, "pk_", 3) ? key : "";
  memset(key, 0, sizeof key);
  s_noKey = s_key.isEmpty();
}

bool yachtRadarBegin() {
  if (s_open) return !s_noKey;
  if (s_key.isEmpty()) readKey();
  s_open = true;
  s_fails = 0;
  const uint32_t now = millis();
  s_nextMs = s_goodMs[s_port] && now - s_goodMs[s_port] < YR_EVERY_MS ? s_goodMs[s_port] + YR_EVERY_MS : now;
  return !s_noKey;
}
void yachtRadarStop() { s_open = false; }

void yachtRadarLoop() {
  static bool read = false;
  const uint32_t now = millis();
  if (!read && now > 5000) {
    read = true;
    if (LittleFS.exists(YR_PORT_FILE)) if (File f = LittleFS.open(YR_PORT_FILE, "r")) {
      const int c = f.read() - '0', k = f.read() - 'A';
      if (c >= 0 && c < YR_PORTS) s_port = (uint8_t)c;
      if (k >= 0 && k < YR_KINDS) s_kind = (uint8_t)k;
      s_stale = true;
    }
  }
  if (s_saveMs && (int32_t)(now - s_saveMs) >= 0) {
    s_saveMs = 0;
    if (File f = LittleFS.open(YR_PORT_FILE, "w")) { f.write((uint8_t)('0' + s_port)); f.write((uint8_t)('A' + s_kind)); }
  }
  if (s_busy) collect(now);
  if (s_open && !s_noKey && !s_busy && (int32_t)(now - s_nextMs) >= 0) askNow(now);
}

// ---------------------------------------------------------------- render
static uint16_t colourFor(const YrVessel &v, uint8_t *r, uint8_t *g, uint8_t *b) {
  uint8_t rr, gg, bb;
  if (v.length_m >= 60)      { rr = 255; gg = 190; bb =  40; }   // mega, amber
  else switch (motionOf(v)) {
  case YR_ANCHORED:          { rr =  60; gg = 255; bb =  90; } break;
  case YR_MANOEUVRE:         { rr =   0; gg = 255; bb = 210; } break;
  default:                   { rr = 255; gg = 120; bb = 255; } break;
  }
  if (r) *r = rr; if (g) *g = gg; if (b) *b = bb;
  return display.color565(rr, gg, bb);
}

// Blend against the baked map rather than over it. The basemap is in flash, so
// the pixel underneath is known exactly - which is what lets a vessel carry a
// sub-pixel halo instead of snapping to the pixel grid. On a 64 px chart that
// halo is the only resolution left to spend.
static void blendOverMap(int16_t x, int16_t y, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
  if (a == 0 || x < 0 || x >= YR_MAP_W || y < 0 || y >= YR_MAP_H) return;
  const uint16_t m = port().map[y * YR_MAP_W + x];
  const uint8_t mr = (uint8_t)((m >> 8) & 0xF8);
  const uint8_t mg = (uint8_t)((m >> 3) & 0xFC);
  const uint8_t mb = (uint8_t)((m << 3) & 0xF8);
  const uint16_t ia = (uint16_t)(255 - a);
  display.drawPixelRGB888(x, y,
      (uint8_t)((mr * ia + r * a) / 255),
      (uint8_t)((mg * ia + g * a) / 255),
      (uint8_t)((mb * ia + b * a) / 255));
}

// Wu-style 2x2 split of a fractional position, in 1/256 units.
static void softDot(float fx, float fy, uint8_t r, uint8_t g, uint8_t b, float alpha) {
  const int16_t x0 = (int16_t)floorf(fx), y0 = (int16_t)floorf(fy);
  const float ax = fx - x0, ay = fy - y0;
  blendOverMap(x0,     y0,     r, g, b, (uint8_t)(255.0f * alpha * (1 - ax) * (1 - ay)));
  blendOverMap(x0 + 1, y0,     r, g, b, (uint8_t)(255.0f * alpha *      ax  * (1 - ay)));
  blendOverMap(x0,     y0 + 1, r, g, b, (uint8_t)(255.0f * alpha * (1 - ax) *      ay));
  blendOverMap(x0 + 1, y0 + 1, r, g, b, (uint8_t)(255.0f * alpha *      ax  *      ay));
}

// lat/lon -> panel pixel, via the DAC space the map was baked in.
static void project(const YrVessel &v, float *px, float *py) {
  float x, y;
  kmFrom(v, millis(), &x, &y);
  *px = YR_CX + x * YR_R_PX / port().km;
  *py = YR_CY - y * YR_R_PX / port().km;     // row 0 is the top
}

// Order for the table. The chart already shows where everything is, so the list
// earns its place by answering one of two questions - what is nearest, or what
// is biggest - and the knob picks which.
static float sortKey(uint8_t i) {
  return s_bySize ? -(float)s_v[i].length_m : distKm(s_v[i]);
}
static void refreshOrder(uint32_t now) {
  static uint32_t at = 0;
  static PSRAM_ARRAY(float, key, [YR_MAX_VESSELS]);
  if (!s_stale && (s_bySize || now - at < 2000)) return;       // the nearest change as they sail
  s_stale = false; at = now; s_shown = 0;
  for (uint16_t i = 0; i < s_count; i++) {
    if (!ofKind(s_v[i], s_kind)) continue;
    const float d = sortKey((uint8_t)i);
    int16_t j = (int16_t)s_shown - 1;
    for (; j >= 0 && key[j] > d; j--) { key[j + 1] = key[j]; s_order[j + 1] = s_order[j]; }
    key[j + 1] = d; s_order[j + 1] = (uint8_t)i;
    s_shown++;
  }
}

// ---- sweep and list motion
// The beam turns once per YR_SWEEP_MS, fx34's rate on the flagship (6 s since
// v45.3.12), with a fading afterglow behind it.
static const uint32_t YR_SWEEP_MS     = 6000;
static const int8_t   YR_TRAIL_LINES  = 10;
static const float    YR_TRAIL_STEP   = 4.0f * (float)DEG_TO_RAD;
static const float    YR_TWO_PI       = 6.2831853f;
// A vessel the beam crosses flashes on the chart and in the list: up in 150 ms,
// held to 1100 ms, gone by 1500 ms - fx34's badge timing.
static const uint32_t YR_PING_UP_MS   = 150;
static const uint32_t YR_PING_HOLD_MS = 1100;
static const uint32_t YR_PING_MS      = 1500;
// A list longer than the screen walks by itself, in a loop: the top row holds
// for YR_ROW_HOLD_MS, then everything slides up one row. At the page's 10 Hz,
// 700 ms is one pixel a frame. The knob chooses the port.
static const uint32_t YR_ROW_HOLD_MS   = 1500;
static const uint32_t YR_ROW_SLIDE_MS  = 700;

static uint32_t s_scrollAnchor = 0;    // the walk counts from here
static float    s_prevSweep    = 0.0f;
static uint32_t s_lastRender   = 0;

bool yachtRadarPort(uint8_t i) {
  if (i >= YR_PORTS) return false;
  if (i == s_port) return true;
  s_port = i;
  s_stale = true;
  s_scroll = 0;
  const uint32_t now = millis();
  s_scrollAnchor = now;
  // What was heard of it less than half a minute ago will do.
  // And a port only passed on the way to another costs none of the two questions a minute.
  s_nextMs = s_goodMs[i] && now - s_goodMs[i] < YR_EVERY_MS ? s_goodMs[i] + YR_EVERY_MS : now + 1200;
  s_saveMs = now + 3000;
  return true;
}
void yachtRadarTurn(int8_t delta) { yachtRadarPort((uint8_t)(((int)s_port + delta % (int)YR_PORTS + YR_PORTS) % YR_PORTS)); }
int yachtRadarPortNamed(const char *name) {               // "Nice", "st tropez", "sttropez"; -1: there is none
  for (uint8_t i = 0; name && i < YR_PORTS; i++) if (!strcasecmp(name, kYrPorts[i].id) || !strcasecmp(name, kYrPorts[i].name)) return i;
  return -1;
}
bool yachtRadarKind(uint8_t k) {
  if (k >= YR_KINDS) return false;
  if (k == s_kind) return true;
  s_kind = k;
  s_stale = true;
  s_scroll = 0;
  s_scrollAnchor = millis();
  s_saveMs = millis() + 3000;
  return true;
}
int yachtRadarKindNamed(const char *name) {
  for (uint8_t i = 0; name && i < YR_KINDS; i++) if (!strcasecmp(name, kKinds[i].id) || !strcasecmp(name, kKinds[i].name)) return i;
  return -1;
}
// The knob: a click chooses the port, one more which vessels, the third comes out.
static uint8_t s_stop = 0;
bool yachtRadarKnobClick(bool entered) { s_stop = entered ? s_stop + 1 : 1; if (s_stop > 2) s_stop = 0; return s_stop != 0; }
const char *yachtRadarKnobHint() { return s_stop == 1 ? "TURN: PORT" : s_stop == 2 ? "TURN: VESSELS" : "TURN: PAGES"; }
void yachtRadarKnob(int8_t d) {
  if (s_stop == 2) yachtRadarKind((uint8_t)(((int)s_kind + d % (int)YR_KINDS + YR_KINDS) % YR_KINDS));
  else yachtRadarTurn(d);
}
void yachtRadarToggleSort() { s_bySize = !s_bySize; s_stale = true; s_scroll = 0; s_scrollAnchor = millis(); }
bool yachtRadarSortsBySize() { return s_bySize; }

static float pingLevel(const YrVessel &v, uint32_t now) {
  if (!v.last_ping) return 0.0f;
  const uint32_t t = now - v.last_ping;
  if (t >= YR_PING_MS)     return 0.0f;
  if (t < YR_PING_UP_MS)   return (float)t / YR_PING_UP_MS;
  if (t < YR_PING_HOLD_MS) return 1.0f;
  return 1.0f - (float)(t - YR_PING_HOLD_MS) / (float)(YR_PING_MS - YR_PING_HOLD_MS);
}

// Did the beam pass bearing a, clockwise from `from` to `to`?
static bool swept(float from, float to, float a) {
  if (to >= from) return a > from && a <= to;
  return a > from || a <= to;                 // wrapped past north
}

static void drawSweep(float theta) {
  // Oldest first, so the bright leading edge wins where the lines overlap.
  for (int8_t k = YR_TRAIL_LINES - 1; k >= 0; k--) {
    const float a = theta - k * YR_TRAIL_STEP;
    const uint8_t alpha = k == 0 ? 200 : (uint8_t)(100 * (YR_TRAIL_LINES - k) / YR_TRAIL_LINES);
    const float sx = sinf(a), cy = cosf(a);
    for (int16_t r = 2; r <= YR_R_PX; r++)
      blendOverMap((int16_t)lroundf(YR_CX + r * sx), (int16_t)lroundf(YR_CY - r * cy),
                   120, 255, 170, alpha);
  }
}

static uint8_t towardWhite(uint8_t c, float f) { return (uint8_t)(c + (255 - c) * f); }

static void drawRow(const YrVessel &v, int16_t top, uint32_t now, uint16_t dim) {
  int16_t bx, by; uint16_t bw, bh;
  const int16_t base = top + 4;
  uint8_t r, g, b; colourFor(v, &r, &g, &b);
  const float f = pingLevel(v, now);
  if (f > 0.0f) {
    // The swept vessel's row lights up with its dot: a tinted bar under it and
    // the text pushed towards white, fading together.
    display.fillRect(YR_X_TABLE - 2, top, YR_X_RIGHT - YR_X_TABLE + 4, YR_ROW_H - 1,
                     display.color565((uint8_t)(r * f * 0.35f), (uint8_t)(g * f * 0.35f),
                                      (uint8_t)(b * f * 0.35f)));
    r = towardWhite(r, f); g = towardWhite(g, f); b = towardWhite(b, f);
  }
  const uint16_t c = display.color565(r, g, b);

  // Length is the one number worth the width - it is what separates a tender
  // from a superyacht - so it is drawn first and the name takes what is left.
  // Until the vessel's static data arrives (minutes, for some) a dim "--"
  // holds its place.
  char len[6];
  if (v.length_m) snprintf(len, sizeof(len), "%uM", (unsigned)v.length_m);
  else            strncpy(len, "--", sizeof(len));
  display.getTextBounds(len, 0, 0, &bx, &by, &bw, &bh);
  const uint16_t lenW = bw;
  display.setTextColor(v.length_m ? c : dim);
  display.setCursor(YR_X_RIGHT - (int16_t)bw, base);
  display.print(len);

  char nm[YR_NAME_LEN];
  if (v.name[0]) { strncpy(nm, v.name, sizeof(nm) - 1); nm[sizeof(nm) - 1] = '\0'; utf8TrimPartial(nm); }
  else snprintf(nm, sizeof(nm), "%06lu", (unsigned long)(v.mmsi % 1000000UL));
  const int16_t room = (YR_X_RIGHT - (int16_t)lenW - YR_GAP) - YR_X_TABLE;
  for (;;) {
    if (nm[0] == '\0') break;
    display.getTextBounds(nm, 0, 0, &bx, &by, &bw, &bh);
    if ((int16_t)bw <= room) break;
    // Same rule as the flight board's city column, and for the same reason:
    // a shaved word reads as a typo. Drop trailing words; if the first one
    // still will not fit, show nothing rather than half of it.
    char *sp = strrchr(nm, ' ');
    if (sp == NULL) { nm[0] = '\0'; break; }
    *sp = '\0';
  }
  display.setTextColor(c);
  display.setCursor(YR_X_TABLE, base);
  display.print(nm);
}

void yachtRadarRender() {
  display.fillScreen(0);
  display.setFont(&PicopixelFB);
  display.setTextWrap(false);
  display.setTextSize(1);   // sticky: animated clocks leave it at 3

  const uint16_t white = display.color565(255, 255, 255);
  const uint16_t dim   = display.color565(110, 122, 128);
  const uint32_t now   = millis();

  // --- left: the chart ---
  // Blitted, not drawn: sea shaded by measured depth, land by measured
  // elevation with a hillshade, shoreline on top. The shading, the fill and
  // the anti-aliasing are settled at build time by tools/yr_ports.py -
  // what remains here is 4096 drawPixel calls a frame, which is not free but
  // is a copy rather than a computation.
  const uint16_t *const map = port().map;
  for (int16_t y = 0; y < YR_MAP_H; y++)
    for (int16_t x = 0; x < YR_MAP_W; x++)
      display.drawPixel(x, y, map[y * YR_MAP_W + x]);

  const float theta = YR_TWO_PI * (float)(now % YR_SWEEP_MS) / (float)YR_SWEEP_MS;
  if (now - s_lastRender > 500) s_prevSweep = theta;   // back on the page: no burst of stale pings
  s_lastRender = now;
  drawSweep(theta);

  display.setTextColor(display.color565(200, 230, 255));
  display.setCursor(YR_CX - 1, 0 + 4);      display.print('N');
  display.setCursor(YR_CX - 1, 57 + 4);     display.print('S');
  display.setCursor(1, YR_CY - 3 + 4);      display.print('W');
  display.setCursor(57, YR_CY - 3 + 4);     display.print('E');

  expire();
  refreshOrder(now);
  const uint8_t *const idx = s_order;
  const uint8_t n = s_shown;

  for (uint8_t i = n; i-- > 0;) {                     // the first of the list last, so on top
    YrVessel &v = s_v[idx[i]];
    float fx, fy; project(v, &fx, &fy);
    const int16_t ix = (int16_t)lroundf(fx), iy = (int16_t)lroundf(fy);
    if (ix < 0 || ix >= YR_MAP_W || iy < 0 || iy >= YR_MAP_H) continue;

    float bearing = atan2f(fx - YR_CX, YR_CY - fy);   // 0 = north, clockwise
    if (bearing < 0) bearing += YR_TWO_PI;
    if (swept(s_prevSweep, theta, bearing)) v.last_ping = now ? now : 1;
    const float f = pingLevel(v, now);

    uint8_t r, g, b; colourFor(v, &r, &g, &b);

    // A dark ring first: over a coloured chart a bright dot alone reads as part
    // of the map, and the vessels are the point of the page.
    for (int8_t dx = -1; dx <= 1; dx++)
      for (int8_t dy = -1; dy <= 1; dy++)
        if (dx || dy) blendOverMap(ix + dx, iy + dy, 0, 0, 0, 90);

    if (f > 0.0f) {
      // Swept: the hull flares - a ring in its own colour and a cross beyond it,
      // both fading with the flash.
      const uint8_t ring = (uint8_t)(230.0f * f);
      for (int8_t dx = -1; dx <= 1; dx++)
        for (int8_t dy = -1; dy <= 1; dy++)
          if (dx || dy) blendOverMap(ix + dx, iy + dy, r, g, b, ring);
      blendOverMap(ix - 2, iy, r, g, b, ring / 2);
      blendOverMap(ix + 2, iy, r, g, b, ring / 2);
      blendOverMap(ix, iy - 2, r, g, b, ring / 2);
      blendOverMap(ix, iy + 2, r, g, b, ring / 2);
    }

    softDot(fx, fy, r, g, b, 0.5f);                  // sub-pixel halo
    blendOverMap(ix, iy, towardWhite(r, f), towardWhite(g, f), towardWhite(b, f), 255);
    if (v.length_m >= 60) {                          // mega: size at a glance
      blendOverMap(ix - 1, iy, r, g, b, 190);
      blendOverMap(ix + 1, iy, r, g, b, 190);
      blendOverMap(ix, iy - 1, r, g, b, 190);
      blendOverMap(ix, iy + 1, r, g, b, 190);
    }
  }
  s_prevSweep = theta;

  // --- right: the table ---
  // Rows first, then the header over whatever slid up under it.
  if (s_fromTop) { s_fromTop = false; s_scroll = 0; s_scrollAnchor = now; }
  const bool walking = n > YR_TABLE_ROWS;
  uint8_t first = 0;
  int16_t slide = 0;
  if (walking) {
    const uint32_t cycle = YR_ROW_HOLD_MS + YR_ROW_SLIDE_MS;
    const uint32_t t = (int32_t)(now - s_scrollAnchor) > 0 ? now - s_scrollAnchor : 0;
    first = (uint8_t)((s_scroll + t / cycle) % n);
    const uint32_t in = t % cycle;
    if (in > YR_ROW_HOLD_MS) slide = (int16_t)((in - YR_ROW_HOLD_MS) * YR_ROW_H / YR_ROW_SLIDE_MS);
  } else {
    s_scroll = 0;
  }
  const uint8_t rows = walking ? (uint8_t)(YR_TABLE_ROWS + 2) : n;
  for (uint8_t i = 0; i < rows; i++) {
    const int16_t top = YR_Y_ROW0 + i * YR_ROW_H - slide;
    if (top >= 64) break;
    drawRow(s_v[idx[(first + i) % n]], top, now, dim);
  }

  display.fillRect(YR_X_TABLE - 2, 0, 128 - (YR_X_TABLE - 2), YR_Y_ROW0 - 1, 0);
  display.setTextColor(white);
  display.setCursor(YR_X_TABLE, YR_Y_TITLE + 4);
  display.print(port().name);
  // Where among the ports: six dots, the lit one is this.
  for (uint8_t i = 0; i < YR_PORTS; i++) display.drawPixel(YR_X_RIGHT - (YR_PORTS - 1 - i) * 2, YR_Y_TITLE + 2, i == s_port ? white : display.color565(60, 70, 76));

  char sub[24];
  if (s_noKey)                 strncpy(sub, "NO PELYR KEY", sizeof(sub));
  else if (!s_goodMs[s_port] && s_err[0])  strncpy(sub, "NO ANSWER", sizeof(sub));
  else if (!s_goodMs[s_port] && !s_busy && s_askMs[0] && now - s_askMs[0] < 61000) snprintf(sub, sizeof(sub), "IN %lu S", (unsigned long)((61999 - (now - s_askMs[0])) / 1000));
  else if (!s_goodMs[s_port])  strncpy(sub, "LOADING", sizeof(sub));
  else if (now - s_goodMs[s_port] > 180000) snprintf(sub, sizeof(sub), "%lu MIN AGO", (unsigned long)((now - s_goodMs[s_port]) / 60000));
  else if (!s_kind)            snprintf(sub, sizeof(sub), "%u NOW  BY %s", (unsigned)n, s_bySize ? "SIZE" : "RANGE");
  else                         snprintf(sub, sizeof(sub), "%s %u", kKinds[s_kind].name, (unsigned)n);
  sub[sizeof(sub) - 1] = '\0';
  display.setTextColor(dim);
  display.setCursor(YR_X_TABLE, YR_Y_SUB + 4);
  display.print(sub);
  display.drawFastHLine(YR_X_TABLE - 1, YR_Y_RULE, YR_X_RIGHT - YR_X_TABLE + 1,
                        display.color565(40, 48, 54));

  display.setFont(NULL);   // other pages draw with the built-in font
}

bool     yachtRadarHasData() { return s_count > 0; }

void yachtRadarSetSortBySize(bool bySize) {
  if (bySize != s_bySize) yachtRadarToggleSort();
}

void yachtRadarKeyChanged() {                // the portal's Keys page
  if (s_key.length()) memset(const_cast<char *>(s_key.c_str()), 0, s_key.length());
  s_key = String();
  readKey();
  s_err[0] = 0;
  s_fails = 0;
  s_nextMs = millis();
}

void yachtRadarStatusJson(JsonObject out) {
  if (s_key.isEmpty()) readKey();
  out["keyPresent"] = !s_noKey;
  out["source"]     = "AIS data from Pelyr (pelyr.com), Pelyr Data Licence 2.0";
  out["port"]       = port().id;
  out["portName"]   = port().name;
  JsonArray ports = out["ports"].to<JsonArray>();
  for (const YrPort &p : kYrPorts) { JsonObject o = ports.add<JsonObject>(); o["id"] = p.id; o["name"] = p.name; }
  out["open"]       = s_open;               // it asks only while the page is on screen
  out["connected"]  = s_goodMs[s_port] && millis() - s_goodMs[s_port] < 180000;
  refreshOrder(millis());
  out["kind"]       = kKinds[s_kind].id;
  JsonArray kinds = out["kinds"].to<JsonArray>();
  for (uint8_t k = 0; k < YR_KINDS; k++) {
    uint16_t many = 0;
    for (uint8_t i = 0; i < s_count; i++) many += ofKind(s_v[i], k);
    JsonObject o = kinds.add<JsonObject>(); o["id"] = kKinds[k].id; o["name"] = kKinds[k].name; o["count"] = many;
  }
  out["count"]      = s_shown;               // of the chosen kind
  out["heard"]      = s_heard[s_port];      // in the port, of all kinds
  out["logged"]     = s_logged;
  out["asked"]      = s_asked;
  out["good"]       = s_good;
  out["code"]       = s_code;
  if (s_err[0]) out["error"] = (const char *)s_err;
  out["bySize"]     = s_bySize;
  if (s_goodMs[s_port]) out["age"] = (millis() - s_goodMs[s_port]) / 1000UL;
  JsonArray list = out["vessels"].to<JsonArray>();
  for (uint8_t k = 0; k < s_shown && k < 40; k++) {              // the first forty are enough for a page and for the agent
    const YrVessel &v = s_v[s_order[k]];
    JsonObject o = list.add<JsonObject>();
    if (v.name[0]) o["name"] = (const char *)v.name;
    else           o["mmsi"] = v.mmsi;
    o["km"]  = distKm(v);
    { float x, y; kmFrom(v, millis(), &x, &y); o["x"] = x; o["y"] = y; if (v.cog >= 0) o["cog"] = v.cog; }      // km east and north of the port's middle
    o["sog"] = v.sog;
    if (v.length_m) o["len"] = v.length_m;
    o["m"]   = (uint8_t)motionOf(v);          // 0 anchored, 1 manoeuvring, 2 under way
    if (v.length_m) o["len"] = v.length_m;    // metres, once static data has come
  }
}

#endif  // YACHTRADAR_ENABLED
