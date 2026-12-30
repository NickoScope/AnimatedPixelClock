#pragma once
// ============================================================
// telex.h - telegrams between panels: the station, the screen TELEX, the page /telex
// ============================================================
// A module of its own: nothing of it is in the firmware without -DITELEX_ENABLED (platformio.ini, the environments "-telex"). The
// line is i-Telex by the library NickoScope-Telex; one telegram a call is telex_call.h. Here are the sockets, which never wait, the
// telegrams (PSRAM, and a small file each in /telex), the screen and the web. Everything is loop()'s; other tasks come through it.
#include <Arduino.h>
#if defined(ITELEX_ENABLED)
#if !defined(CONTROL_ENCODER_ENABLED)
#error "ITELEX_ENABLED needs CONTROL_ENCODER_ENABLED: the screen TELEX is one of the knob's pages"
#endif
void telexBegin();
void telexLoop();
void telexWebBegin();                       // /telex, /api/telex
bool telexVisited();                        // the screen stands in the walk: the station has a number
int  telexHz();
void telexRender();
bool telexClick(bool entered);              // the knob inside; returns whether it stays entered
void telexTurn(int8_t d);
bool telexCalls();                          // a talk rings, is asked for or goes on: its screen comes by itself
bool telexBusy();                           // a telegram is being written on the screen: the carousel waits
bool telexSend(const char *to, const char *text, String &said);      // to: a number, or a part of a name of the book
void telexWords(const char *what, String &out);                      // for the agent: the book and the last telegrams; what: "all" for more
#endif
