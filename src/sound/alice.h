#pragma once
// ============================================================
// alice.h - the owner's Yandex speakers: which of them the panel speaks through
// ============================================================
// The panel does not know Yandex. A bridge in Home Assistant (panel_oracle, docs repo) comes to /api/alice every few seconds
// with the agent's PIN: it brings the list of the speakers and takes away what is to be said. A speaker is joined on /sound:
// it says a code of four digits aloud, the owner types it there, so nobody joins a speaker he does not hear. Any number of the
// joined ones may be on, they speak together.
#include <Arduino.h>
#include <ArduinoJson.h>
#if defined(SOUND_ENABLED) && defined(AGENT_ENABLED)
void aliceWebBegin();
// * any task. what: a part of a speaker's name, "" all that are on. ask: the microphone opens after the words, and the answer
// comes to the agent as the owner's next question. said: where it will sound, or why not.
bool aliceSay(const char *text, const char *what, bool ask, String &said);
#endif
