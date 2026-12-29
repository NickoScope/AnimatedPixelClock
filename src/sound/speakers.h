#pragma once
// ============================================================
// speakers.h - where the panel speaks: its own loudspeaker, the owner's Yandex speakers, any player of Music Assistant
// ============================================================
// The panel knows neither Yandex nor the players. A bridge in Home Assistant (panel_oracle, docs repo) comes to /api/speakers
// every few seconds with the agent's PIN: it brings the list and takes away what is to be said. It also lends the panel a voice
// (Home Assistant's own), so the loudspeaker here speaks without a speech service of the owner's. A speaker is joined on
// /sound: it says a code of four digits aloud, the owner types it there, so nobody joins one he does not hear. Any number of
// them may be on, they speak together. The panel's own needs no code.
#include <Arduino.h>
#include <ArduinoJson.h>
#if defined(SOUND_ENABLED) && defined(AGENT_ENABLED)
void speakersWebBegin();
bool speakersPanel();                               // * the panel's own loudspeaker is among the chosen
// * any task. what: a part of a speaker's name, "" all that are on. ask: a speaker with Alice opens its microphone after the
// words, and the answer comes to the agent as the owner's next question. said: where it will sound, or why not.
bool speakersSay(const char *text, const char *what, bool ask, String &said);
#endif
