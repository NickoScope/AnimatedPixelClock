#pragma once
// ============================================================
// home.h - the page /home: what the panel and the house do for each other
// ============================================================
// Notes and cards from Home Assistant, the visualizer as a screen that comes with music, the brightness by the sun, the room's
// climate for Home Assistant. The page joins what other modules do; its own are only the rules of the visualizer. loop() only.
#include <Arduino.h>
#if defined(HOME_ENABLED)
void homeBegin();
void homeWebBegin();                       // /home, /api/home
bool homeVizVisited();                     // the screen VISUALIZER stands in the walk now
// Every pass. onViz: that screen is shown; busy: nothing may come by itself now. +1: open it, music has begun; -1: go back, it is over.
int homeVizTurn(bool onViz, bool busy);
bool homeVizHolds();                       // it came with the music and stays: the carousel waits
#endif
