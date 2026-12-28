#include "sky.h"

#if defined(SKY_ENABLED)

#include <Arduino.h>
#include <atomic>
#include <freertos/FreeRTOS.h>

#include "../agent/agent_roots.h"
#include "../net/net_broker.h"
#include "../util/psram_json.h"
#include "../util/psram_state.h"
#include "sky_model.h"

#if defined(AGENT_TEST_HOST)
#define SKY_URL "https://" AGENT_TEST_HOST ":8798/api/v3/lat/43.55/lon/7.01/dist/44"      // the twin's: tools/sky/fake_adsbfi.py
#define SKY_ROOTS nullptr
#else
#define SKY_URL "https://opendata.adsb.fi/api/v3/lat/43.55/lon/7.01/dist/44"              // 44 nautical miles: the 80 km of the widest chart
#define SKY_ROOTS kAgentRootsPem
#endif

// Three lists: loop() fills one, the effect's task reads one, the third lies between them. They change hands under the lock by
// their numbers, so neither waits for the other and a list is never seen half written.
static PSRAM_ARRAY(SkyList, s_list, [3]);
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static uint8_t s_mine = 0, s_mid = 1, s_reads = 2;
static bool s_fresh = false;

static std::atomic<uint32_t> s_readMs{0};                    // when a script last asked, 0 never
struct SkyStat { uint32_t rev, atMs, seq, nextMs, asked, good, bytes; int32_t code; uint16_t heard; uint8_t n, fails; bool busy, on; };
static PSRAM_OBJECT(SkyStat, st);

const SkyList *skyReader(bool newest) {
  const uint32_t now = millis();
  s_readMs.store(now ? now : 1, std::memory_order_relaxed);
  if (newest) {
    portENTER_CRITICAL(&s_lock);
    if (s_fresh) { const uint8_t t = s_reads; s_reads = s_mid; s_mid = t; s_fresh = false; }
    portEXIT_CRITICAL(&s_lock);
  }
  return &s_list[s_reads];
}
uint8_t skyState() { return skyStateOf(st.rev, millis() - st.atMs, st.fails); }

static void collect(uint32_t now) {
  NbMailbox *mb = nbMailbox(NB_SKY);
  if (!mb) return;
  const uint32_t seq = mb->seq.load(std::memory_order_acquire);
  if (seq == st.seq) return;
  st.seq = seq; st.busy = false; st.asked++; st.code = mb->code; st.bytes = mb->bodyLen;
  SkyList &l = s_list[s_mine];
  if (st.code == 200 && skyRead(mb->body, mb->bodyLen, &l, psramJson())) {
    l.rev = st.rev + 1; l.atMs = now;
    st.good++; st.fails = 0; st.heard = l.heard; st.n = l.n; st.atMs = now; st.rev = l.rev;
    portENTER_CRITICAL(&s_lock);
    const uint8_t t = s_mine; s_mine = s_mid; s_mid = t; s_fresh = true;
    portEXIT_CRITICAL(&s_lock);
  } else {
    if (st.fails < 200) st.fails++;
    Serial.printf("[sky] no good answer: %ld, %lu B\n", (long)st.code, (unsigned long)st.bytes);
  }
  st.nextMs = now + skyWaitMs(st.fails);
}

void skyLoop() {
  const uint32_t now = millis(), r = s_readMs.load(std::memory_order_relaxed);
  if (st.busy) collect(now);
  const bool on = r && (int32_t)(now - r) < 3000;                          // r is the other core's and may be a moment ahead
  if (on && !st.on && st.fails) { st.fails = 0; st.nextMs = now; }          // somebody opened the page: do not make them wait five minutes
  st.on = on;
  if (!on || st.busy || (int32_t)(now - st.nextMs) < 0) return;
  NbRequest q = {};
  q.url = SKY_URL; q.caCert = SKY_ROOTS; q.timeoutMs = 12000;
  st.busy = nbSubmitRequest(NB_SKY, q, !st.rev);                            // a person waits for the first one
  if (!st.busy) st.nextMs = now + 1000;
}

void skyInfoJson(JsonObject o) {
  o["on"] = st.on; o["state"] = skyState(); o["asked"] = st.asked; o["good"] = st.good; o["code"] = st.code; o["bytes"] = st.bytes;
  o["heard"] = st.heard; o["kept"] = st.n; o["rev"] = st.rev;
  if (st.rev) o["ageS"] = (millis() - st.atMs) / 1000;
}

#endif  // SKY_ENABLED
