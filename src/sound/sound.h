#pragma once
// ============================================================
// sound.h - the panel's loudspeaker: radio, Music Assistant, songs, signals, speech
// ============================================================
// Sound is made by snd_core.h in a task of its own, which exists, with the I2S driver, only while something sounds: the
// internal RAM they take (about 14 KB) is needed elsewhere. The codec is set up on the loop task, which owns the I2C bus.
// What was started last plays: a station stops a song and Music Assistant, and the other way round. Signals and speech
// are laid over it. At night (src/night) only what the owner asks for himself is heard.
//
// Functions marked * may be called from any task; the rest belong to loop(). /sound is the page, /api/sound the calls.
#include <stdint.h>
#include <stddef.h>
#include <ArduinoJson.h>
#include "snd_core.h"
#if defined(SOUND_ENABLED)

enum SoundBy : uint8_t { SOUND_OWNER, SOUND_TIMER, SOUND_SCREEN };   // asked for now; by a schedule; by a picture on the screen

void soundBegin();
void soundLoop();
namespace lnk { struct Frame; }
void soundFarTake(const lnk::Frame &f);              // the Sense about the station it holds: src/link
bool soundFarBusy();                                 // a station or a track comes by the wire
void soundWebBegin();

bool soundUrl(const char *url, const char *name, SoundBy by, String &why);   // *  a station or a file
bool soundFind(const char *what, SoundBy by, String &why);                   // *  a favourite station or a song by a part of its name
bool soundSong(const char *file, bool loop, SoundBy by, String &why);        // *
bool soundNotes(const char *text, bool loop, SoundBy by, String &why);       // *  MML or RTTTL, as a song
bool soundSignal(const char *nameOrNotes, SoundBy by, String &why);          // *  over whatever plays
bool soundTone(const SndTone &t);                                            // *  a picture's own; false: not now
// A transition's own (src/transit): a tone, or with t null a live note. Never at night, never over music or speech, nor while
// the microphone listens or internal RAM is short. false: not now.
bool soundTouch(const SndTone *t, int program, int key, int velocity, float seconds, float pan);
// The clock that strikes the quarters (src/chimes). id: which, "" as it is; hours, quarters: -1 as it is; minute >= 0: strike that
// moment now, for the owner to hear. any task. false: said is why not.
bool soundClock(const char *id, int hours, int quarters, int hour, int minute, String &said);   // *
void soundScreen(const char *page);                                           //    a page chosen by hand: its musical signature, once the knob rests
// A talk between panels (src/itelex): the other side's voice as it comes, 16 kHz mono. It takes the place of the speech; a
// talk is answered by hand, so it is the owner's. Put may be called from another task. The speech's path holds back a third
// of a second before it sounds, and again after every gap: enough for a talk where one speaks at a time.
bool soundTalkOpen(String &why);
void soundTalkPut(const int16_t *pcm, size_t samples);
void soundTalkClose();
bool soundSay(const char *text, SoundBy by, String &why);                    // *  by the speech service
bool soundFile(const char *path, SoundBy by, String &why);                   // *  a file of the card: "/music/a/b.flac"
bool soundFolder(const char *path, bool shuffle, SoundBy by, String &why);   // *  all of a folder, one after another
bool soundSkip(int by);                                                      // *  the next one, the one before
bool soundRecord(bool on, bool mix, String &why);                            // *  what sounds, onto the card: /records
// A step of the owner's schedule: a station, a song, a signal, a file or a folder, come in softly over 20 s; "stop", which
// fades over 12; "volume 30"; "record" and "record stop". A station that has not come in 30 s: the signal "morning" instead.
bool soundTask(const char *what, String &said);                              //    said: what was done, or why not
void soundStop();                                                            // *  everything
void soundQuiet();                                                           // *  the signals and the speech only
void soundPause(bool on);                                                    // *
void soundVolume(int percent);                                               // *  0..100, kept
void soundLook(int n);                                                        // *  which face the radio on the screen wears, kept
int  soundVolumeNow();                                                       // *
bool soundSave(const char *name, const char *notes, String &said);           // *  a melody into the library: the card, or the flash. said: where, or why not
bool soundRead(const char *name, String &notes);                             // *  and back
bool soundReport(const char *notes, String &said, String &why);              // *  its parts in beats: do they end together
bool soundKeep(const char *url, const char *name, String &why);              // *  a station among the favourites
bool soundForget(const char *name, String &why);                              // *  a station out of the favourites, by a part of its name; why: its name, or why not
void soundLibrary(const char *path, const char *query, String &out);         // *  for the agent, in words
void soundHush(bool on);                                                      // *  while somebody speaks to the panel
bool soundHearing(String &url, String &header, String &secret);              //    the owner's recogniser of speech; false: none
bool soundOwnVoice();                                                        // *  the owner has set a speech service of his own
bool soundCanSpeak();                                                        // *  his, or the voice Home Assistant lends (speakers.h)
void soundLend(const String &url, const String &key);                        //    that voice: only while nobody has set his own
String soundPlayerName();                                                    //    what Music Assistant calls us
bool soundHasVoice();                                                        // *  a speech service is set
void soundAnswer(const char *text);                                          // *  the agent's answer, aloud if the owner chose so
void soundBrief(String &out);                                                // *  one line for the agent
void soundJson(JsonObject o);
void soundNames(JsonObject o);                                               // stations, songs, signals

// The owner's own radio, for a remote on the screen. station: counted from 1 as in his list, 0 when what plays is not in it.
struct SoundRadio { bool on, wait, paused, silent; int station, stations, volume; char name[48], title[128]; };
void soundRadio(SoundRadio *out);                                             // *
bool soundStation(int i, char *name, int n);                                  // *  its name
bool soundTune(int i, String &why);                                           // *  and it plays, by the owner's hand
bool soundMusic();                                                          // *  a station, a file or a song plays, and not a screen's own
bool soundHoldsI2s();                                                        // the microphones must wait
// The stereo that plays now, for pictures: the newest n frames, L R; false when nothing does.
bool soundTap(int16_t *lr, int n);                                           // *
struct SoundLevels { float bass, mid, treble, level, beat; float band[32]; };
bool soundLevels(SoundLevels &out);                                          // *  0..1; asking keeps the analysis on
#endif
