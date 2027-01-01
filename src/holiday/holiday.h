#pragma once
// Festive screens (holiday_rule.h): a screen of the store that names its day takes the panel a day before its moment and
// keeps it to the end of that day; the carousel waits. The page /holidays makes such screens in the browser.
#include <stdint.h>

#if defined(LUA_STORE_ENABLED)
int  holidayLoop(bool busy);     // every turn of loop(): the effect to put on the screen now, or -1
bool holidayHolds();             // its screen is up: nothing walks behind it
void holidayTouch();             // a hand or the agent has the panel: ten minutes of quiet give it back
void holidayRescan();            // the screens of the store have changed
void holidayWebBegin();          // /holidays, /api/holidays
#else
inline int  holidayLoop(bool) { return -1; }
inline bool holidayHolds() { return false; }
inline void holidayTouch() {}
inline void holidayRescan() {}
inline void holidayWebBegin() {}
#endif
