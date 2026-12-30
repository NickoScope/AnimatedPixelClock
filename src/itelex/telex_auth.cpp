// See telex_auth.h.
// Not a part of a firmware built without the module: only a build with ITELEX_ENABLED has the library these need.
// The tests on a computer (tools/itelex) build them as they are.
#if !defined(ARDUINO) || defined(ITELEX_ENABLED)
#include "telex_auth.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace telex {
namespace {
const uint32_t kPatienceMs = 20000;
const uint8_t kPiece = 0x10, kEnd = 0x11, kHello = 1, kProof = 2;
void hex(const uint8_t *p, size_t n, char *o) { for (size_t i = 0; i < n; i++) sprintf(o + 2 * i, "%02x", p[i]); }
bool unhex(const char *s, size_t n, uint8_t *o, size_t want) {
  if (n != want * 2) return false;
  for (size_t i = 0; i < want; i++) { char b[3] = {s[2 * i], s[2 * i + 1], 0}; char *e; o[i] = (uint8_t)strtoul(b, &e, 16); if (*e) return false; }
  return true;
}
// The value of "key=" in lines of text; nullptr if there is none. The line must begin with the key.
const char *field(const char *t, size_t n, const char *key, size_t &len) {
  const size_t k = strlen(key);
  for (size_t i = 0; i < n;) {
    size_t e = i;
    while (e < n && t[e] != '\n') e++;
    if (e - i > k && !memcmp(t + i, key, k) && t[i + k] == '=') { len = e - i - k - 1; return t + i + k + 1; }
    i = e + 1;
  }
  return nullptr;
}
uint32_t number(const char *t, size_t n, const char *key) {
  size_t l; const char *v = field(t, n, key, l);
  if (!v || !l || l > 9) return 0;
  uint32_t x = 0;
  for (size_t i = 0; i < l; i++) { if (v[i] < '0' || v[i] > '9') return 0; x = x * 10 + (v[i] - '0'); }
  return x;
}
}  // namespace

size_t b64dec(const char *s, size_t n, uint8_t *out, size_t cap) {
  uint32_t acc = 0; int bits = 0; size_t k = 0;
  for (size_t i = 0; i < n; i++) {
    const char c = s[i];
    int v = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1;
    if (c == '=') break;
    if (v < 0) return 0;
    acc = acc << 6 | (uint32_t)v; bits += 6;
    if (bits >= 8) { bits -= 8; if (k >= cap) return 0; out[k++] = (uint8_t)(acc >> bits); }
  }
  return k;
}
uint8_t levelOf(const char *w) { return !strcmp(w, "family") ? L_FAMILY : !strcmp(w, "friends") ? L_FRIENDS : !strcmp(w, "strangers") ? L_STRANGERS : L_NONE; }
const char *levelWord(uint8_t l) { return l == L_FAMILY ? "family" : l == L_FRIENDS ? "friends" : l == L_STRANGERS ? "strangers" : "none"; }

bool certParse(const char *t, size_t n, Who &w, const char *&key, size_t &keyN, size_t &body, const char *&sig, size_t &sigN) {
  if (n < 20 || n > kCertMost || memcmp(t, "NKC1\n", 5)) return false;
  sig = field(t, n, "sig", sigN);
  key = field(t, n, "key", keyN);
  size_t l; const char *name = field(t, n, "name", l), *level = field(t, n, "level", l);
  if (!sig || !key || !name || !level || sig < key) return false;
  body = (size_t)(sig - 4 - t);
  w.serial = number(t, body, "serial"); w.number = number(t, body, "number"); w.from = number(t, body, "from"); w.until = number(t, body, "until");
  name = field(t, body, "name", l);                    // inside what is signed, not after it: a line behind the signature is nobody's word
  if (!name || !w.serial || w.number < 100 || !w.from || !w.until || l >= sizeof w.name) return false;
  memcpy(w.name, name, l); w.name[l] = 0;
  char lv[12] = ""; size_t l2 = 0;
  level = field(t, body, "level", l);
  if (!level || !field(t, body, "key", l2)) return false;
  if (l < sizeof lv) { memcpy(lv, level, l); lv[l] = 0; }
  w.level = levelOf(lv);
  return w.level != L_NONE;
}

void Auth::begin(bool caller, uint32_t dialled, const AuthConf &c, uint32_t now) {
  c_ = c; caller_ = caller; dialled_ = dialled; t0_ = now;
  st_ = WORKING; step_ = KEY_START;
  alert_ = haveHello_ = haveProof_ = busy_ = haveSecret_ = false; why_ = ""; memset(secret_, 0, sizeof secret_);
  outN_ = outAt_ = inN_ = helloN_ = proofN_ = sigN_ = 0;
  memset(&who_, 0, sizeof who_); memset(&mem_, 0, sizeof mem_);
  const char *k, *s; size_t kn, b, sn;
  if (!c.cert || !c.root || !c.crypto || !c.memory || !certParse(c.cert, strlen(c.cert), me_, k, kn, b, s, sn)) return fail("no certificate here");
  c_.crypto->random(nonce_, sizeof nonce_);
}

void Auth::say(uint8_t kind, const uint8_t *p, size_t n) {
  if (n > sizeof out_) return fail("too long");
  memcpy(out_, p, n); outN_ = n; outAt_ = 0; outKind_ = kind;
}

void Auth::hello() {                                   // the certificate, then what belongs to this call
  if (caller_) c_.memory->load(dialled_, mem_); else c_.memory->load(who_.number, mem_);
  char h[33], a[17], b[17], e[65], *t = (char *)out_;       // written where it goes from: not a second copy on the stack
  hex(nonce_, 16, h); hex(mem_.chain, 8, a); hex(mem_.prev, 8, b); hex(eph_, 32, e);
  const int n = snprintf(t, sizeof out_, "%s%snonce=%s\neph=%s\ncounter=%u\nchain=%s\nprev=%s\n", c_.cert, c_.cert[strlen(c_.cert) - 1] == '\n' ? "" : "\n", h, e, (unsigned)c_.counter, mem_.has ? a : "", mem_.has ? b : "");
  if (n <= 0 || (size_t)n >= sizeof out_) return fail("too long");
  outN_ = (size_t)n; outAt_ = 0; outKind_ = kHello;
}

// What a side signs: both random numbers, both keys of this call, both telex numbers, its counter and its memory. mine: ours; else what the peer must have signed.
size_t Auth::words(char *to, size_t cap, bool mine) {
  char own[33], other[33], a[17], b[17], e1[65], e2[65];
  hex(mine ? eph_ : peerEph_, 32, e1); hex(mine ? peerEph_ : eph_, 32, e2);
  hex(mine ? nonce_ : peerNonce_, 16, own); hex(mine ? peerNonce_ : nonce_, 16, other);
  hex(mine ? mem_.chain : peerChain_, 8, a); hex(mine ? mem_.prev : peerPrev_, 8, b);
  return (size_t)snprintf(to, cap, "NKP2\n%s\n%s\n%s\n%s\n%u\n%u\n%u\n%s\n%s\n", own, other, e1, e2, (unsigned)(mine ? me_.number : who_.number), (unsigned)(mine ? who_.number : me_.number),
                          (unsigned)(mine ? c_.counter : peerCounter_), a, b);
}

void Auth::take(uint8_t type, const uint8_t *d, uint8_t n) {
  if (st_ != WORKING) return;
  if (type == kPiece) { if (inN_ + n > sizeof in_) return fail("too long"); memcpy(in_ + inN_, d, n); inN_ += n; return; }
  if (type != kEnd || n != 1) return;
  if (d[0] == kHello && !haveHello_) { memcpy(hello_, in_, inN_); helloN_ = inN_; haveHello_ = true; }
  else if (d[0] == kProof && !haveProof_ && inN_ <= sizeof proof_) { memcpy(proof_, in_, inN_); proofN_ = inN_; haveProof_ = true; }
  inN_ = 0;
}

void Auth::finish() {                                  // both have proved themselves: does the memory fit
  const auto same = [](const uint8_t *a, const uint8_t *b) { return !memcmp(a, b, 8); };
  static const uint8_t none[8] = {0};
  // A new certificate in place of a revoked one begins with a clean page: its memory is not the old one's.
  if (mem_.has && mem_.serial == who_.serial) {
    const bool knows = same(peerChain_, mem_.chain) || same(peerChain_, mem_.prev) || (memcmp(peerPrev_, none, 8) && same(peerPrev_, mem_.chain));
    if (peerCounter_ <= mem_.counter || !knows) alert_ = true;
  }
  if (!alert_) {                                       // a copy must not move the memory on: the true one would be locked out
    uint8_t both[32], h[32];
    memcpy(both, caller_ ? nonce_ : peerNonce_, 16); memcpy(both + 16, caller_ ? peerNonce_ : nonce_, 16);
    c_.crypto->sha256(both, 32, h);
    PeerState s = mem_;
    if (s.has && s.serial == who_.serial) memcpy(s.prev, s.chain, 8); else memset(s.prev, 0, 8);
    s.serial = who_.serial;
    memcpy(s.chain, h, 8); s.counter = peerCounter_; s.has = true;
    c_.memory->save(who_.number, s);
  }
  memcpy(z_, "NKS1", 4);                               // the secret of this call: from the two keys (z_ + 4, by now), tied to the two random numbers
  memcpy(z_ + 36, caller_ ? nonce_ : peerNonce_, 16); memcpy(z_ + 52, caller_ ? peerNonce_ : nonce_, 16);
  c_.crypto->sha256(z_, sizeof z_, secret_); haveSecret_ = true;
  memset(z_, 0, sizeof z_); memset(ephSecret_, 0, sizeof ephSecret_);
  st_ = PROVED; step_ = END;
}

void Auth::poll(itx::Session &s, uint32_t now) {
  if (st_ != WORKING) return;
  if (now - t0_ > kPatienceMs) return fail("no answer in time");
  // what waits to go out, a piece a time, as the line takes them
  while (outAt_ < outN_ && !s.outputPending()) {
    const size_t n = outN_ - outAt_ < itx::Session::kMaxExt ? outN_ - outAt_ : itx::Session::kMaxExt;
    if (!s.sendExt(kPiece, out_ + outAt_, (uint8_t)n)) return;
    outAt_ += n;
  }
  if (outN_ && outAt_ >= outN_) { if (!s.sendExt(kEnd, &outKind_, 1)) return; outN_ = outAt_ = 0; }
  if (outN_) return;
  switch (step_) {
    case KEY_START:
      if (!c_.crypto->done(nullptr, nullptr)) break;      // the work of a call that broke off a moment ago is not over: it writes into these same buffers
      c_.crypto->ephemeralStart(ephSecret_, eph_); step_ = KEY;
      break;
    case KEY: {
      const int r = c_.crypto->done(nullptr, nullptr);
      if (r < 0) return fail("no key for this call");
      if (r) step_ = caller_ ? HELLO_OUT : HELLO_IN;
      break;
    }
    case HELLO_OUT: hello(); step_ = HELLO_IN; break;
    case HELLO_IN: {
      if (!haveHello_) break;
      const char *sig; size_t body, sigN, l;
      if (!certParse(hello_, helloN_, who_, peerKey_, peerKeyN_, body, sig, sigN)) return fail("not a certificate");
      // the certificate ends with its sig line; the words of the call follow
      const char *rest = sig + sigN; const size_t restN = helloN_ - (size_t)(rest - hello_);
      const char *v = field(rest, restN, "nonce", l);
      if (!v || !unhex(v, l, peerNonce_, 16)) return fail("no random number");
      if (!(v = field(rest, restN, "eph", l)) || !unhex(v, l, peerEph_, 32)) return fail("no key for this call");
      peerCounter_ = number(rest, restN, "counter");
      memset(peerChain_, 0, 8); memset(peerPrev_, 0, 8);
      if ((v = field(rest, restN, "chain", l)) && l) unhex(v, l, peerChain_, 8);
      if ((v = field(rest, restN, "prev", l)) && l) unhex(v, l, peerPrev_, 8);
      if (caller_ && who_.number != dialled_) return fail("another number");
      if (who_.number == me_.number) return fail("our own number");
      if (c_.today && (c_.today < who_.from || c_.today > who_.until)) return fail("the certificate is out of date");
      for (int i = 0; i < c_.nRevoked; i++) if (c_.revoked[i] == who_.serial) return fail("the certificate is revoked");
      sigN_ = b64dec(sig, sigN, sig_, sizeof sig_);
      if (!sigN_) return fail("not a certificate");
      c_.crypto->verifyStart(c_.root, strlen(c_.root), (const uint8_t *)hello_, body, sig_, sigN_);
      step_ = CERT;
      break;
    }
    case CERT: {
      const int r = c_.crypto->done(nullptr, nullptr);
      if (r < 0) return fail("the certificate is not the owner's");
      if (!r) break;
      if (!caller_) { hello(); step_ = HELLO_BACK; break; }
      c_.memory->load(who_.number, mem_);
    }  // fall through
    case HELLO_BACK:
      c_.crypto->signStart((const uint8_t *)msg_, words(msg_, sizeof msg_, true));
      step_ = SIGN;
      break;
    case SIGN: {
      size_t n = sizeof sig_;
      const int r = c_.crypto->done(sig_, &n);
      if (r < 0) return fail("our key does not sign");
      if (!r) break;
      say(kProof, sig_, n);
      step_ = PROOF_IN;
      break;
    }
    case PROOF_IN:
      if (!haveProof_) break;
      c_.crypto->verifyStart(peerKey_, peerKeyN_, (const uint8_t *)msg_, words(msg_, sizeof msg_, false), proof_, proofN_);
      step_ = PROOF;
      break;
    case PROOF: {
      const int r = c_.crypto->done(nullptr, nullptr);
      if (r < 0) return fail("it does not hold the key of its certificate");
      if (r) { c_.crypto->agreeStart(ephSecret_, peerEph_, z_ + 4); step_ = AGREE; }
      break;
    }
    case AGREE: {
      const int r = c_.crypto->done(nullptr, nullptr);
      if (r < 0) return fail("no secret for this call");
      if (r) finish();
      break;
    }
    default: break;
  }
}
}  // namespace telex
#endif
