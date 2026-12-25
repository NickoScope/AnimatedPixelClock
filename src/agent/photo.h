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
char *photoScript(const uint8_t *jpeg, size_t n, const char *credit, size_t &len, const char *&why);
#endif
