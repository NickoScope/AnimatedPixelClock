#pragma once
// What each core was doing in its last milliseconds, for a hang that leaves nothing else.
//
// 2026-12-27: three times in an evening the panel stood still and the hardware watchdog restarted it (reset reason 5), once two
// minutes after a start, with 24 KB free and a calendar on the screen. No crash record: whatever hung, the panic code hung too.
// So the tick interrupt of each core notes, once a millisecond, the task it interrupted and where in the program it was, in the
// RTC's memory, which a watchdog's restart leaves alone. A core that stops ticking stops noting: its last words stay.
#include <Arduino.h>

void blackBoxBegin();                    // first thing in setup()
void blackBoxLoop(const char *tag);      // from loop(): the part it has just finished
// From loop() too: every five seconds and a second after another page is shown, whether the heap is whole. The crash of 19:43 that
// evening left a record: malloc() had found its list of free pieces spoiled. When it is found so here, the panel notes what was
// shown and done since it was last whole, and restarts at once: a second of darkness instead of a hang.
void blackBoxHeap(const char *page, const char *doing);
const char *blackBoxSaid();              // of the run before; "" if it ended well
