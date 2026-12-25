#pragma once
// A film: H.264 pictures and the microphone in one QuickTime file, and the same in small for the panel's own screen.
#include <stddef.h>
#include <stdint.h>
struct Film { uint8_t *mov = nullptr, *small = nullptr; size_t movN = 0; int smalls = 0; uint32_t *smallMs = nullptr; uint32_t pics = 0, ms = 0, encUs = 0; };
const int kFilmW = 256, kFilmH = 144, kSmallMost = 150;
// The camera must give YUV422 of 320 x 240. small: smalls pictures of 128 x 64 RGB565. nullptr, or why not.
const char *filmTake(int seconds, Film &out);
