// What snd.* of a script (px_sound.h) asks of the panel; src/sound/sound.cpp answers.
#ifndef PX_SOUND_HOST_H
#define PX_SOUND_HOST_H
#include <stdint.h>
typedef struct {
  int (*play)(const char *what);
  int (*tone)(int wave, float f0, float f1, float seconds, float volume, float pan);
  void (*stop)(void);
  int (*levels)(float out[5], float band[32]);            // level bass mid treble beat; 0: silence
  int (*tap)(int16_t *lr, int n);                         // the newest n stereo frames; 0: silence
} PxSndHost;
#endif
