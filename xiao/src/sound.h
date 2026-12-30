#pragma once
// The microphone for another part (the film's sound): 16 kHz mono into its memory, until stopped or full.
#include <stddef.h>
#include <stdint.h>
void   soundTape(int16_t *to, size_t samples);
size_t soundTapeStop();                      // how many came
bool   soundRing(int16_t *to, size_t samples);   // the same without an end: round and round; false: somebody has the tape
size_t soundRingAt();                        // how many have come since soundRing; the newest is at (that - 1) % samples
void   soundLoud(int16_t *a, size_t n);      // as loud as it can be without clipping, up to 24 times
bool   soundBands(float *to);                 // 32 bands of the music, 0..1; false: nobody listens now
