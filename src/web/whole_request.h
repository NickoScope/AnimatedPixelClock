#pragma once
// Is the request that has begun to arrive here whole? Plain C++: tools/web/whole_request_test.cpp.
//
// The library's server reads a request by waiting for it inside loop(). One that breaks off half way - a phone that lost its
// Wi-Fi, a port scanner - held loop() past the watchdog's 15 s and restarted the panel (the crash tests of 2026-12-28). So
// PacedServer looks at what has come without taking it, and lets the library read only what need not be waited for.

#include <stddef.h>
#include <stdint.h>

#define WR_SEEN_AHEAD 5000            // as much as the socket's window holds (TCP_WND 5744)
#define WR_BODY_MAX   (40u << 20)     // more than the whole flash

enum WrVerdict : int8_t { WR_REFUSE = -1, WR_WAIT = 0, WR_READ = 1, WR_READ_LONG = 2 };      // LONG: the body will be waited for on the way

static inline char wrLow(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }

// Where the value of a header begins, 0 if it is not among the first `head` characters. `name` in small letters.
static inline size_t wrFind(const char *b, size_t head, const char *name) {
  for (size_t i = 0; i < head; i++) {
    size_t k = 0;
    while (name[k] && i + k < head && wrLow(b[i + k]) == name[k]) k++;
    if (name[k]) continue;
    for (i += k; b[i] == ' ' || b[i] == '\t'; i++) {}
    return i;
  }
  return 0;
}

// b, n: the beginning of what has arrived; cap: the most that could be shown here; there: how much has arrived in all.
static inline WrVerdict wholeRequest(const char *b, size_t n, size_t cap, size_t there) {
  if (!n) return WR_WAIT;
  if (b[0] < 'A' || b[0] > 'Z') return WR_REFUSE;                      // a method is capitals; https says 0x16
  size_t head = 0;
  for (size_t i = 3; i < n && !head; i++) if (b[i] == '\n' && b[i - 1] == '\r' && b[i - 2] == '\n' && b[i - 3] == '\r') head = i + 1;
  if (!head) return n >= cap ? WR_READ_LONG : WR_WAIT;                 // more headers than fit here: let the library see to it
  uint32_t body = 0;
  if (const size_t at = wrFind(b, head, "\r\ncontent-length:")) {
    size_t i = at;
    if (b[i] < '0' || b[i] > '9') return WR_REFUSE;
    for (; b[i] >= '0' && b[i] <= '9'; i++) { body = body * 10 + (uint32_t)(b[i] - '0'); if (body > WR_BODY_MAX) return WR_REFUSE; }
  }
  const bool all = there >= head + body, form = wrFind(b, head, "\r\ncontent-type: multipart/") != 0;
  if (!all && head + body <= WR_SEEN_AHEAD) return WR_WAIT;
  if (form) {                                                          // the library looks for a form's lines for ever, connection or none
    size_t part = 0;
    for (size_t i = head + 3; i < n && !part; i++) if (b[i] == '\n' && b[i - 1] == '\r' && b[i - 2] == '\n' && b[i - 3] == '\r') part = i + 1;
    if (!part && n < cap) return all ? WR_REFUSE : WR_WAIT;
    if (all && n >= head + body) {                                     // the last boundary has two dashes after it
      size_t e = head + body;
      while (e > head && (b[e - 1] == '\r' || b[e - 1] == '\n')) e--;
      if (e < head + 2 || b[e - 1] != '-' || b[e - 2] != '-') return WR_REFUSE;
    }
  }
  return all ? WR_READ : WR_READ_LONG;
}

// How long to wait for the rest. A browser opens connections ahead of need and says nothing on them: with others at the door such
// a one goes after a second.
static inline uint32_t wrPatienceMs(bool begun, bool othersWait) { return !othersWait ? 5000 : begun ? 2500 : 1000; }
