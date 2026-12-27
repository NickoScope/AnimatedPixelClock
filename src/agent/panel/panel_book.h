#pragma once
// The guide's own places in a request: its core in the system text, its chapters 11.1-11.4 at the drawing tool.
#include <stddef.h>
extern const char kSkillGuide[];                 // the firmware's PANEL.md, panel_guide.cpp (generated)
const size_t PANEL_RULES_CAP = 18000, PANEL_DRAW_CAP = 20480;
namespace orc {
// The owner has edited the guide: from the next question on this is what stands there. Of the task that asks, between questions.
void panel_book(const char *guide);
extern char *const PANEL_RULES, *const PANEL_DRAW;
}
