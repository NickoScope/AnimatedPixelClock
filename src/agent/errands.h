#pragma once
#include <ArduinoJson.h>
// ============================================================
// errands.h - the assistant's errands on the panel
// ============================================================
// What panel/tasks.h decides is done here: a reminder on the screen, a page, the strip, the day's summary, the climate's graph,
// a check of the panel, a copy of its settings, a question to Claude by the clock. The room is written down every five minutes,
// /climate/<date>.csv on the card. /tasks is the page, /api/tasks behind the agent's PIN. For loop() only, but errandsPaidDone().
#include <Arduino.h>
#include <stdint.h>
#include "orc_json.h"
#include "orc_mem.h"
#if defined(AGENT_ENABLED)
void errandsBegin();
void errandsLoop();
void errandsWebBegin();
bool errandsPhrase(const char *text, String &said);                       // the owner's words were an errand: said is the answer
bool errandsAct(const char *action, orc::Span in, String &said);          // Claude's: task_add, tasks, task_remove
bool errandsRinging();                                                    // an alarm is on: the night does not darken it
void errandsPaidDone(uint16_t question, float usd, bool ok);              // from the broker's task
void errandsNext(JsonArray out);                                          // for a screen: what comes, the soonest first
void errandsBrief(String &out);                                           // for the surroundings of a question: what is planned

// What agent.cpp gives.
bool     agentFree();                                                     // the screen may be taken for a notice
bool     agentShow(char *lua, size_t n, uint32_t ms);                     // takes lua over; ms: then away with it
#define kByClock "[поручено хозяином заранее"                               // how such a question begins
uint16_t agentAskFor(const char *text);                                   // a question of the owner's, asked by the clock
void    *agentAlloc(size_t n);
#endif
