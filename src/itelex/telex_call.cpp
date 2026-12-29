// See telex_call.h.
#include "telex_call.h"
#include <stdio.h>

namespace telex {
namespace {
const uint32_t kGreetMs = 5000;        // so long the caller waits to be asked who he is
const uint32_t kReceiptMs = 12000;     // and for the answer to his own question
const uint32_t kStuckMs = 25000;       // nothing has been shown at the other end for so long
const uint32_t kTypingMs = 120000;     // a person at a phone, thinking
bool figure(char c) { return c >= '0' && c <= '9'; }
uint32_t up(uint32_t c) {
  if (c >= 'a' && c <= 'z') return c - 32;
  if (c >= 0x430 && c <= 0x44F) return c - 32;
  if (c >= 0x450 && c <= 0x45F) return c - 80;
  if (c >= 0xE0 && c <= 0xFE && c != 0xF7) return c - 32;
  return c;
}
}  // namespace

bool parseWho(const char *s, size_t n, From &o) {
  size_t i = 0;
  while (i < n && s[i] == ' ') i++;
  const size_t from = i;
  uint32_t v = 0;
  while (i < n && figure(s[i]) && i - from < 10) v = v * 10 + (s[i++] - '0');
  const size_t d = i - from;
  if (d < 3 || d > 9 || (i < n && s[i] != ' ')) return false;
  while (i < n && s[i] == ' ') i++;
  size_t m = n - i;
  while (m && s[i + m - 1] == ' ') m--;
  if (m >= kName) return false;                       // no answerback is so long: this is a telegram that begins with a number
  o.number = v; memcpy(o.name, s + i, m); o.name[m] = 0;
  return true;
}

size_t takeApart(const char *a, size_t n, From &from, char *out, size_t cap) {
  from.number = 0; from.name[0] = 0;
  const auto blank = [](char c) { return c == ' ' || c == '\n' || c == '\r'; };
  size_t b = 0;
  while (b < n && blank(a[b])) b++;
  size_t e = b;
  while (e < n && a[e] != '\n' && a[e] != '\r') e++;
  if (parseWho(a + b, e - b, from)) { b = e; while (b < n && blank(a[b])) b++; }
  while (n > b && blank(a[n - 1])) n--;
  size_t k = 0;
  for (size_t i = b; i < n && k + 1 < cap; i++) if (a[i] != '\r') out[k++] = a[i];
  while (k && (out[k - 1] & 0xC0) == 0x80 && n - b >= cap) k--;             // cut at the end of a letter
  if (k && ((uint8_t)out[k - 1] & 0xC0) == 0xC0) k--;
  out[k] = 0;
  readable(out, cap);
  readable(from.name, sizeof from.name);
  return strlen(out);
}

namespace {
bool russian(uint32_t c) { return c >= 0x410 && c <= 0x44F; }
}
void readable(char *s, size_t cap) {
  size_t n = strlen(s), i = 0;
  uint32_t before = 0;
  while (i < n) {
    const size_t at = i;
    const uint32_t c = itx::utf8Next(s, n, &i);
    size_t j = i;
    const uint32_t after = i < n ? itx::utf8Next(s, n, &j) : 0;
    if (c == '4' && !figure((char)before) && !figure((char)after) && (russian(before) || russian(after)) && n + 2 <= cap) {
      memmove(s + at + 2, s + at + 1, n - at);
      s[at] = (char)0xD0; s[at + 1] = (char)0xA7; n++; i = at + 2;
      before = 0x427;
    } else before = c;
  }
}

size_t tidy(char *s) {
  const size_t n = strlen(s);
  size_t i = 0, k = 0;
  while (i < n) {
    const size_t was = i;
    uint32_t c = up(itx::utf8Next(s, n, &i));
    if (c == '\t') c = ' ';
    if (c == '\r' || c == 0xFFFD || (c < 32 && c != '\n') || c == 0x7F || c > 0xFFFF || (c >= 0xE000 && c < 0xF900)) continue;
    if (c == 0x401) c = 0x415;                                         // the code has no such letter: E, as in a telegram
    if (c == 0xAB || c == 0xBB || (c >= 0x201C && c <= 0x201E)) c = '"';
    if (c == 0x2013 || c == 0x2014) c = '-';
    if (c == '!') c = '.';
    if (c != '\n' && c != ' ' && c != 0x427 && c < 0xE000) {           // what the line has no sign for, as it will come there
      itx::BaudotEncoder e(itx::Coding::MTK2); itx::BaudotDecoder d(itx::Coding::MTK2);
      uint8_t code[itx::kMaxCodesPerChar]; uint32_t back = 0; int signs = 0;
      const size_t q = e.encode(c, code);
      for (size_t z = 0; z < q; z++) { const uint32_t r = d.decode(code[z]); if (r != itx::kNone) { back = r; signs++; } }
      if (signs == 1 && back >= 32) c = back; else if (!signs) continue;
    }
    char u[4];
    const size_t m = itx::utf8Put(c, u);
    if (k + m > i) { i = was + 1; continue; }                          // never past what has been read
    memcpy(s + k, u, m); k += m;
  }
  while (k && (s[k - 1] == ' ' || s[k - 1] == '\n')) k--;
  s[k] = 0;
  return k;
}

void Call::start(bool caller, uint32_t number, const char *answerback, const char *text, Write w, void *ctx, uint32_t now) {
  w_ = w; ctx_ = ctx; caller_ = caller; number_ = number;
  open_ = asked_ = wru_ = whole_ = false; end_ = NONE;
  n_ = shownAt_ = outAt_ = 0; got_[0] = 0; was_ = 0; seen_ = 0; heard_ = now;
  t0_ = at_ = showMs_ = moveMs_ = now;
  snprintf(back_, sizeof back_, "%s", answerback ? answerback : "");
  outN_ = caller ? (size_t)snprintf(out_, sizeof out_, "\r\n%s\r\n", text ? text : "") : 0;
  if (outN_ >= sizeof out_) outN_ = sizeof out_ - 1;
  itx::SessionConfig c;
  c.answerback = back_;
  c.asciiIdleTimeoutMs = kTypingMs;
  itx::SessionHandlers h;
  h.ctx = this; h.write = tWrite; h.onConnected = tOpen; h.onChar = tChar; h.onWru = tWru; h.onEnd = tEnd;
  s_.begin(caller ? itx::Session::Role::Caller : itx::Session::Role::Called, false, "", c, h, now);
  s_.setAutoPrinted(caller);
}

void Call::tChar(void *c, uint32_t cp) {
  Call *t = (Call *)c;
  if (t->caller_ && !t->wru_) return;                 // before our question it is chatter
  if (cp == 8 || cp == 0x7F) return;
  char u[4];
  const size_t m = itx::utf8Put(cp == 7 ? 0x20 : cp, u);
  if (t->n_ + m >= sizeof t->got_) return;            // fuller than a telegram may be: the rest is not kept
  memcpy(t->got_ + t->n_, u, m); t->n_ += m; t->got_[t->n_] = 0;
}

void Call::tEnd(void *c, const char *why) {
  Call *t = (Call *)c;
  t->whole_ = !strcmp(why, "end");
  if (t->caller_ && t->end_ == NONE) t->end_ = !strcmp(why, "rejected") ? BUSY : t->wru_ ? NO_RECEIPT : LOST;
  t->shownAt_ = t->n_;
}

void Call::finish(End e) { end_ = e; s_.hangup("done"); }

uint8_t Call::percent() const {
  if (!outN_) return 0;
  const size_t left = outN_ - outAt_ + s_.inFlight();
  return (uint8_t)(left >= outN_ ? 0 : (outN_ - left) * 100 / outN_);
}

void Call::poll(uint32_t now) {
  if (over()) return;
  if (!caller_) {
    if (open_ && !wru_ && !s_.ascii()) wru_ = s_.sendWru();
    // the screen's pace; what stands there is what the caller hears of
    while (shownAt_ < n_ && now - showMs_ >= 1000 / kShowPerS) {
      showMs_ += 1000 / kShowPerS;
      do shownAt_++; while (shownAt_ < n_ && (got_[shownAt_] & 0xC0) == 0x80);
      s_.printed(1);
    }
    if (shownAt_ >= n_) { showMs_ = now; s_.printed(255); }           // also for what was not kept
  } else if (end_ == NONE) {
    if (s_.inFlight() != was_) { was_ = s_.inFlight(); moveMs_ = now; }
    if (outAt_ < outN_) {
      if (asked_ || now - t0_ > kGreetMs) {
        const size_t took = s_.send(out_ + outAt_, outN_ - outAt_);
        if (took) { outAt_ += took; moveMs_ = now; }
      }
      if (now - moveMs_ > kStuckMs) finish(LOST);
    } else if (!wru_) {
      if (s_.sendQueueEmpty() && !s_.inFlight()) { n_ = 0; got_[0] = 0; wru_ = s_.sendWru(); at_ = now; if (!wru_) finish(NO_RECEIPT); }
      else if (now - moveMs_ > kStuckMs) finish(LOST);
    } else {
      size_t b = 0;
      while (b < n_ && (got_[b] == '\r' || got_[b] == '\n' || got_[b] == ' ')) b++;
      From f;
      // after a pause of the line, not at the first letters: the name comes after the number
      if (n_ != seen_) { seen_ = n_; heard_ = now; }
      if (n_ > b && now - heard_ > 900) finish(parseWho(got_ + b, n_ - b, f) && f.number == number_ ? DELIVERED : parseWho(got_ + b, n_ - b, f) ? OTHER : DELIVERED);
      else if (now - at_ > kReceiptMs) finish(NO_RECEIPT);
    }
  }
  s_.poll(now);
}
}  // namespace telex
