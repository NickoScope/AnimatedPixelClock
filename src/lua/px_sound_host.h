// What snd.* of a script (px_sound.h) asks of the panel; src/sound/sound.cpp answers.
#ifndef PX_SOUND_HOST_H
#define PX_SOUND_HOST_H
#include <stdint.h>
typedef struct {                                          // the radio, as a picture of it needs it
  int look;                                               // which of its views the owner chose, kept: snd.look
  int stations, now;                                      // how many favourites; the one that plays, 1.., 0: none of them
  int on, wait, paused, volume, kbps, at;                 // on: a station plays or is being called; wait: not heard yet
  float buffer;                                           // 0..1 of what is stored ahead
  char name[64], title[164];
} PxSndRadio;
typedef struct {                                          // whatever plays now: a song of the synthesizer, a file, a station, Music Assistant
  int on, paused, volume, track, tracks;                  // track of tracks: a folder plays
  float at, length;                                       // seconds; length 0: not known
  char kind[8], name[64], title[164];                     // "song" "file" "radio" "ma" ""
} PxSndSong;
typedef struct {
  int (*play)(const char *what);
  int (*tone)(int wave, float f0, float f1, float seconds, float volume, float pan);
  void (*stop)(void);
  int (*levels)(float out[5], float band[32]);            // level bass mid treble beat; 0: silence
  int (*tap)(int16_t *lr, int n);                         // the newest n stereo frames; 0: silence
  void (*radio)(PxSndRadio *r);
  int (*station)(int i, char *name, int n);               // the name of a favourite, 1..
  int (*tune)(int i);                                     // 0 stops; only while a hand is at the knob
  int (*volume)(int v);
  int (*look)(int n);
  void (*song)(PxSndSong *s);
  int (*music)(const char *what, int loop);               // notes, or the name of a saved piece
  int (*file)(const char *path, int shuffle);             // of the card: a file, or a folder and all in it
  int (*say)(const char *text);
  int (*note)(int program, int key, int velocity, float seconds, float pan);      // program 0: a drum
  int (*step)(int by);                                    // the next track, the one before; 0: pause and go on
} PxSndHost;
#endif
