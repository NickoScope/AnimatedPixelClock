// A talk between panels: this Sense sends its microphone to the other panel, by UDP, sealed (../../src/link/call_media.h).
// The panel agrees the talk on its telex line and tells here where the voice goes and the key of this one talk (lnk::TALK_SET,
// every two seconds; without it the talk stops). What comes back is heard by the panel itself: it has the loudspeaker.
// PENDING: this file is not in xiao/src, so it is in no firmware. See README.md beside it.
// Not here yet: the camera's pictures. When they come: only while the microphone is open (flags 2 and 4 both), for that is
// what a click of the knob on the panel has allowed, and nothing else may open a camera. Compiled, and never yet run on a Sense (30 December 2026).
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_random.h>
#include <lwip/sockets.h>
#include <mbedtls/gcm.h>
#include <atomic>
#include <string>
#include "call_media.h"
#include "talk_proto.h"
#include "home.h"
#include "module.h"
#include "panel_wire.h"
#include "sound.h"

static bool begin();
static void tick(uint32_t now);
static void take(const lnk::Frame &f);
MODULE(call, lnk::CAN_TALK, begin, tick, take);

namespace {
const size_t kRing = 16000;                                 // a second of the microphone
portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
lnk::TalkSet s_set = {};                                    // under s_mux
volatile uint32_t s_setMs = 0;
std::atomic<uint32_t> s_gen{0}, s_sent{0};
const char *volatile s_state = "off";
const char *volatile s_trouble = nullptr;

bool cipher(void *ctx, bool seal, const uint8_t *, const uint8_t nonce[12], const uint8_t *aad, size_t aadN, uint8_t *data, size_t n, uint8_t tag[nkcall::kTag]) {
  mbedtls_gcm_context *g = (mbedtls_gcm_context *)ctx;
  if (seal) return !mbedtls_gcm_crypt_and_tag(g, MBEDTLS_GCM_ENCRYPT, n, nonce, 12, aad, aadN, data, data, nkcall::kTag, tag);
  return !mbedtls_gcm_auth_decrypt(g, n, nonce, 12, aad, aadN, tag, nkcall::kTag, data, data);
}
lnk::TalkSet now(uint32_t &gen) {
  portENTER_CRITICAL(&s_mux);
  lnk::TalkSet s = s_set; gen = s_gen;
  portEXIT_CRITICAL(&s_mux);
  if (millis() - s_setMs >= lnk::kOrderLostMs) s.on = 0;    // the panel has gone silent: so does the microphone
  return s;
}

void work(void *) {
  static uint8_t pk[nkcall::kMostPacket];
  static int16_t pcm[nkcall::kFrame];
  int16_t *ring = (int16_t *)heap_caps_malloc(kRing * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  for (;;) {
    uint32_t gen;
    lnk::TalkSet s = now(gen);
    if (!s.on || !ring) { s_state = "off"; delay(50); continue; }
    // one talk, until its address or key changes or the panel says no more
    HomeHold hold;
    std::string why;
    s_state = "joining";
    if (!homeOnline([&] { uint32_t g; return now(g).on && g == gen; }, why)) { s_trouble = "a talk: no Wi-Fi here"; delay(1000); continue; }
    mbedtls_gcm_context g;
    mbedtls_gcm_init(&g);
    const int fd = lwip_socket(AF_INET, SOCK_DGRAM, 0);
    sockaddr_in to = {};
    to.sin_family = AF_INET; to.sin_port = htons(s.port); memcpy(&to.sin_addr.s_addr, s.ip, 4);
    if (fd < 0 || mbedtls_gcm_setkey(&g, MBEDTLS_CIPHER_ID_AES, s.key, 256)) { s_trouble = "a talk: no socket or no cipher"; if (fd >= 0) lwip_close(fd); mbedtls_gcm_free(&g); delay(1000); continue; }
    // Its own number for all it sends: no two packets under one key may look alike to the cipher, also after a restart here.
    const uint32_t session = esp_random(), t0 = millis();
    const bool caller = s.flags & 1;
    nkcall::Adpcm coder;
    uint16_t vseq = 0, aseq = 0;
    uint32_t aliveMs = 0;
    size_t at = 0;
    bool mic = false;
    s_trouble = nullptr;
    for (;;) {
      uint32_t g2;
      s = now(g2);
      if (!s.on || g2 != gen) break;
      const bool want = s.flags & 2;
      if (want && !mic) { if (soundRing(ring, kRing)) { mic = true; at = 0; coder = nkcall::Adpcm(); } else s_trouble = "a talk: the microphone is taken"; }
      if (!want && mic) { soundTapeStop(); mic = false; }
      s_state = mic ? "talking" : "listening";
      if (mic) {
        size_t have = soundRingAt();
        if (have - at > kRing / 2) at = have - nkcall::kFrame;              // fell behind: the newest, not the oldest
        while (have - at >= (size_t)nkcall::kFrame) {
          for (int i = 0; i < nkcall::kFrame; i++) pcm[i] = ring[(at + i) % kRing];
          at += nkcall::kFrame;
          size_t n = nkcall::headPut(pk, {nkcall::VOICE, nkcall::TALK, session, vseq++, millis() - t0});
          nkcall::voicePack(coder, pcm, pk + n);
          n = nkcall::seal(cipher, &g, s.key, caller, pk, n + nkcall::kVoiceBytes);
          if (n && lwip_sendto(fd, pk, n, 0, (sockaddr *)&to, sizeof to) > 0) s_sent++;
        }
      }
      if (millis() - aliveMs >= 500) {                                       // "I am here", also while only listening
        aliveMs = millis();
        size_t n = nkcall::headPut(pk, {nkcall::ALIVE, (uint8_t)(mic ? nkcall::TALK : 0), session, aseq++, millis() - t0});
        n = nkcall::seal(cipher, &g, s.key, caller, pk, n);
        if (n) lwip_sendto(fd, pk, n, 0, (sockaddr *)&to, sizeof to);
      }
      delay(5);
    }
    if (mic) soundTapeStop();
    lwip_close(fd);
    mbedtls_gcm_free(&g);
    memset(&s, 0, sizeof s);
  }
}
}  // namespace

static bool begin() {
  self.say("off");
  return xTaskCreatePinnedToCore(work, "call", 6144, nullptr, 3, nullptr, 0) == pdPASS;
}

static void take(const lnk::Frame &f) {
  if (f.type != lnk::TALK_SET || f.n < sizeof(lnk::TalkSet)) return;
  lnk::TalkSet s;
  memcpy(&s, f.data, sizeof s);
  portENTER_CRITICAL(&s_mux);
  if (s.on != s_set.on || s.port != s_set.port || memcmp(s.ip, s_set.ip, 4) || memcmp(s.key, s_set.key, 32)) s_gen++;      // another talk
  s_set = s;
  portEXIT_CRITICAL(&s_mux);
  s_setMs = millis();
}

static void tick(uint32_t now) {
  if (!wireUp()) { portENTER_CRITICAL(&s_mux); memset(&s_set, 0, sizeof s_set); s_gen++; portEXIT_CRITICAL(&s_mux); }      // no panel, no talk, no key
  self.say(s_state);
  static uint32_t at = 0;
  if (strcmp(s_state, "off") && now - at >= 2000) {
    at = now;
    const lnk::Value v[] = {value("sent", s_sent, "")};
    self.values(v, 1);
  }
  static const char *was = nullptr;
  const char *t = s_trouble;
  if (t != was) { was = t; if (t) wireTell(t); }
}
