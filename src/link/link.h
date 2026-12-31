#pragma once
// ============================================================
// link.h - the XIAO ESP32S3 Sense on the header, by wire
// ============================================================
// UART1 on the header U8: IO45 receives, IO46 sends (docs/45). Those two pins
// carried the knob; with the XIAO the knob hangs on it and its clicks come here.
//
// The same firmware serves both. It listens on IO45 always, and **IO46 stays an
// input until two good HELLOs have come**: with a knob still wired there, its
// contact joins IO46 to 3V3, and driving the pin low would short it. Then the
// knob's pins stop being sampled, and are not sampled from the start next time.
// Five seconds without a HELLO: IO46 is let go; fifteen without a byte, and a
// knob on the header works again.
//
// The XIAO's firmware is inside the panel's: a module with another build is given this one over the wire.
//
// What the camera and the microphone bring is in sense.h.
//
// For loop() only. Internal RAM: the driver and a 1 KB ring.
#include <ArduinoJson.h>

#if defined(XIAO_LINK_ENABLED)
void linkBegin();
void linkLoop();
bool linkUp();
bool linkExpected();                    // it was there last time
bool linkPart(const char *name);        // that part of the Sense is there and works
bool linkSenseFrom(int major, int minor);   // the Sense's firmware is that version or a later one
bool linkValue(const char *part, const char *key, float &v, uint32_t mostAgeMs);
// The air of the room, from a sensor on the Sense's I2C: away from the warmth of the panel. The board's own SHTC3
// then tells the temperature inside the case. false: there is no such sensor, or it is silent.
bool linkRoom(float &tempC, float &humidity);
void linkSay(uint8_t type, const void *data, size_t n);
bool linkFast();                       // the wire runs above its first speed
bool linkCan(uint16_t what);            // lnk::Can: it is there, says it can, and is not being updated
void linkInfoJson(JsonObject o);        // "link" of /api/info
void linkSenseJson(JsonObject o);       // GET /api/sense: its parts and what they measure
#if defined(AGENT_TEST_HOST)
size_t linkTestTake(const uint8_t **p);
void linkTestFeed(const uint8_t *p, size_t n);   // a twin has no second UART: bytes as if they came by it
#endif
#endif
