// What the world services answer, read into the core's structures. Shared by the
// firmware (agent.cpp) and the program on the computer (tools/claude_agent).
// OpenSky: the fields of `states` by position, from its REST documentation.
#pragma once
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "orc_json.h"
#include "orc_mem.h"
#include "orc_types.h"

namespace orc {

inline float span_num(Span v) {
    char t[32];
    if (!v.ok() || !v.n || v.n >= sizeof t || !(v.p[0] == '-' || (v.p[0] >= '0' && v.p[0] <= '9'))) return NAN;
    memcpy(t, v.p, v.n); t[v.n] = 0;
    return strtof(t, nullptr);
}
// Unix time does not fit a float's 24 bits.
inline uint32_t span_time(Span v) {
    uint32_t r = 0;
    for (size_t i = 0; v.ok() && i < v.n && v.p[i] >= '0' && v.p[i] <= '9'; i++) r = r * 10 + (uint32_t)(v.p[i] - '0');
    return r;
}
inline void span_text(Span v, char *d, size_t cap) {
    d[0] = 0;
    if (!v.ok() || v.n < 2 || v.p[0] != '"') return;
    const char *p = v.p + 1; size_t n = v.n - 2;
    if (memchr(p, '\\', n)) return;                     // escapes: not in a callsign or a country
    while (n && p[n - 1] == ' ') n--;
    n = utf8_cut(p, n, cap - 1);
    memcpy(d, p, n); d[n] = 0;
}

// The nearest `cap` aircraft in the air, nearest first. -1: not OpenSky's answer.
inline int read_aircraft(Span o, double lat0, double lon0, uint32_t now, Aircraft *a, int cap, uint32_t &age) {
    Span st = json_get(o, "states");
    const uint32_t at = span_time(json_get(o, "time"));
    if (!at || !st.ok()) return -1;
    age = now > at ? now - at : 0;
    if (st.p[0] != '[') return 0;                       // null: an empty sky
    int k = 0;
    JsonIter it(st);
    while (it.next()) {
        Span f[14]; int n = 0;
        JsonIter e(it.val);
        while (n < 14 && e.next()) f[n++] = e.val;
        if (n < 14 || (f[8].n == 4 && !strncmp(f[8].p, "true", 4))) continue;      // on the ground
        const float lon = span_num(f[5]), lat = span_num(f[6]);
        if (isnan(lon) || isnan(lat)) continue;
        const float dy = (float)((lat - lat0) * 111.2), dx = (float)((lon - lon0) * 111.2 * cos(lat0 * M_PI / 180));
        const float km = sqrtf(dx * dx + dy * dy);
        int p = k < cap ? k++ : (km < a[cap - 1].dist_km ? cap - 1 : -1);
        if (p < 0) continue;
        while (p > 0 && a[p - 1].dist_km > km) { a[p] = a[p - 1]; p--; }
        Aircraft &x = a[p];
        memset(&x, 0, sizeof x);
        span_text(f[1], x.callsign, sizeof x.callsign);
        span_text(f[2], x.country, sizeof x.country);
        x.dist_km = km;
        x.bearing_deg = fmodf(atan2f(dx, dy) * 180.0f / (float)M_PI + 360.0f, 360.0f);
        x.alt_m = span_num(f[13]);
        if (isnan(x.alt_m)) x.alt_m = span_num(f[7]);
        x.speed_kmh = span_num(f[9]) * 3.6f;
        x.track_deg = span_num(f[10]);
    }
    return k;
}

inline int read_air(Span o, uint32_t now, Air &a, uint32_t &age) {
    Span c = json_get(o, "current");
    const float i = c.ok() ? span_num(json_get(c, "european_aqi")) : NAN;
    if (isnan(i)) return -1;
    const uint32_t at = span_time(json_get(c, "time"));
    a.aqi = (int)i;
    a.pm25 = span_num(json_get(c, "pm2_5")); a.pm10 = span_num(json_get(c, "pm10"));
    a.no2 = span_num(json_get(c, "nitrogen_dioxide")); a.o3 = span_num(json_get(c, "ozone"));
    age = at && now > at ? now - at : 0;
    return 1;
}

inline const char *sky_text(int c) {                    // WMO weather codes
    return c == 0 ? "ясно" : c <= 2 ? "малооблачно" : c == 3 ? "пасмурно" : c <= 48 ? "туман" : c <= 57 ? "морось"
         : c <= 67 ? "дождь" : c <= 77 ? "снег" : c <= 82 ? "ливень" : c <= 86 ? "снегопад" : "гроза";
}

// Host and path of the two services, for a place. A tenth of a degree is about
// 10 km: the town, not the house.
#define LIVE_SKY_HOST "opensky-network.org"
#define LIVE_AIR_HOST "air-quality-api.open-meteo.com"
inline void sky_path(char *d, size_t cap, double lat, double lon) {
    lat = floor(lat * 10 + 0.5) / 10; lon = floor(lon * 10 + 0.5) / 10;
    snprintf(d, cap, "/api/states/all?lamin=%.1f&lomin=%.1f&lamax=%.1f&lomax=%.1f", lat - 0.5, lon - 0.7, lat + 0.5, lon + 0.7);
}
inline void air_path(char *d, size_t cap, double lat, double lon) {
    snprintf(d, cap, "/v1/air-quality?latitude=%.1f&longitude=%.1f&timeformat=unixtime"
                     "&current=european_aqi,pm2_5,pm10,nitrogen_dioxide,ozone", lat, lon);
}

}  // namespace orc
