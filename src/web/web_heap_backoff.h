#pragma once
// The portal steps back while the radio is starving.
//
// Measured on the panel 2026-09-20 (the knowledge base,
// drafts/28-portal-hang-2026-09-20.md). A browser opening the portal makes six
// to twelve requests at once. The web server is synchronous, so the rest queue
// in lwIP, each holding internal RAM - the board has about 34 KB of it free.
// Internal free RAM fell to 7,232 B, and the **Wi-Fi task** could then not
// allocate its 1,626-byte DMA buffers (caps 0x80c): 25 failures in eleven
// seconds. Those are the buffers packets arrive in. One `GET /` took 4,224 ms,
// and the panel left the network for minutes - with the firmware still running,
// the clock still on the screen, which is why only a reset appears to fix it.
//
// What this does NOT do: invent a heap threshold. The failing allocations were
// seen with the largest free internal block anywhere from 7,668 to 12,788 B and
// not seen at 14,324 B and above, which is four samples - too few to make a
// number a rule (the project's rule: a threshold comes from a distribution, or
// it is reference only). So the panel reacts to the radio's own failure signal
// instead, which it already counts, and no threshold is guessed.
//
// While the signal is fresh the portal's large blobs - the page and its assets,
// kilobytes each, seconds to send under load - are refused with 503. The small
// JSON endpoints are never refused: /api/info is how anyone finds out what is
// wrong, and a diagnostic that goes quiet exactly when it is needed is worse
// than useless.

#include <stdint.h>

// What allocFailWifiAgeMs() returns when the Wi-Fi task has never failed an
// allocation. Far larger than any backoff, so "never" always reads as calm.
#define ALLOC_FAIL_WIFI_NEVER 0x7FFFFFFFUL

// How long after the radio's last failed allocation the portal holds back its
// big blobs. **Our choice, not a measured figure**, in the manner of
// src/fx3d/fx3d_profile.h's retry count: the observed bursts ran about eleven
// seconds, and each further blob is what feeds them, so the window only has to
// outlast one browser's retry - it re-arms on every new failure.
#define WEB_HEAP_BACKOFF_MS 3000UL

// ...but it must not re-arm for ever. Any traffic can starve those buffers -
// mDNS, MQTT, a broadcast - not only the portal, so a panel that is chronically
// short would answer 503 with no way back and no sign of it on the screen. After
// this many refusals in a row one blob goes through regardless, and the count
// starts again: the symptom then degrades to a slow portal rather than a silent
// one. **Our choice as well**; a browser's first load asks for about half a
// dozen, so this is roughly "one page load refused, then let someone in".
#define WEB_HEAP_REFUSE_STREAK 8

// Elapsed milliseconds between two millis() readings, clamped below the "never"
// sentinel. Unsigned subtraction, so the 49.7-day wrap needs no special case;
// the clamp is what keeps a genuine age from ever colliding with the sentinel.
static inline uint32_t webHeapFailAgeMs(uint32_t nowMs, uint32_t stampMs) {
  const uint32_t age = nowMs - stampMs;
  return age < ALLOC_FAIL_WIFI_NEVER ? age : ALLOC_FAIL_WIFI_NEVER - 1;
}

// The refusal streak belongs to one episode of starvation. A refusal older than
// the window is from a previous one - the window is three seconds - so the
// count starts again rather than spending the escape hatch on the first blob of
// the next episode. Pure, and keyed on the time of the last refusal rather than
// on sampling "was it calm when someone last asked": a sampled flag cannot
// notice an episode nobody asked during, which is the case this is for.
static inline uint32_t webHeapStreakNow(uint32_t streak, uint32_t sinceLastRefuseMs) {
  return sinceLastRefuseMs >= WEB_HEAP_BACKOFF_MS ? 0 : streak;
}

// The portal also waits until the memory of the previous client has come back.
// Refusing while a fetch is on the wire is only half a queue: without this the
// next request walks in before the last one has given anything up, and the
// panel steps down to nothing a request at a time - measured over the cable
// 2026-09-20, from 30,712 B to 1,268 B in six steps, every one of them "during
// web server", with nothing but a browser holding the portal open.
//
// The line is what the other consumers need to be able to start at all.
//
// **The radio's share, always.** 1,626 B for the Wi-Fi task's DMA receive
// buffer - the allocation that was measured failing, repeatedly, on the night
// the portal took the panel off the network.
#define WEB_HEAP_KEEP_FOR_RADIO  1626UL

// **The fetch's share, only while a module might still start its own task.**
// 10,240 B is the rail board's 9 KB stack plus a kilobyte (rtt_direct.cpp).
//
// Once every consumer fetches through the broker this is reserving room for
// something that never happens: the broker's stack is in .bss, taken at link
// time, and no module creates a fetch task at all. Measured 2026-09-21, one
// boot in seven leaves a largest block of 8,692 B - below the old combined
// line, so the portal refused everything, on a panel where nothing whatsoever
// needed that 10 KB. The reservation outlived the thing it protected.
//
// It is still right when the broker is down, because then every module does
// create its own task again. So it is a parameter, not a constant.
#define WEB_HEAP_KEEP_FOR_FETCH  10240UL
#define WEB_HEAP_KEEP_FOR_OTHERS (WEB_HEAP_KEEP_FOR_RADIO + WEB_HEAP_KEEP_FOR_FETCH)

// **The response's own share, in the pool the radio allocates from.**
// Measured over the cable 2026-09-22 on NickoScopeMatrix-64x128-01 (v2.5.3,
// which added the DMA-capable figures to [mem] and /api/info): opening the
// portal took the largest DMA-capable internal block 11,252 -> 5,108 -> 3,572
// -> 1,396 B in four consecutive "during web server" steps, while the largest
// block of the general internal pool - the one this guard used to read - sat
// at 7,668 B and let every request through. The Wi-Fi task then failed its
// 1,626 B allocation with caps 0x80c = INTERNAL|DMA|8BIT, and the link was
// gone. The radio does not allocate from "internal"; it allocates from the
// DMA-capable part of it, which is smaller, and that is what has to be read.
//
// The figure is not guessed: it is lwIP's per-connection send buffer, the most
// one response can have queued at once (sdkconfig CONFIG_LWIP_TCP_SND_BUF_DEFAULT,
// 5,760 B in this build), and it matches the ~6 KB step measured per request.
#if defined(__has_include)
#if __has_include("sdkconfig.h")
#include "sdkconfig.h"
#endif
#endif
#if defined(NET_TX_STATIC)
#define WEB_HEAP_KEEP_FOR_RESPONSE 1626UL   // what is sent has its buffers already (src/network/wifi_buffers.cpp); two packets coming in
#elif defined(CONFIG_LWIP_TCP_SND_BUF_DEFAULT)
#define WEB_HEAP_KEEP_FOR_RESPONSE ((uint32_t)CONFIG_LWIP_TCP_SND_BUF_DEFAULT)
#else
#define WEB_HEAP_KEEP_FOR_RESPONSE 5760UL   // host test: the build's sdkconfig value
#endif
#define WEB_HEAP_KEEP_DMA (WEB_HEAP_KEEP_FOR_RADIO + WEB_HEAP_KEEP_FOR_RESPONSE)

// True when a large response would leave the radio - and, when modules still
// start their own fetch tasks, a fetch - with nothing. `largestFreeBlock` is the
// general internal pool (task stacks), `largestDmaBlock` the DMA-capable part
// the radio's receive buffers come from; a response has to fit in the second
// with the radio's buffer still left over. `brokerUp` says whether anything can
// still ask for a task-sized contiguous block.
// 2026-12-27: the DMA line is of what is free in all, and only one packet of it has to be in one piece. After a restart of
// Wi-Fi the panel had 13,464 B free, the largest piece 4,596 B, and refused every page until it was switched off. A page
// keeps two packets on their way now (src/net/in_flight.h), each with a buffer of its own.
static inline bool webHeapTooTight(uint32_t largestFreeBlock, uint32_t largestDmaBlock, bool brokerUp, uint32_t freeDma) {
  const uint32_t keep = brokerUp ? WEB_HEAP_KEEP_FOR_RADIO : WEB_HEAP_KEEP_FOR_OTHERS;
  return largestFreeBlock < keep || largestDmaBlock < WEB_HEAP_KEEP_FOR_RADIO || freeDma < WEB_HEAP_KEEP_DMA;
}

// True while the portal should refuse large responses: the radio failed
// recently, and we have not already refused a whole page load's worth in a row.
// Pure, so the host test drives both halves without a panel.
static inline bool webHeapBackoffActive(uint32_t wifiFailAgeMs, uint32_t refusedInARow) {
  return wifiFailAgeMs < WEB_HEAP_BACKOFF_MS && refusedInARow < WEB_HEAP_REFUSE_STREAK;
}
