#pragma once
// The aircraft over Cannes: adsb.fi's answer into a list, and what each of them is. Plain C++ and ArduinoJson, no Arduino:
// tools/sky/check_sky.py drives it on the Mac. The fetching is sky.cpp, the Lua table sky_lua.cpp.

#include <ArduinoJson.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SKY_LAT 43.55f          // the middle of the chart baked into the screen: the town, not the house
#define SKY_LON 7.01f
#define SKY_MAX 40              // the nearest ones are kept
#define SKY_NO_ALT (-9999)

enum SkyKind : uint8_t { SKY_PRIVATE = 0, SKY_AIRLINE, SKY_MILITARY, SKY_POLICE, SKY_AMBULANCE };
static inline const char *skyKindName(uint8_t k) {
  static const char *const n[] = {"private", "airline", "military", "police", "ambulance"};
  return n[k <= SKY_AMBULANCE ? k : 0];
}

struct SkyPlane {
  char    hex[8], call[10], type[6], squawk[5];
  uint8_t kind;
  bool    heli, emergency;
  int8_t  climb;
  float   lat, lon, km;         // km from the middle
  int16_t track, kmh;           // -1: not told
  int32_t alt;                  // metres, or SKY_NO_ALT
  const char *who;              // a literal, or nullptr
};
struct SkyList {
  uint32_t rev;                 // 0: nothing yet
  uint32_t atMs;                // when these positions were true
  uint16_t heard;               // in the air, in the whole answer
  uint8_t  n;
  SkyPlane p[SKY_MAX];
};

static inline bool skyStarts(const char *s, const char *with) { return !strncmp(s, with, strlen(with)); }
static inline bool skyDigit(char c) { return c >= '0' && c <= '9'; }

// Helicopters that do not say so by their category: ICAO type designators (Doc 8643).
static inline bool skyHeliType(const char *t) {
  static const char *const k[] = {"EC20", "EC25", "EC30", "EC35", "EC45", "EC55", "EC75", "AS32", "AS3B", "AS50", "AS55", "AS65", "PUMA", "H160", "NH90", "TIGR",
                                  "GAZL", "ALO2", "ALO3", "A109", "A119", "A139", "A149", "A169", "A189", "EH10", "LYNX", "R22", "R44", "R66",
                                  "B06", "B407", "B412", "B429", "B505", "S76", "S92", "H60", "H64", "H47", "G2CA", "EXPL", "B105", "BK17", "H500"};
  for (const char *x : k) if (!strcmp(t, x)) return true;
  return false;
}

// Who it is. The French services by their marks and callsigns, not guessed:
//   F-ZB, customs AA-ES and GA-LZ, civil security ET-FZ and MA-ZZ (order of 3 May 2013, annex of 5 July 2024), with F-ZBEG apart;
//   PELIC, MILAN, BENGA, DRAG: carteincendiefrance.fr/moyens-de-lutte/indicatifs-et-immatriculations
//   F-MJ, CHOUC, GENDAR, SAMU: inondationfrance.fr/comprendre/comment-nous-suivons-les-helicopteres-ads-b
//   FGN gendarmerie, FDO customs: wiki.ivao.fr, "Liste d'indicatifs d'appel operations speciales"
// A callsign counts only from a French address: Italian firemen send DRAGO as well, and CHX is an Austrian rescue helicopter.
static inline uint8_t skyKind(uint32_t hex, const char *call, const char *reg, bool heli, bool mil, const char **who) {
  const bool french = hex >= 0x380000 && hex <= 0x3BFFFF;
  *who = nullptr;
  if (skyStarts(reg, "F-ZB") && strlen(reg) == 6) {
    const char *z = reg + 4;
    const bool customs = strcmp(z, "EG") && ((strcmp(z, "AA") >= 0 && strcmp(z, "ES") <= 0) || (strcmp(z, "GA") >= 0 && strcmp(z, "LZ") <= 0));
    *who = customs ? "ТАМОЖНЯ" : "СПАСАТЕЛИ";
    return customs ? SKY_POLICE : SKY_AMBULANCE;
  }
  if (skyStarts(reg, "F-MJ")) { *who = "ЖАНДАРМЕРИЯ"; return SKY_POLICE; }
  if (french) {
    if (skyStarts(call, "CHOUC") || skyStarts(call, "GENDAR") || (skyStarts(call, "FGN") && skyDigit(call[3]))) { *who = "ЖАНДАРМЕРИЯ"; return SKY_POLICE; }
    if (skyStarts(call, "FDO") && skyDigit(call[3])) { *who = "ТАМОЖНЯ"; return SKY_POLICE; }
    if (skyStarts(call, "DRAG") || skyStarts(call, "PELIC") || skyStarts(call, "MILAN") || skyStarts(call, "BENGA")) { *who = "СПАСАТЕЛИ"; return SKY_AMBULANCE; }
  }
  if (heli && (skyStarts(call, "SAMU") || skyStarts(call, "HEMS") || skyStarts(call, "HELIMED"))) return SKY_AMBULANCE;
  if (mil) return SKY_MILITARY;
  // An airline's callsign is its three letters and a flight: AFR123, EJU95TB. A registration has no figure there.
  bool line = strlen(call) >= 4 && skyDigit(call[3]);
  for (int i = 0; line && i < 3; i++) line = call[i] >= 'A' && call[i] <= 'Z';
  return line ? SKY_AIRLINE : SKY_PRIVATE;
}

static inline void skyCopy(char *to, size_t cap, const char *from) {      // printable ASCII, without the spaces at the end
  size_t n = 0;
  if (from) for (; *from && n + 1 < cap; from++) if (*from > 32 && *from < 127) to[n++] = *from;
  to[n] = 0;
}
static inline float skyKm(float lat, float lon) {
  const float x = (lon - SKY_LON) * 111.32f * cosf(SKY_LAT * 0.01745329f), y = (lat - SKY_LAT) * 111.2f;
  return sqrtf(x * x + y * y);
}

static inline JsonDocument skyFilter(ArduinoJson::Allocator *mem) {
  JsonDocument f(mem);
  for (const char *list : {"ac", "aircraft"}) {                            // v3 calls it ac, v2 aircraft
    JsonObject o = f[list][0].to<JsonObject>();
    for (const char *k : {"hex", "flight", "r", "t", "category", "lat", "lon", "track", "true_heading", "gs", "alt_baro", "alt_geom", "baro_rate", "geom_rate",
                          "squawk", "emergency", "dbFlags", "seen_pos"}) o[k] = true;
  }
  return f;
}

// The whole answer, or nothing: adsb.fi gives no Content-Length, so a connection that broke off shows only here. The caller
// sets rev and atMs. Positions of one answer are up to a minute apart: each is flown on by its own course to the same moment.
static inline bool skyRead(const char *body, size_t len, SkyList *out, ArduinoJson::Allocator *mem) {
  JsonDocument only = skyFilter(mem), d(mem);
  if (deserializeJson(d, body, len, DeserializationOption::Filter(only))) return false;
  JsonArrayConst a = d["ac"].is<JsonArrayConst>() ? d["ac"].as<JsonArrayConst>() : d["aircraft"].as<JsonArrayConst>();
  if (a.isNull()) return false;
  out->n = 0; out->heard = 0;
  for (JsonObjectConst x : a) {
    const char *hex = x["hex"] | "";
    if (!*hex || !x["lat"].is<float>() || !x["lon"].is<float>()) continue;
    if (x["alt_baro"].is<const char *>()) continue;                        // "ground"
    const float seen = x["seen_pos"] | 0.0f;
    if (seen > 60) continue;
    SkyPlane p = {};
    char reg[12];
    skyCopy(p.hex, sizeof p.hex, hex);
    skyCopy(reg, sizeof reg, x["r"] | "");
    skyCopy(p.call, sizeof p.call, x["flight"] | "");
    skyCopy(p.type, sizeof p.type, x["t"] | "");
    skyCopy(p.squawk, sizeof p.squawk, x["squawk"] | "");
    p.heli = !strcmp(x["category"] | "", "A7") || skyHeliType(p.type);
    p.kind = skyKind((uint32_t)strtoul(p.hex[0] == '~' ? p.hex + 1 : p.hex, nullptr, 16), p.call, reg, p.heli, (x["dbFlags"] | 0) & 1, &p.who);
    if (!p.call[0]) skyCopy(p.call, sizeof p.call, reg[0] ? reg : p.hex);
    const float tr = x["track"].is<float>() ? x["track"].as<float>() : x["true_heading"] | -1.0f;
    p.track = tr < 0 ? -1 : (int16_t)((int)(tr + 0.5f) % 360);
    p.kmh = x["gs"].is<float>() ? (int16_t)(x["gs"].as<float>() * 1.852f + 0.5f) : -1;
    const bool baro = x["alt_baro"].is<float>();
    p.alt = baro || x["alt_geom"].is<float>() ? (int32_t)lroundf(x[baro ? "alt_baro" : "alt_geom"].as<float>() * 0.3048f) : SKY_NO_ALT;
    if (p.alt < 0 && p.alt != SKY_NO_ALT) p.alt = 0;                        // the pressure's height, landing on a day of high pressure
    const float v = x["baro_rate"].is<float>() ? x["baro_rate"].as<float>() : x["geom_rate"] | 0.0f;
    p.climb = v > 300 ? 1 : v < -300 ? -1 : 0;
    const char *e = x["emergency"] | "none";
    p.emergency = *e && strcmp(e, "none");
    p.lat = x["lat"]; p.lon = x["lon"];
    if (p.kmh > 0 && p.track >= 0) {
      const float km = p.kmh * seen / 3600.0f, r = tr * 0.01745329f;
      p.lat += km * cosf(r) / 111.2f;
      p.lon += km * sinf(r) / (111.32f * cosf(p.lat * 0.01745329f));
    }
    p.km = skyKm(p.lat, p.lon);
    out->heard++;
    int at = out->n < SKY_MAX ? out->n++ : SKY_MAX;                         // nearest first
    while (at > 0 && out->p[at - 1].km > p.km) { if (at < SKY_MAX) out->p[at] = out->p[at - 1]; at--; }
    if (at < SKY_MAX) out->p[at] = p;
  }
  return true;
}

// When to ask again: at the usual pace after one or two failures, then 30 s, and twice as long each time up to five minutes.
#define SKY_EVERY_MS 20000u
static inline uint32_t skyWaitMs(uint8_t fails) {
  if (fails < 3) return SKY_EVERY_MS;
  const uint32_t ms = 30000u << (fails - 3 > 4 ? 4 : fails - 3);
  return ms > 300000u ? 300000u : ms;
}
// 0 nothing received yet, 1 live, 2 the feed stopped: a list older than a minute, or no list and three answers that were no good.
static inline uint8_t skyStateOf(uint32_t rev, uint32_t ageMs, uint8_t fails) {
  if (!rev) return fails >= 3 ? 2 : 0;
  return ageMs > 60000u ? 2 : 1;
}
