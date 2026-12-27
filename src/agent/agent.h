#pragma once
// ============================================================
// agent.h - ask Claude from the panel
// ============================================================
// A question from the portal's /agent page goes to Claude, which may look at
// the aircraft, the yachts and the air, search the web, remember a fact and
// draw a scene. The answer comes back to the page and onto the screen.
//
// The conversation is src/agent/core, oracle_core v0.4 of NickoScope32, as it
// is there. src/agent/panel holds the panel's tools and character. This module
// gives the core what it asks of a firmware: a TLS connection, a clock, files,
// the world, a screen.
//
// Threads: everything below is for loop(). The conversation runs as one long
// job on the network broker's task (net_broker.h, nbRunLong).
#include <ArduinoJson.h>
#include <stdint.h>

#if defined(AGENT_ENABLED)
#if !defined(NET_BROKER_ENABLED) || !defined(LUA_STORE_ENABLED) || !defined(CONTROL_ENCODER_ENABLED) || !defined(BOARD_HAS_PSRAM)
#error "AGENT_ENABLED needs NET_BROKER_ENABLED, LUA_STORE_ENABLED, CONTROL_ENCODER_ENABLED and PSRAM"
#endif

void agentBegin();                     // after LittleFS and the broker
void agentLoop();

// The answer has the screen: main.cpp shows LUA_FX_RAM instead of the page.
bool agentOnScreen();
bool agentPhotoOnScreen();             // and its picture is a photograph the knob can zoom
bool agentThinking();                  // a question is with Claude now
bool agentAnswering();                 // thinking, or its answer is on the screen; not the mirror of its page
void agentDismiss();                   // the knob or the remote was touched

// The page AGENT: a QR code to /agent. Before luaEffectsSelect(LUA_FX_RAM), with
// whether that page is the one chosen.
void agentHome(bool on);

// The PIN, for the other pages behind it. false: the refusal has been sent.
bool agentPinOk(const char *given);

// The Anthropic key, for /api/keys. A file, not NVS (agent.cpp, secretGet).
bool agentKeySave(const char *v);      // nullptr removes it
bool agentKeyStored();
void agentForget();                    // the factory reset: PIN, key, facts

// A question asked aloud (src/sound/voice_in.cpp): what to show meanwhile, or why it came to nothing; then the question.
void agentHeard(const char *now, const char *why);
uint16_t agentAskAloud(const char *text);                     // its number, 0: refused

void agentWebBegin();                  // /agent and /api/agent
#endif
