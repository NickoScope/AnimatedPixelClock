#pragma once
// voice_in.h - a question asked aloud: the Sense's microphone, a recogniser, the agent
// The microphone listens only when somebody has just asked for it: a click on the page AGENT, the button in /agent.
// It stops at the end of the phrase (src/audio/phrase.h). What it heard goes to the owner's own recogniser as a WAV
// (whisper.cpp's /inference or anything that takes OpenAI's audio/transcriptions), the text of it to the agent.
#include <ArduinoJson.h>
#if defined(SOUND_ENABLED) && defined(AGENT_ENABLED) && defined(XIAO_LINK_ENABLED)
#define VOICE_IN_ENABLED
bool voiceInStart(String &why);
void voiceInStop();
void voiceInLoop();
void voiceInJson(JsonObject o);            // {state, text, why}
#endif
