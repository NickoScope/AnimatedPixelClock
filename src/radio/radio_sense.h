#pragma once
// ============================================================
// radio_sense.h - is there somebody in the room, by the router's signal
// ============================================================
// An experiment (2026-12-26, docs/47 of the knowledge base). The panel pings its router 20 times a second and looks
// at how each answer arrived (radio_motion.h). No other device, no password, no picture: numbers. Every 10 seconds a
// line goes to the card, /presence/<date>.csv, beside what the camera and the microphone say of the same moment and
// the owner's own marks, so that it can be judged: tools/radio/report.py. The signal's shape itself goes to
// /presence/<date>.shp, a second a line of 64 bytes (RadioMotion::Shape), 5 to 10 MB a day. Nothing on the panel obeys it yet.
#include <ArduinoJson.h>
#include <stdint.h>
#if defined(RADIO_SENSE_ENABLED)
void radioLoop();
bool radioOn();
void radioSet(bool on);                          // kept over a restart
void radioMark(bool here);                       // the owner: "I am leaving", "I am back"
void radioInfoJson(JsonObject o);                // for /api/info and /api/sense
#endif
