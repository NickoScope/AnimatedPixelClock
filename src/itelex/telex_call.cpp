// See telex_call.h.
#include "telex_call.h"
#include <stdio.h>

namespace telex {
namespace {
const uint32_t kVersionMs = 4000;      // so long the caller waits for the other's Version
const uint32_t kPauseMs = 1200;        // an answerback is over when the line has been still for so long
const uint32_t kReceiptMs = 10000;     // so long for the answer to WHO ARE YOU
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

void Call::start(bool caller, uint32_t number, const char *answerback, const char *text, Write w, void *ctx, uint32_t now, const AuthConf *auth) {
  haveAuth_ = auth && auth->cert && auth->root; authOn_ = false; auth_ = Auth();
  if (haveAuth_) conf_ = *auth;
  w_ = w; ctx_ = ctx; caller_ = caller; number_ = number;
  open_ = whole_ = false; end_ = NONE; phase_ = OPENING;
  n_ = shownAt_ = outAt_ = 0; got_[0] = 0; was_ = 0; seen_ = 0; heard_ = now;
  t0_ = at_ = showMs_ = moveMs_ = now;
  snprintf(back_, sizeof back_, "%s", answerback ? answerback : "");
  outN_ = caller ? (size_t)snprintf(out_, sizeof out_, "\r\n%s\r\n%s\r\n", back_, text ? text : "") : 0;
  if (outN_ >= sizeof out_) outN_ = sizeof out_ - 1;
  itx::SessionConfig c;
  c.answerback = back_;
  c.swId = haveAuth_ ? "nk02" : "nk01";             // nk02: it can prove who it is
  c.asciiIdleTimeoutMs = kTypingMs;
  itx::SessionHandlers h;
  h.ctx = this; h.write = tWrite; h.onConnected = tOpen; h.onChar = tChar; h.onEnd = tEnd; h.onExt = tExt;
  s_.begin(caller ? itx::Session::Role::Caller : itx::Session::Role::Called, false, "", c, h, now);
  s_.setAutoPrinted(caller);
}

void Call::tChar(void *c, uint32_t cp) {
  Call *t = (Call *)c;
  if (t->caller_ && t->phase_ != ASKED && t->phase_ != SIGNING) return;       // only the answers to our two questions
  if (cp == 8 || cp == 0x7F) return;
  char u[4];
  const size_t m = itx::utf8Put(cp == 7 ? 0x20 : cp, u);
  if (t->n_ + m >= sizeof t->got_) return;            // fuller than a telegram may be: the rest is not kept
  memcpy(t->got_ + t->n_, u, m); t->n_ += m; t->got_[t->n_] = 0;
}

void Call::tEnd(void *c, const char *why) {
  Call *t = (Call *)c;
  t->whole_ = !strcmp(why, "end");
  if (t->caller_ && t->end_ == NONE) t->end_ = !strcmp(why, "rejected") ? BUSY : t->phase_ == SIGNING ? NO_RECEIPT : LOST;
  t->shownAt_ = t->n_;
}

void Call::finish(End e) { end_ = e; s_.hangup("done"); }

uint8_t Call::percent() const {
  if (!outN_) return 0;
  const size_t left = outN_ - outAt_ + s_.inFlight();
  return (uint8_t)(left >= outN_ ? 0 : (outN_ - left) * 100 / outN_);
}

// What came after a question: 0 nothing yet or still coming; 1 the number asked for, or no number at all; 2 another number.
int Call::answer(uint32_t now) {
  if (n_ != seen_) { seen_ = n_; heard_ = now; }
  size_t b = 0;
  while (b < n_ && (got_[b] == '\r' || got_[b] == '\n' || got_[b] == ' ')) b++;
  if (n_ <= b || now - heard_ < kPauseMs) return 0;   // an answerback ends with a pause of the line
  From f;
  return parseWho(got_ + b, n_ - b, f) && f.number != number_ ? 2 : 1;
}

void Call::poll(uint32_t now) {
  if (over()) return;
  if (authOn_) auth_.poll(s_, now);
  if (!caller_) {
    if (!authOn_ && open_ && !s_.ascii() && ours()) { auth_.begin(false, 0, conf_, now); authOn_ = true; }
    // the screen's pace; what stands there is what the caller hears of
    while (shownAt_ < n_ && now - showMs_ >= 1000 / kShowPerS) {
      showMs_ += 1000 / kShowPerS;
      do shownAt_++; while (shownAt_ < n_ && (got_[shownAt_] & 0xC0) == 0x80);
      s_.printed(1);
    }
    if (shownAt_ >= n_) { showMs_ = now; s_.printed(255); }           // also for what was not kept
  } else if (end_ == NONE) {
    if (s_.inFlight() != was_) { was_ = s_.inFlight(); moveMs_ = now; }
    const bool drained = s_.sendQueueEmpty() && !s_.inFlight();
    switch (phase_) {
      case OPENING:                                   // one of ours that can prove it says so in its Version, at once
        if (!open_) { if (now - t0_ > kStuckMs) finish(LOST); break; }
        if (haveAuth_ && !s_.peerId()[0] && now - t0_ < kVersionMs) break;
        if (ours()) { auth_.begin(true, number_, conf_, now); authOn_ = true; phase_ = PROVING; }
        else phase_ = ASKING;
        break;
      case PROVING:
        if (auth_.state() == Auth::PROVED) phase_ = ASKING;
        else if (auth_.state() == Auth::FAILED) finish(!strcmp(auth_.why(), "another number") ? OTHER : UNPROVED);
        break;
      case ASKING:                                    // who is there?
        if (s_.sendWru()) { phase_ = ASKED; at_ = heard_ = now; n_ = seen_ = 0; got_[0] = 0; }
        else if (now - t0_ > kStuckMs) finish(LOST);
        break;
      case ASKED: {
        const int a = answer(now);
        if (a == 2) finish(OTHER);                    // the operator's rule: not to the wrong machine
        else if (a == 1 || now - at_ > kReceiptMs) phase_ = SENDING;      // silent: it may still take the text, unsigned
        break;
      }
      case SENDING:
        if (outAt_ < outN_) {
          const size_t took = s_.send(out_ + outAt_, outN_ - outAt_);
          if (took) { outAt_ += took; moveMs_ = now; }
        } else if (drained) {                         // all of it stands there: sign, please
          n_ = seen_ = 0; got_[0] = 0; at_ = heard_ = now;
          if (s_.sendWru()) phase_ = SIGNING; else finish(NO_RECEIPT);
        }
        if (phase_ == SENDING && now - moveMs_ > kStuckMs) finish(LOST);
        break;
      case SIGNING: {
        const int a = answer(now);
        if (a) finish(a == 1 ? DELIVERED : OTHER);
        else if (now - at_ > kReceiptMs) finish(NO_RECEIPT);
        break;
      }
    }
  }
  s_.poll(now);
}
}  // namespace telex
