#pragma once
// ============================================================
// boot_screen.h - what the panel shows while it starts
// ============================================================
// The name first, then a log: every device and function with how it really is,
// a line at a time, then the name again, and the panel's screens begin.
//
// setup() works for some seconds and draws by bootStep(); the rest is looked up
// when its line comes, in loop(), so that what starts late (the XIAO Sense needs
// about ten seconds) is told as it is. The parts of the Sense come from its own
// list: a new one has its line without a change here. A turn or a click ends it.
#if defined(BOOT_SCREEN_ENABLED)
void bootBegin();                          // the display is up: the name
void bootStep(const char *what);           // setup(): what is being waited for now
void bootLogStart();                       // the end of setup(): the log runs from here, in loop()
bool bootActive();
void bootSkip();
void bootRender();                         // a frame of it, between the clear and the flip
#endif
