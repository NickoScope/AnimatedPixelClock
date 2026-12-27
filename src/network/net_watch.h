#pragma once
// When the radio is to be restarted, as plain arithmetic: no Arduino here, tools/webheap/check_web_heap.py runs it on the host.
//
// 2026-12-27, 16:15: the Wi-Fi task got no memory (95 refusals in half a minute), after that nothing left the board, and the
// watchdog took three minutes to restart a radio that then came back in four seconds. It had counted every request that still
// came IN as a sign of life. So under suspicion only one thing is proof: the router answered our own ping.
#include <stdint.h>

#define NET_SUSPECT_MS 120000UL          // how long the link is looked at closely after the radio went short of memory
#define NET_SUSPECT_ROUND_MS 2000UL      // from the end of one round of three pings to the next
#define NET_SUSPECT_ROUNDS 4             // rounds in a row without one answer, twelve pings: the radio is restarted
#define NET_CALM_ROUND_MS 15000UL        // without suspicion: one round so often, whatever else comes and goes. An unanswered one raises it
#define NET_OFF_RESTART_MS 90000UL       // no access point at all for this long: a whole restart, WiFi.reconnect() is not enough

struct NetSuspect {
  uint32_t sinceMs = 0;                  // 0: no suspicion
  uint8_t silent = 0;                    // rounds in a row without an answer
  void raise(uint32_t now) { sinceMs = now ? now : 1; }
  // Over only when the time is out AND the last round was answered: a dead link does not become trusted by waiting.
  bool active(uint32_t now) {
    if (sinceMs && !silent && now - sinceMs > NET_SUSPECT_MS) sinceMs = 0;
    return sinceMs != 0;
  }
  // A round is over. One that could not be started is no round: 2.20.2 counted those and cut a living link. True: restart.
  bool round(bool answered) {
    if (answered) { silent = 0; return false; }
    if (silent < 255) silent++;
    return silent >= NET_SUSPECT_ROUNDS;
  }
  void restarted() { silent = 0; }
};

// Not joined to any access point: is it time for a whole restart of the radio? lastMs is the last one, or when the link was lost.
static inline bool netOffRestartDue(uint32_t now, uint32_t lastMs) { return now - lastMs >= NET_OFF_RESTART_MS; }

// May the next piece of a long answer go to the network? Each piece waits in internal memory until the browser has it, and the
// radio takes its buffers from the same place. One second at the most: a trickle, not a dropped page.
#if defined(NET_TX_STATIC)
#define WEB_PIECE_KEEP_DMA 2048UL        // what is sent has its buffers already (wifi_buffers.cpp)
#else
#define WEB_PIECE_KEEP_DMA 6144UL
#endif
#define WEB_PIECE_WAIT_MS 1000UL
static inline bool webPieceMayGo(uint32_t dmaFree, uint32_t waitedMs) { return dmaFree >= WEB_PIECE_KEEP_DMA || waitedMs >= WEB_PIECE_WAIT_MS; }

// How much of a page may be on its way at once. loop() sends it, so the picture stands still meanwhile: two packets a round
// trip made it stand for 2.2 s (the panel, 2026-12-27, a page of 42 KB at 100 ms there and back). So the whole send buffer
// while there is memory for it, and two packets when there is not.
#if defined(NET_TX_STATIC)
#define WEB_PLENTY_DMA 4096UL
#else
#define WEB_PLENTY_DMA 12288UL
#endif
static inline uint32_t webInFlightMost(uint32_t dmaFree, uint32_t mss, uint32_t sndBuf) { return dmaFree >= WEB_PLENTY_DMA ? sndBuf : 2 * mss; }
