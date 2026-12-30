#pragma once
// ============================================================
// telex_auth.h - who is at the other end, proved: certificates of the owner's own office. No socket, no Arduino
// ============================================================
// NickoScope-Telex docs/SUBSCRIBERS.md. Before the text two stations of ours show each other a certificate, signed by the owner's
// root key (tools/ca/ca.py there), and prove that they hold its key: each signs both random numbers of the call, the two telex
// numbers, its counter of calls and what it remembers of the last call with this number.
//   who calls: HELLO ->            <- HELLO          then both: PROOF
// Each also shows a key made for this one call (X25519) and signs both: what the two then reckon from them is a secret that
// nobody on the line can know, and nothing kept on a panel gives it back later. The voice and the picture are enciphered with it.
// A copy of a panel shows itself by that memory: its counter does not grow, or its chain is one the other has never seen.
// The words travel in packets of the types 0x10 (a piece) and 0x11 (the end, and what it was), which i-Telex keeps free.
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <itx_session.h>

namespace telex {
enum Level : uint8_t { L_NONE = 0, L_STRANGERS, L_FRIENDS, L_FAMILY };
const size_t kCertMost = 1300, kSigMost = 512;
struct Who { uint32_t serial, number, from, until; uint8_t level; char name[40]; };
struct PeerState { bool has; uint32_t counter, serial; uint8_t chain[8], prev[8]; };      // serial: of the certificate it was shown with

// What the board gives. A start begins work that may take a second, elsewhere; done() says how it ended.
struct Crypto {
  virtual void random(uint8_t *to, size_t n) = 0;
  virtual void sha256(const uint8_t *p, size_t n, uint8_t out[32]) = 0;
  virtual void verifyStart(const char *keyB64, size_t keyN, const uint8_t *msg, size_t n, const uint8_t *sig, size_t sigN) = 0;
  virtual void signStart(const uint8_t *msg, size_t n) = 0;                 // with the panel's own key
  virtual int  done(uint8_t *sig, size_t *sigN) = 0;                        // 0 still working, 1 yes, -1 no
  // A key for one call (X25519, RFC 7748): its secret half and the half to show. Then what both sides get the same from
  // our secret half and their shown one. Both end in done(), like the rest; the buffers are the caller's and must stay.
  virtual void ephemeralStart(uint8_t secret[32], uint8_t pub[32]) = 0;
  virtual void agreeStart(const uint8_t secret[32], const uint8_t theirs[32], uint8_t out[32]) = 0;
  virtual ~Crypto() {}
};
struct Memory {                                                             // of the calls with each number
  virtual bool load(uint32_t number, PeerState &s) = 0;
  virtual void save(uint32_t number, const PeerState &s) = 0;
  virtual ~Memory() {}
};
struct AuthConf {
  const char *cert = nullptr, *root = nullptr;      // our certificate; the root's public key, base64
  const uint32_t *revoked = nullptr; int nRevoked = 0;
  uint32_t today = 0, counter = 0;                  // yyyymmdd, 0 unknown; our counter, already raised for this call
  Crypto *crypto = nullptr; Memory *memory = nullptr;
};

size_t b64dec(const char *s, size_t n, uint8_t *out, size_t cap);
// A certificate taken apart. body: so many first bytes are signed. False: it is not one.
bool certParse(const char *text, size_t n, Who &w, const char *&key, size_t &keyN, size_t &body, const char *&sig, size_t &sigN);
uint8_t levelOf(const char *word);
const char *levelWord(uint8_t level);

class Auth {
 public:
  enum St : uint8_t { IDLE, WORKING, PROVED, FAILED };
  void reset() { st_ = IDLE; alert_ = false; why_ = ""; haveSecret_ = false; memset(secret_, 0, sizeof secret_); }      // the secret of a call ends with it;      // in place: this object is 6 KB, and no copy of it may stand on a stack
  void begin(bool caller, uint32_t dialled, const AuthConf &c, uint32_t now);
  void take(uint8_t type, const uint8_t *d, uint8_t n);
  void poll(itx::Session &s, uint32_t now);
  St state() const { return st_; }
  const Who &peer() const { return who_; }          // when PROVED
  bool alert() const { return alert_; }             // PROVED, and yet it may be a copy: its memory does not fit ours
  const char *why() const { return why_; }
  bool secret(uint8_t out[32]) const { if (st_ != PROVED || !haveSecret_) return false; memcpy(out, secret_, 32); return true; }      // of this call only
 private:
  enum Step : uint8_t { KEY_START, KEY, AGREE, HELLO_OUT, HELLO_IN, CERT, HELLO_BACK, SIGN, PROOF_OUT, PROOF_IN, PROOF, END };
  void fail(const char *why) { st_ = FAILED; why_ = why; }
  void say(uint8_t kind, const uint8_t *p, size_t n);
  void hello();
  size_t words(char *to, size_t cap, bool mine);
  void finish();
  AuthConf c_;
  St st_ = IDLE; Step step_ = HELLO_OUT;
  bool caller_ = false, alert_ = false, haveHello_ = false, haveProof_ = false, busy_ = false, haveSecret_ = false;
  const char *why_ = "";
  uint32_t dialled_ = 0, t0_ = 0, peerCounter_ = 0;
  Who who_{}, me_{};
  PeerState mem_{};
  uint8_t nonce_[16], peerNonce_[16], peerChain_[8], peerPrev_[8], eph_[32], ephSecret_[32], peerEph_[32], secret_[32], z_[68];
  const char *peerKey_ = nullptr; size_t peerKeyN_ = 0;
  uint8_t out_[kCertMost + 240]; size_t outN_ = 0, outAt_ = 0; uint8_t outKind_ = 0;
  uint8_t in_[kCertMost + 240]; size_t inN_ = 0;
  char hello_[kCertMost + 240]; size_t helloN_ = 0;
  uint8_t proof_[kSigMost]; size_t proofN_ = 0;
  uint8_t sig_[kSigMost]; size_t sigN_ = 0;
  char msg_[420];
};
}  // namespace telex
