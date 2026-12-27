#pragma once
// motif.h - a screen's musical signature: a few notes made of its name
// The name alone decides the key, the instrument, the rhythm and the line, so a screen is known by its sound after a
// day or two. The sky and the hour colour it: Lydian under the sun, major with clouds, Dorian in rain, minor in a storm,
// pentatonic in snow; higher and quicker in the morning, lower, slower and softer towards night. Pure arithmetic:
// tools/sound/motif_test.cpp prints and checks them all.
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum MotifSky : uint8_t { MOTIF_SUN, MOTIF_CLOUD, MOTIF_RAIN, MOTIF_STORM, MOTIF_SNOW };

static inline size_t motifNotes(const char *name, int hour, MotifSky sky, char *out, size_t cap) {
  static const uint8_t SCALE[5][7] = {{0, 2, 4, 6, 7, 9, 11}, {0, 2, 4, 5, 7, 9, 11}, {0, 2, 3, 5, 7, 9, 10}, {0, 2, 3, 5, 7, 8, 10}, {0, 2, 4, 7, 9, 12, 14}};
  // steps of the scale; every line ends at rest: on the root, the third or the fifth
  static const int8_t LINE[8][5] = {{0, 2, 4, 7, 4}, {4, 2, 3, 1, 0}, {0, 4, 3, 5, 4}, {7, 4, 5, 2, 4}, {0, 1, 2, 4, 7}, {4, 5, 4, 2, 0}, {2, 0, 4, 2, 7}, {0, 4, 7, 5, 7}};
  // in sixteenths; the last note is left to ring
  static const uint8_t BEAT[6][5] = {{2, 2, 2, 2, 8}, {3, 1, 2, 2, 8}, {4, 2, 2, 4, 6}, {2, 4, 2, 2, 8}, {1, 1, 2, 4, 8}, {3, 3, 2, 2, 8}};
  static const uint8_t VOICE[8] = {12, 11, 13, 9, 109, 5, 47, 100};
  uint32_t h = 2166136261u;
  for (const char *c = name; *c; c++) h = (h ^ (uint8_t)*c) * 16777619u;
  h ^= h >> 15; h *= 2246822519u; h ^= h >> 13;
  const int root = h % 12, line = (h >> 5) & 7, beat = (h >> 9) % 6, voice = (h >> 13) & 7;
  const bool morning = hour >= 5 && hour < 11, late = hour >= 21 || hour < 5;
  const int tempo = late ? 96 : morning ? 144 : 126, base = 60 + root + (morning && root < 6 ? 12 : late && root > 5 ? -12 : 0), loud = late ? 62 : 92;
  int n = snprintf(out, cap, "t%d @%d", tempo, VOICE[voice]);
  for (int i = 0; i < 5; i++) {
    const int s = LINE[line][i], key = base + SCALE[sky][s % 7] + (s / 7) * 12;
    n += snprintf(out + n, (size_t)n < cap ? cap - n : 0, " v%d n%d,16", loud + (i == 0 ? 8 : i == 4 ? 4 : 0), key);
    for (int k = 1; k < BEAT[beat][i]; k++) n += snprintf(out + n, (size_t)n < cap ? cap - n : 0, "&16");
  }
  return n;
}
