// What the panel can answer by itself, at once: the time, the date, the room's readings, and what stands in the
// notes in plain words. Everything else goes to Claude. No Arduino here: tools/claude_agent/test/quick_test.cpp.
//
// It is careful rather than clever. Every word of the question must be one it knows, or, for the notes, be found
// in one note and in no other; a word too many ("почему", "завтра", "нарисуй") and the question is Claude's.
#pragma once
#include <stddef.h>

namespace orc {
struct QuickNow {
    int year = 0, month = 0, day = 0, hour = 0, minute = 0, weekday = 0;       // year 0: no time yet; weekday 0: Sunday
    float room_c, room_rh, room_hpa, room_air, out_c;                           // NAN: not known; air 0..100
    QuickNow();
};
// notes: lines of {"id":..,"d":..,"t":..,"x":..} (panel_notes.h), or nullptr.
// The answer's length, 0: not a question for here.
size_t quick_answer(const char *question, const QuickNow &now, const char *notes, size_t notesLen, char *out, size_t cap);

// "Включи ленту", "сделай ленту синей", "лента ярче", "огонь на ленте". false: not such a request, or a word it does not know.
struct QuickLight { const char *effect = nullptr; int rgb = -1, bright = -1, step = 0; bool on = false; };   // effect: a name of lights.h
bool quick_light(const char *request, QuickLight &out);
// "Включи морской прибой на ленте": one of the owner's own effects, a name a line.
int quick_mark(const char *request);            // "я ухожу": -1, "я вернулся": 1, anything else: 0
bool quick_light_own(const char *request, const char *names, char *name, size_t cap);
}  // namespace orc
