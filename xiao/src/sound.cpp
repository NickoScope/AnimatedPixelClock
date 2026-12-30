// The microphone on the camera board (PDM). OFF until the panel asks.
//   listen   the visualizer's packet, 25 a second: the panel's own analysis (src/audio/audio_dsp.cpp), done here
//   rec      so many seconds of sound as a WAV, 16 kHz
// The work is a task on core 0; loop() carries the results.
#include <Arduino.h>
#include <driver/i2s.h>
#include <esp_heap_caps.h>
#include <new>
#include "audio_dsp.h"
#include "blob.h"
#include "board.h"
#include "module.h"
#include "phrase.h"
#include "sound.h"

static bool begin();
static void tick(uint32_t now);
static void take(const lnk::Frame &f);
MODULE(sound, lnk::CAN_MIC, begin, tick, take);

namespace {
const i2s_port_t PORT = I2S_NUM_0;                          // only this one has PDM
const int kMostS = 20;
volatile bool     s_listen = false;
volatile uint32_t s_orderMs = 0;
volatile uint8_t  s_rec = 0, s_recS = 0;
volatile bool     s_phrase = false;                        // the recording ends when the speaker does (the order's 0x100)
uint8_t  s_recDone = 0;
const char *volatile s_trouble = nullptr;
portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
uint8_t  s_packet[audiodsp::kPacketLen];
uint32_t s_packets = 0;
float    s_db = -120, s_bpm = 0;
uint32_t s_beats = 0, s_dspUs = 0;
Blob s_blob;
audiodsp::Dsp   *s_dsp = nullptr;
audiodsp::Frame *s_frame = nullptr;
int16_t *s_hop = nullptr;                                   // stereo, as the analysis takes it
int16_t *volatile s_tape = nullptr;                         // the film's sound goes here
volatile size_t s_tapeN = 0, s_tapeMost = 0;
volatile bool s_ring = false;                               // the tape goes round: a talk (call.cpp)
void *ps(size_t n) { return heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }

bool open() {
  i2s_config_t c = {};
  c.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_RX | I2S_MODE_PDM);
  c.sample_rate = audiodsp::kFs;
  c.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
  c.channel_format = I2S_CHANNEL_FMT_ONLY_LEFT;
  c.communication_format = I2S_COMM_FORMAT_STAND_I2S;
  c.dma_buf_count = 6;
  c.dma_buf_len = audiodsp::kHop / 2;
  i2s_pin_config_t p = {};
  p.mck_io_num = p.bck_io_num = p.data_out_num = I2S_PIN_NO_CHANGE;
  p.ws_io_num = pin::MIC_CLK;
  p.data_in_num = pin::MIC_DATA;
  if (i2s_driver_install(PORT, &c, 0, nullptr) != ESP_OK) return false;
  if (i2s_set_pin(PORT, &p) != ESP_OK) { i2s_driver_uninstall(PORT); return false; }
  return true;
}

void wavHead(uint8_t *h, uint32_t bytes, uint32_t rate) {
  const uint32_t all = bytes + 36, fmt = 16, perS = rate * 2;
  const uint16_t pcm = 1, ch = 1, block = 2, bits = 16;
  memcpy(h, "RIFF", 4); memcpy(h + 4, &all, 4); memcpy(h + 8, "WAVEfmt ", 8); memcpy(h + 16, &fmt, 4);
  memcpy(h + 20, &pcm, 2); memcpy(h + 22, &ch, 2); memcpy(h + 24, &rate, 4); memcpy(h + 28, &perS, 4);
  memcpy(h + 32, &block, 2); memcpy(h + 34, &bits, 2); memcpy(h + 36, "data", 4); memcpy(h + 40, &bytes, 4);
}

void work(void *) {
  static int16_t mono[audiodsp::kHop];
  bool on = false;
  uint8_t *wav = nullptr, id = 0;
  size_t wavAt = 0, wavOf = 0;
  float dc = 0;
  uint32_t openedMs = 0;
  static Phrase phrase;
  // Three samples into one for the recording: a low-pass under 8 kHz, then every third.
  static float tail[24];
  float fir[24], sum = 0;
  for (int i = 0; i < 24; i++) {
    const float t = i - 11.5f, x = (float)M_PI * t * 2.0f * 7000.0f / audiodsp::kFs;
    sum += fir[i] = sinf(x) / x * (0.54f - 0.46f * cosf(2 * (float)M_PI * i / 23));
  }
  for (float &v : fir) v /= sum;
  int tailAt = 0, third = 0;
  for (;;) {
    const bool listen = s_listen && millis() - s_orderMs < lnk::kOrderLostMs;
    if (!listen && !s_rec && !s_tape) {
      if (on) { i2s_driver_uninstall(PORT); on = false; }
      delay(50);
      continue;
    }
    if (!on) {
      if (!open()) { s_trouble = "the microphone does not start"; s_rec = 0; delay(3000); continue; }
      on = true; s_trouble = nullptr; openedMs = millis();
    }
    size_t got = 0;
    if (i2s_read(PORT, mono, sizeof mono, &got, pdMS_TO_TICKS(200)) != ESP_OK || got != sizeof mono) { s_trouble = "no sound from the microphone"; continue; }
    if (millis() - openedMs < 250) { dc = mono[0]; continue; }           // it clicks when it starts
    for (int i = 0; i < audiodsp::kHop; i++) {
      dc += (mono[i] - dc) * 0.001f;
      const float v = constrain((mono[i] - dc) * 4.0f, -32767.0f, 32767.0f);   // a quiet part: 12 dB up
      s_hop[i * 2] = s_hop[i * 2 + 1] = (int16_t)v;
      if (!s_rec && !s_tape) continue;
      tail[tailAt] = v; tailAt = (tailAt + 1) % 24;
      if (++third < 3) continue;
      third = 0;
      float o = 0;
      for (int k = 0; k < 24; k++) o += fir[k] * tail[(tailAt + k) % 24];
      const int16_t s = (int16_t)constrain(o, -32767.0f, 32767.0f);
      if (s_tape && (s_ring || s_tapeN < s_tapeMost)) { s_tape[s_ring ? s_tapeN % s_tapeMost : s_tapeN] = s; s_tapeN = s_tapeN + 1; }
      if (s_rec) {
        if (!wav) {
          wavOf = 44 + (size_t)s_recS * 16000 * 2;
          wavAt = 44; id = s_rec;
          wav = (uint8_t *)ps(wavOf);
          if (!wav) { s_trouble = "no memory for the recording"; s_rec = 0; break; }
          wavHead(wav, wavOf - 44, 16000);
          phrase = Phrase();
        }
        memcpy(wav + wavAt, &s, 2);
        wavAt += 2;
        if (s_phrase && phrase.feed(s)) { wavOf = wavAt; wavHead(wav, wavOf - 44, 16000); }
        if (wavAt >= wavOf) {
          soundLoud((int16_t *)(wav + 44), (wavOf - 44) / 2);
          if (!s_blob.offer(lnk::RECORDING, id, wav, wavOf, 0, 0, 15000)) heap_caps_free(wav);
          wav = nullptr;
          s_rec = 0;
        }
      }
    }
    if (!listen) continue;
    const uint32_t t = micros();
    const bool fresh = s_dsp->processHop(s_hop, *s_frame);
    s_dspUs = micros() - t;
    if (!fresh) continue;
    portENTER_CRITICAL(&s_mux);
    s_db = s_frame->levelDb; s_bpm = s_frame->bpm; s_beats = s_frame->beats;
    if (s_frame->published) { memcpy(s_packet, s_frame->packet, sizeof s_packet); s_packets++; }
    portEXIT_CRITICAL(&s_mux);
  }
}
}  // namespace

void soundTape(int16_t *to, size_t samples) { s_ring = false; s_tapeN = 0; s_tapeMost = samples; s_tape = to; }
bool soundRing(int16_t *to, size_t samples) { if (s_tape) return false; s_tapeN = 0; s_tapeMost = samples; s_ring = true; s_tape = to; return true; }
size_t soundRingAt() { return s_tapeN; }
size_t soundTapeStop() {
  s_tape = nullptr;
  delay(30);                                 // a turn of the task that still saw it is over
  return s_tapeN;
}
void soundLoud(int16_t *a, size_t n) {       // a voice from across the room is quiet
  int peak = 1;
  for (size_t j = 0; j < n; j++) peak = max(peak, abs((int)a[j]));
  const float up = constrain(26000.0f / peak, 1.0f, 24.0f);
  for (size_t j = 0; j < n; j++) a[j] = (int16_t)(a[j] * up);
}

static bool begin() {
  static const uint8_t PINS[] = {pin::MIC_CLK, pin::MIC_DATA};
  if (!pin::take("sound", PINS, 2)) return false;
  void *d = ps(sizeof(audiodsp::Dsp)), *f = ps(sizeof(audiodsp::Frame));
  s_hop = (int16_t *)ps(audiodsp::kHop * 4);
  if (d) s_dsp = new (d) audiodsp::Dsp();
  if (f) s_frame = new (f) audiodsp::Frame();
  if (!d || !f || !s_hop || !s_dsp->begin(ps)) { self.fault("no memory"); return false; }
  self.say("off");
  return xTaskCreatePinnedToCore(work, "sound", 8192, nullptr, 3, nullptr, 0) == pdPASS;
}

static void take(const lnk::Frame &f) {
  s_blob.take(f);
  lnk::Order o;
  if (!orderFor("sound", f, o)) return;
  if (!strcmp(o.what, "rec")) {
    if (o.id && o.id != s_recDone && !s_rec) { s_recDone = o.id; s_phrase = o.arg & 0x100; s_recS = (uint8_t)constrain((int)(o.arg & 0xFF), 1, kMostS); s_rec = o.id; }
    return;
  }
  s_listen = !strcmp(o.what, "listen");
  s_orderMs = millis();
}

static void tick(uint32_t now) {
  if (!wireUp()) { s_listen = false; s_recDone = 0; }
  s_blob.tick(now);
  const bool on = s_listen && now - s_orderMs < lnk::kOrderLostMs;
  self.say(s_rec ? "recording" : on ? "listening" : "off");
  static uint32_t seen = 0, at = 0;
  if (seen != s_packets) {
    uint8_t p[audiodsp::kPacketLen];
    portENTER_CRITICAL(&s_mux);
    seen = s_packets;
    memcpy(p, s_packet, sizeof p);
    portEXIT_CRITICAL(&s_mux);
    wireSend(lnk::SOUND, p, sizeof p);
  }
  if (on && now - at >= 2000) {
    at = now;
    const lnk::Value v[] = {value("level", s_db, "dB"), value("bpm", s_bpm, ""), value("beats", s_beats, ""), value("dsp", s_dspUs / 1000.0f, "ms")};
    self.values(v, 4);
  }
  static const char *was = nullptr;
  const char *t = s_trouble;
  if (t != was) { was = t; if (t) wireTell(t); }
}

bool soundBands(float *to) {
  if (!s_listen) return false;
  portENTER_CRITICAL(&s_mux);
  for (int i = 0; i < audiodsp::kBands; i++) to[i] = s_packet[4 + i] / 255.0f;
  portEXIT_CRITICAL(&s_mux);
  return true;
}
