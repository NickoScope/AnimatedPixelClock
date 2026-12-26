#pragma once
// ============================================================
// photo.h - a JPEG made into a scene
// ============================================================
// The chip's ROM decodes it (tjpgd, baseline colour only). The picture is scaled
// to cover the screen, sharpened a little, and written into a Lua script as
// base64: so it is shown, kept in the album and played again like any scene.
#include <stddef.h>
#include <stdint.h>

#if defined(AGENT_ENABLED)
// A script in PSRAM (free() it), or nullptr with a word about the reason.
// credit is one line for the bottom of the screen.
// A JPEG of exactly w x h into RGB888 of that size. The panel's loop() can bear it at the screen's size: some 5 ms.
bool photoUnpack(const uint8_t *jpeg, size_t n, uint8_t *rgb, int w, int h);
// The whole picture in RGB565, by halves and quarters no wider than most. p is PSRAM, free() it.
bool photoOpen(const uint8_t *jpeg, size_t n, int most, uint16_t *&p, int &w, int &h);
char *photoScript(const uint8_t *jpeg, size_t n, const char *credit, size_t &len, const char *&why);
#endif
