#pragma once
// Yacht Radar - the vessels in six ports of the Riviera, by AIS, on a 128x64 panel.
//
// The visual design is NickoScope32's fx34 (H743 effects/fx34_yacht_radar.cpp). fx34 draws on a CRT with badges floating over
// the plot; 128x64 has no room to float anything, so the panel is split - radar on the left 64x64, a vessel table on the right.
// Data: Pelyr (pelyr.com), see "the feed" in the .cpp.
//
// The key is never compiled in. It is typed in the portal and lies in NVS, namespace "yr", key "ais"; without it the page says
// so instead of pretending to scan.

#include <stdint.h>
#include <ArduinoJson.h>

#if defined(YACHTRADAR_ENABLED)

#define YR_MAX_VESSELS 250     // kept of each port, as many as are asked for; under 256: they are counted in bytes
#define YR_TABLE_ROWS    6     // (64 - YR_Y_ROW0) / YR_ROW_H
#define YR_NAME_LEN     20

enum YrMotion : uint8_t {      // what the hull is doing, drives colour
  YR_ANCHORED = 0,             // SOG < 0.5 kn
  YR_MANOEUVRE,                // 0.5 .. 3 kn
  YR_UNDERWAY,                 // > 3 kn
};

// The page is up, the page is left: it asks only between the two. False: there is no key.
bool yachtRadarBegin();
void yachtRadarStop();
void yachtRadarLoop();                       // loop(), every pass
void yachtRadarKeyChanged();                 // the portal's Keys page wrote or removed it

void     yachtRadarRender();

// The knob: a click, and it turns through the ports; one more, and through the kinds of vessels; the third comes out. The table,
// when it is longer than the screen, walks by itself.
bool     yachtRadarKnobClick(bool entered);          // the new "entered"
const char *yachtRadarKnobHint();
void     yachtRadarKnob(int8_t delta);
bool     yachtRadarKind(uint8_t k);
int      yachtRadarKindNamed(const char *name);
void     yachtRadarTurn(int8_t delta);
bool     yachtRadarPort(uint8_t i);
int      yachtRadarPortNamed(const char *name);      // by its id or its name, -1: there is none
void     yachtRadarToggleSort();                     // what is biggest, or what is nearest
bool     yachtRadarSortsBySize();
bool     yachtRadarHasData();
void     yachtRadarSetSortBySize(bool bySize);

// For the web portal: whether a key is stored (never the key), the stream, and
// the table in the order the page shows it.
void     yachtRadarStatusJson(JsonObject out);

#endif  // YACHTRADAR_ENABLED
