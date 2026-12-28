// ============================================================
// snd_core.h - everything that sounds, mixed: a stream, a song, signals
// ============================================================
//   the stream   radio, a file or Music Assistant (snd_stream.h)
//   the song     a MIDI file or note text, by the synthesizer (lib/ns32_synth)
//   a jingle     the same synthesizer, over whatever plays: a running song
//                waits and goes on from its place, a stream is turned down
//   speech       a second stream, the agent's voice: levelled, since services differ
//                by 25 dB, and everything else turned down under it
//   tones        eight cheap voices for effects: a ping, a thud, a crackle
//
// Two outputs. speaker: one loudspeaker, so both channels mixed, low bass
// that it cannot give taken out, the master volume, a soft limiter; the same
// sample goes into both I2S slots. tap: the stereo as it was made, at full
// level whatever the volume - for the visualizer, and for oscilloscope music,
// where left is x and right is y.
//
// Owned by the audio task alone. No ESP here: tools/sound/ renders it on the Mac.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <effects.h>
#include <gm_engine.h>
#include <smf.h>
#include "snd_stream.h"
#include "../chimes/bells.h"

enum SndWave : uint8_t { SND_SINE, SND_TRIANGLE, SND_SQUARE, SND_NOISE };
struct SndTone {
  SndWave wave;
  float f0, f1;        // Hz, from and to over the length; for noise the brightness
  float seconds, vol;  // to silence; 0..1
  float pan;           // -1 left .. 1 right (the tap hears it)
};

class SndCore {
 public:
  static const int BLOCK = 128, RATE = 48000, TONES = 8;
  SndCore(SndStream::Alloc a, SndStream::Free f) : stream(a, f), voice(a, f) {}
  ~SndCore();
  bool begin(int voices);
  const uint8_t *instrument(int program, const uint8_t *p, size_t n) { return engine_.instrument(program, p, n); }   // one from the card; gives the old memory back
  bool ownRecording(int program) const { return engine_.ownRecording(program); }
  bool bank(const uint8_t *p, size_t n) { return engine_.bank(p, n); }   // the recordings, kept by the caller for good

  // n frames, at most BLOCK: speaker and tap are L R L R, 2 * n numbers each
  void render(int16_t *speaker, int16_t *tap, int n);
  bool silent() const { return quiet_ > RATE * 2; }   // nothing for two seconds: the amplifier may sleep

  // the stream: open it, say play; it waits for enough bytes first and again after a gap
  SndStream stream;
  void streamStart(ns32_radio::ByteRing *ring, uint32_t enough) { ring_ = ring; enough_ = enough; filling_ = true; on_ = true; last_ = false; gaps_ = 0; }
  void streamStop();
  void streamLast(bool v) { last_ = v; }              // no more bytes will come
  void streamPause(bool v) { hold_ = v; }
  bool streamOn() const { return on_; }
  bool streamFilling() const { return on_ && filling_; }
  bool streamDone() const { return done_; }           // played to its end
  // the next track straight after this one: the stream reopened, nothing faded
  void streamNext(ns32_radio::ByteRing *ring) { ring_ = ring; filling_ = false; done_ = last_ = false; }
  uint32_t gaps() const { return gaps_; }

  SndStream voice;                                    // speech: open it, then
  void voiceStart(ns32_radio::ByteRing *ring) { vring_ = ring; von_ = true; vfill_ = true; vlast_ = false; vpeak_ = .05f; vtail_ = 0; }
  void voiceStop() { voice.close(); von_ = false; vring_ = nullptr; }
  void voiceLast(bool v) { vlast_ = v; }
  bool voiceOn() const { return von_; }

  // MIDI, owned from here on (freed with ns32_synth::mem_free); false: why
  bool song(uint8_t *mid, size_t len, bool loop, const char **why);
  bool jingle(uint8_t *mid, size_t len, const char **why);
  void songStop();
  void songPause(bool v) { songHold_ = v; }
  bool songOn() const { return song_ != nullptr; }
  bool jingleOn() const { return jingle_ != nullptr || tones_ > 0; }
  float songAt() const { return song_ ? song_->position() : 0; }
  float songLength() const { return song_ ? song_->duration() : 0; }
  void midi(uint8_t st, uint8_t a, uint8_t b) { engine_.midi(st, a, b); }

  void tone(const SndTone &t);
  // A live note beside whatever plays. program 1..128, 0 a drum. On channels 11-16, which songs seldom use; a song or a
  // signal that begins cuts them.
  void note(int program, int key, int velocity, float seconds, float pan);
  // A clock strikes (src/chimes): n blows, the first moment delayMs from now, each to the sample block. Copied. Over whatever plays.
  bool chime(const chimes::Strike *s, int n, uint32_t delayMs);
  bool chimeOn() const { return bells_ && (blows_ > blow_ || bells_->sounding()); }
  void stopSignals();                                 // the jingle and the tones
  void volume(int percent);                           // 0..100, evenly loud to the ear
  void streamGain(float g) { streamGain_ = g; }
  void hush(bool v) { hush_ = v; }                    // somebody speaks to the panel: the music all but gone
  void shed() { engine_.shedVoice(); }                // too slow: the quietest voice goes
  static const int BLOWS = 96;
  int voices() const { return engine_.activeVoices(); }

 private:
  struct Tone { SndWave wave; bool on; float ph, f, fk, env, ek, up, vol, l, r, lp; };
  void synth(float *mix, int n);
  void speech(float *mix, int n);
  void tones(float *mix, int n);
  bool feed(ns32_synth::SmfPlayer *p, ns32_synth::GmEngine &e, float *mix, int n);
  void master(int n);                                 // the synthesizer's own last stage: evened out, and bass a small loudspeaker can say

  ns32_synth::GmEngine engine_;
  ns32_synth::Effects fx_;
  ns32_synth::SmfPlayer *song_ = nullptr, *jingle_ = nullptr;
  bool loop_ = false, songHold_ = false, waiting_ = false;   // waiting_: the song stands aside for a jingle
  int tail_ = 0;
  float synGain_ = 1.7f;
  int echo_ = 0;                                   // frames of reverberation left
  ns32_radio::ByteRing *ring_ = nullptr;
  uint32_t enough_ = 0, gaps_ = 0;
  bool on_ = false, filling_ = false, last_ = false, done_ = false, hold_ = false;
  float streamGain_ = 1, fade_ = 0, duck_ = 1, ends_[2] = {0, 0};
  ns32_radio::ByteRing *vring_ = nullptr;
  bool von_ = false, vfill_ = false, vlast_ = false;
  float vpeak_ = .05f;
  int vtail_ = 0;
  bool hush_ = false;
  struct Live { uint8_t on, ch, key; int left; };
  static const int LIVE = 8;
  Live live_[LIVE] = {};
  uint8_t liveCh_ = 0;
  void liveTick(int n);
  chimes::Bells *bells_ = nullptr;
  chimes::Strike *blow0_ = nullptr;                // PSRAM, 96 of them
  int blows_ = 0, blow_ = 0, bellsOut_ = 0;
  int64_t blowAt_ = 0;                             // samples since the first moment
  Tone tone_[TONES] = {};
  int tones_ = 0;
  uint32_t rng_ = 0x2545F491;
  float vol_ = 0, volNow_ = 0;
  float hx_[2] = {0, 0}, hy_[2] = {0, 0};             // the loudspeaker's high-pass
  uint32_t quiet_ = 0;
  float mix_[2 * BLOCK], syn_[2 * BLOCK], say_[2 * BLOCK], room_[BLOCK], bass_[BLOCK];
  float level_ = 0, cg_ = 1, lo_[2] = {0, 0}, up_[2] = {0, 0}, dc_ = 0, low_ = 0, air_[2] = {0, 0};
};
