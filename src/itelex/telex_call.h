#pragma once
// ============================================================
// telex_call.h - one telegram over one call, either way. No socket and no Arduino here: tools/itelex/check_itelex.py
// ============================================================
// The order of a call is the telex operators', as the family's other stations keep it (NickoScope-Telex, station.py):
//   who calls: WHO ARE YOU? - the other's number and name; another number: he rings off and sends nothing
//              his own number and name, then the text
//              all of it shown there: WHO ARE YOU? - the same number again is the receipt: DELIVERED
//   who is called: answers the questions; the first line that came, a number and a name, is the sender;
//              shows the text letter by letter and counts back what stands on the screen
// The words on the line are i-Telex (itx_session.h): a teleprinter of that network or a Minitel may be at the other end too.
// A plain text caller, a phone, just types; its first line is taken for a sender only if it is one.
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <itx_session.h>
#include "telex_auth.h"

namespace telex {
const size_t kText = 1200, kName = 40, kOut = kText + kName + 24;               // bytes of a telegram; of a name
const int    kShowPerS = 30;                          // letters a second on the screen
enum End : uint8_t { NONE = 0, DELIVERED, NO_RECEIPT, OTHER, BUSY, LOST, UNPROVED, REFUSED, NO_ANSWER, TALKED, QUIET, NOT_ADMITTED };      // the caller's. OTHER: another number has answered; UNPROVED: one of ours that could not prove it
struct From { uint32_t number; char name[kName]; };
// A talk instead of a telegram: a voice, and a picture if both have one. It is agreed on this line, between two that have proved
// themselves; the sound and the pictures then go between their Sense modules (src/link/call_media.h), at these addresses.
struct Media { uint8_t ip[4]; uint16_t port; uint32_t session; bool video; };
enum Talk : uint8_t { T_NONE = 0, T_INVITING, T_RINGING, T_TALKING, T_OVER };

// "10101 КУХНЯ": a number of 3 to 9 figures, then a name or nothing.
bool parseWho(const char *line, size_t n, From &out);
// What was received, taken apart: the sender's line off, empty lines off both ends. Returns the length of the text in out.
size_t takeApart(const char *all, size_t n, From &from, char *out, size_t cap);
// Capitals, as the line carries them, and what a telegram has no sign for left out. In place; never longer.
size_t tidy(char *s);
// The code of the line, MTK-2, has no sign for the letter Ч: it goes as the figure 4, as it did on paper. A 4 that touches a Russian
// letter is read as Ч. In place; the length does not change by more than one byte a letter, cap is the room.
void readable(char *s, size_t cap);

class Call {
 public:
  typedef size_t (*Write)(void *ctx, const uint8_t *d, size_t n);
  // auth: our certificate and what goes with it, or nullptr: then nobody is asked to prove anything, as with any telex
  // invite: not a telegram but a talk; ours is where our Sense listens (text is not looked at then)
  void start(bool caller, uint32_t number, const char *answerback, const char *text, Write w, void *ctx, uint32_t now, const AuthConf *auth = nullptr, const Media *invite = nullptr);
  Talk talk() const { return talk_; }
  const Media &theirs() const { return theirs_; }
  void answer(bool yes, const Media *ours, bool quiet = false);      // quiet: no, and nobody was asked: it is night there (the caller reads QUIET)           // who is called, while it rings
  uint32_t talkedMs(uint32_t now) const { return talk_ == T_TALKING ? now - talkAt_ : 0; }
  void feed(const uint8_t *d, size_t n, uint32_t now) { s_.feed(d, n, now); }
  void poll(uint32_t now);
  void lineGone() { s_.transportClosed(); }
  void drop() { s_.hangup("drop"); }
  void flush() { s_.flushPending(); }
  bool over() const { return s_.state() == itx::Session::State::Closed; }
  bool unsent() const { return s_.outputPending(); }
  bool caller() const { return caller_; }
  // The owner's table of levels (docs/SUBSCRIBERS.md of the library, 3): family writes and calls everybody; friends and strangers
  // only those who have them in their book. The called asks once, when the caller has proved itself, and may turn it away:
  // the caller then ends with NOT_ADMITTED and does not try again.
  bool newlyProved() { if (caller_ || judged_ || auth_.state() != Auth::PROVED) return false; judged_ = true; return true; }
  void turnAway() { if (!caller_ && auth_.state() == Auth::PROVED) sayNo_ = true; }
  bool turnedAway() const { return away_; }
  // The words of a talk on the line (invite, answer, "not in my book") carry eight bytes reckoned from the secret of this call:
  // one who can put packets into the line between two that have proved themselves cannot forge them.
  bool seal8(uint8_t type, const uint8_t *d, uint8_t n, uint8_t out[8]);      // false: no secret, nothing to mark with
  bool typing() const { return s_.ascii(); }
  End  end() const { return end_; }                   // the caller's result, when over()
  bool whole() const { return whole_; }               // the called: he rang off himself
  const char *got() const { return got_; }            // the called: all that came; the caller: the other's answerback
  size_t gotN() const { return n_; }
  size_t shown() const { return shownAt_; }           // bytes of got() that stand on the screen
  const Who *proved() const { return auth_.state() == Auth::PROVED ? &auth_.peer() : nullptr; }      // who it is, by its certificate
  // The key of this talk's sound and pictures (src/link/call_media.h, seal): from the secret of the call. Never shown, never kept.
  bool mediaKey(uint8_t out[32]) { uint8_t m[36]; memcpy(m, "NKM1", 4); if (!conf_.crypto || !auth_.secret(m + 4)) return false; conf_.crypto->sha256(m, sizeof m, out); memset(m, 0, sizeof m); return true; }
  bool alert() const { return auth_.state() == Auth::PROVED && auth_.alert(); }                        // and yet maybe a copy
  const char *unproved() const { return auth_.state() == Auth::FAILED ? auth_.why() : ""; }
  int inFlight() const { return s_.inFlight(); }
  size_t left() const { return outN_ - outAt_; }
  uint8_t percent() const;                            // the caller: how much is out
 private:
  static size_t tWrite(void *c, const uint8_t *d, size_t n) { Call *t = (Call *)c; return t->w_(t->ctx_, d, n); }
  static void tOpen(void *c, bool) { ((Call *)c)->open_ = true; }
  static void tExt(void *c, uint8_t type, const uint8_t *d, uint8_t n) { ((Call *)c)->ext(type, d, n); }
  void ext(uint8_t type, const uint8_t *d, uint8_t n);
  void talking(uint32_t now);
  static void tChar(void *c, uint32_t cp);
  static void tEnd(void *c, const char *why);
  void finish(End e);
  itx::Session s_;
  Write w_ = nullptr; void *ctx_ = nullptr;
  char back_[kName + 12];
  enum Phase : uint8_t { OPENING, PROVING, ASKING, ASKED, SENDING, SIGNING, INVITE };
  Talk talk_ = T_NONE; Media ours_{}, theirs_{}; bool invite_ = false, sayInvite_ = false, sayAnswer_ = false, yes_ = false, quiet_ = false, judged_ = false, sayNo_ = false, away_ = false, rang_ = false, newTalk_ = false, haveEarly_ = false; uint8_t early_[19]; uint32_t talkAt_ = 0, aliveMs_ = 0;
  bool ours() const { return haveAuth_ && !strncmp(s_.peerId(), "nk02", 4); }
  Auth auth_; AuthConf conf_; bool haveAuth_ = false, authOn_ = false;
  int answer(uint32_t now);
  char out_[kOut]; size_t outN_ = 0, outAt_ = 0;
  char got_[kText + kName + 16]; size_t n_ = 0, shownAt_ = 0;
  uint32_t number_ = 0, t0_ = 0, at_ = 0, showMs_ = 0, moveMs_ = 0;
  uint8_t was_ = 0;
  size_t seen_ = 0; uint32_t heard_ = 0;
  bool caller_ = false, open_ = false, whole_ = false;
  uint8_t phase_ = OPENING;
  End end_ = NONE;
};
}  // namespace telex
