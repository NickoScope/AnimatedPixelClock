// Certificates between two stations in memory, with OpenSSL standing in for the chip. check_itelex.py makes the keys and runs it.
#include <time.h>
#include "telex_call.h"
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/rand.h>
#include <openssl/sha.h>
#include <openssl/x509.h>
#include <map>
#include <stdio.h>
#include <string>
using namespace telex;
static int bad = 0, all = 0;
#define CHECK(c) do { all++; if (!(c)) { bad++; printf("FAIL %d: %s\n", __LINE__, #c); } } while (0)
static std::string dir;
static std::string file(const std::string &n) { std::string s; FILE *f = fopen((dir + "/" + n).c_str(), "rb"); if (!f) { printf("no %s\n", n.c_str()); exit(2); } char b[4096]; size_t k; while ((k = fread(b, 1, sizeof b, f))) s.append(b, k); fclose(f); while (!s.empty() && s.back() == '\n' && n.find(".nkc") == std::string::npos) s.pop_back(); return s; }
struct Ssl : Crypto {
  EVP_PKEY *key = nullptr; int r = -1; uint8_t sig[512]; size_t n = 0;
  explicit Ssl(const std::string &pem) { FILE *f = fopen((dir + "/" + pem).c_str(), "r"); key = PEM_read_PrivateKey(f, nullptr, nullptr, nullptr); fclose(f); }
  void random(uint8_t *to, size_t k) override { RAND_bytes(to, (int)k); }
  void sha256(const uint8_t *p, size_t k, uint8_t out[32]) override { SHA256(p, k, out); }
  void verifyStart(const char *b64, size_t bn, const uint8_t *msg, size_t k, const uint8_t *s, size_t sn) override {
    uint8_t der[800]; const size_t dn = b64dec(b64, bn, der, sizeof der); const uint8_t *p = der;
    EVP_PKEY *pub = dn ? d2i_PUBKEY(nullptr, &p, (long)dn) : nullptr; EVP_MD_CTX *c = EVP_MD_CTX_new();
    r = pub && EVP_DigestVerifyInit(c, nullptr, EVP_sha256(), nullptr, pub) == 1 && EVP_DigestVerify(c, s, sn, msg, k) == 1 ? 1 : -1;
    EVP_MD_CTX_free(c); EVP_PKEY_free(pub);
  }
  void signStart(const uint8_t *msg, size_t k) override {
    EVP_MD_CTX *c = EVP_MD_CTX_new(); n = sizeof sig;
    r = EVP_DigestSignInit(c, nullptr, EVP_sha256(), nullptr, key) == 1 && EVP_DigestSign(c, sig, &n, msg, k) == 1 ? 1 : -1;
    EVP_MD_CTX_free(c);
  }
  int done(uint8_t *s, size_t *sn) override { if (r == 1 && s) { memcpy(s, sig, n); *sn = n; } return r; }
  void ephemeralStart(uint8_t secret[32], uint8_t pub[32]) override {
    EVP_PKEY *e = EVP_PKEY_Q_keygen(nullptr, nullptr, "X25519"); size_t k = 32, m = 32;
    r = e && EVP_PKEY_get_raw_private_key(e, secret, &k) == 1 && EVP_PKEY_get_raw_public_key(e, pub, &m) == 1 ? 1 : -1; EVP_PKEY_free(e);
  }
  void agreeStart(const uint8_t secret[32], const uint8_t theirs[32], uint8_t out[32]) override {
    EVP_PKEY *e = EVP_PKEY_new_raw_private_key(EVP_PKEY_X25519, nullptr, secret, 32), *p = EVP_PKEY_new_raw_public_key(EVP_PKEY_X25519, nullptr, theirs, 32);
    EVP_PKEY_CTX *c = EVP_PKEY_CTX_new(e, nullptr); size_t k = 32;
    r = e && p && c && EVP_PKEY_derive_init(c) == 1 && EVP_PKEY_derive_set_peer(c, p) == 1 && EVP_PKEY_derive(c, out, &k) == 1 ? 1 : -1;
    EVP_PKEY_CTX_free(c); EVP_PKEY_free(p); EVP_PKEY_free(e);
  }
};
struct Mem : Memory { std::map<uint32_t, PeerState> m; bool load(uint32_t n, PeerState &s) override { if (!m.count(n)) { s = PeerState(); return false; } s = m[n]; return true; } void save(uint32_t n, const PeerState &s) override { m[n] = s; } };
// The papers of this test are issued today by ca.py: a date written here went out of use on 2 January 2027.
static uint32_t date() { const time_t t = time(nullptr); tm d; localtime_r(&t, &d); return (uint32_t)((d.tm_year + 1900) * 10000 + (d.tm_mon + 1) * 100 + d.tm_mday); }
struct Side { std::string cert, root; Ssl ssl; Mem mem; uint32_t counter = 0, revoked[2] = {0, 0}; int nRev = 0; uint32_t today = date();
  Side(const char *who, const std::string &r) : cert(file(std::string(who) + ".nkc")), root(r), ssl(std::string(who) + ".key") {}
  AuthConf conf() { AuthConf c; c.cert = cert.c_str(); c.root = root.c_str(); c.crypto = &ssl; c.memory = &mem; c.counter = ++counter; c.today = today; c.revoked = revoked; c.nRevoked = nRev; return c; } };
struct Pipe { std::string q; };
static size_t put(void *c, const uint8_t *d, size_t n) { ((Pipe *)c)->q.append((const char *)d, n); return n; }
struct Result { End end; bool aProved, bProved, bAlert, aAlert; uint8_t levelOfA; std::string why, text; };
static bool g_turnAway = false;      // the called has not this caller in its book
static Result call(Side &a, Side *b, uint32_t dialled, bool bAuth = true, bool aAuth = true, const char *from = "10101 КУХНЯ") {
  char back[24]; snprintf(back, sizeof back, "%u АБОНЕНТ", (unsigned)dialled);
  Call *x = new Call, *y = new Call; Pipe ab, ba; uint32_t now = 1000;
  AuthConf ca = a.conf(), cb = b ? b->conf() : AuthConf();
  x->start(true, dialled, from, "ПРИВЕТ", put, &ab, now, aAuth ? &ca : nullptr); y->start(false, 0, back, nullptr, put, &ba, now, b && bAuth ? &cb : nullptr);
  for (int i = 0; i < 20000 && !(x->over() && y->over()); i++) {
    now += 10;
    std::string t = ab.q.substr(0, 40); ab.q.erase(0, t.size()); if (t.size()) y->feed((const uint8_t *)t.data(), t.size(), now);
    t = ba.q.substr(0, 40); ba.q.erase(0, t.size()); if (t.size()) x->feed((const uint8_t *)t.data(), t.size(), now);
    x->poll(now); y->poll(now);
    if (y->newlyProved() && g_turnAway) y->turnAway();
  }
  From f; char o[kText]; takeApart(y->got(), y->gotN(), f, o, sizeof o);
  Result r = {x->end(), x->proved() != nullptr, y->proved() != nullptr, y->alert(), x->alert(), (uint8_t)(y->proved() ? y->proved()->level : 0), x->unproved(), o};
  delete x; delete y; return r;
}
int main(int, char **argv) {
  dir = argv[1];
  const std::string root = file("root.pub"), wrong = file("other.pub");
  { Side a("a", root), b("b", root);
    Result r = call(a, &b, 10201); CHECK(r.end == DELIVERED && r.aProved && r.bProved && !r.bAlert && !r.aAlert); CHECK(r.levelOfA == L_FAMILY); CHECK(r.text == "ПРИВЕТ");
    r = call(a, &b, 10201); CHECK(r.end == DELIVERED && r.bProved && !r.bAlert && !r.aAlert);                 // again: the memory fits
    r = call(b, &a, 10101, true, true, "10201 СЫН"); CHECK(r.end == DELIVERED && r.bProved && !r.bAlert && !r.aAlert);                 // and the other way
    // a copy of A, made now: the same certificate, key, memory and counter
    Side copy("a", root); copy.mem = a.mem; copy.counter = a.counter;
    r = call(a, &b, 10201); CHECK(r.bProved && !r.bAlert);                                                    // the true one goes on
    r = call(copy, &b, 10201); CHECK(r.bProved && r.bAlert);                                                  // the copy shows itself to B
    r = call(a, &b, 10201); CHECK(r.bProved && !r.bAlert);                                                    // and has not locked the true one out
    // the copy calls first, the true one after it
    Side a2("a", root), b2("b", root), copy2("a", root); call(a2, &b2, 10201); copy2.mem = a2.mem; copy2.counter = a2.counter;
    r = call(copy2, &b2, 10201); CHECK(r.bProved && !r.bAlert);                                               // nobody can tell yet
    r = call(a2, &b2, 10201); CHECK(r.bProved && r.bAlert);                                                   // now there are two
    // the cure: the old certificate is revoked, the panel gets a new one, with a new key. No alarm, and the copy is out
    Side b3("b", root), a3("a", root), copy3("b", root); call(b3, &a3, 10101, true, true, "10201 СЫН"); copy3.mem = b3.mem; copy3.counter = b3.counter; call(b3, &a3, 10101, true, true, "10201 СЫН");
    r = call(copy3, &a3, 10101, true, true, "10201 СЫН"); CHECK(r.bAlert);
    Side renewed("b2", root); renewed.mem = b3.mem; renewed.counter = b3.counter; a3.revoked[0] = 2; a3.nRev = 1;
    r = call(renewed, &a3, 10101, true, true, "10201 СЫН"); CHECK(r.end == DELIVERED && r.bProved && !r.bAlert && !r.aAlert);
    r = call(copy3, &a3, 10101, true, true, "10201 СЫН"); CHECK(r.end == UNPROVED && !r.bProved);
    // a panel wiped clean, or a key taken out of the chip: no memory of a number that remembers it
    Side fresh("a", root); fresh.counter = 100; r = call(fresh, &b, 10201); CHECK(r.bProved && r.bAlert); }
  { Side a("a", root), f("forged", root); Result r = call(a, &f, 10201); CHECK(r.end == UNPROVED && !r.aProved); CHECK(r.text.empty()); }       // signed by another root: nothing is sent to it
  { Side a("a", root), t("thief", root); Result r = call(a, &t, 10201); CHECK(r.end == UNPROVED && r.text.empty()); if (r.end != UNPROVED) printf("[%s]\n", r.why.c_str()); }    // B's certificate without B's key
  { Side a("a", root), s("s", root); Result r = call(a, &s, 10201); CHECK(r.end == OTHER && r.text.empty()); }                                   // the certificate says another number
  { Side a("a", root), b("b", root); a.revoked[0] = 2; a.nRev = 1; Result r = call(a, &b, 10201); CHECK(r.end == UNPROVED); }                    // B's serial is revoked
  { Side a("a", root), b("b", root); a.today = date() + 20000; Result r = call(a, &b, 10201); CHECK(r.end == UNPROVED); }                              // out of date
  { Side a("a", root), b("b", wrong); Result r = call(a, &b, 10201); CHECK(r.end == UNPROVED && !r.bProved && r.text.empty()); }                                           // B trusts another root: neither proves itself to the other, nothing is sent
  { Side s("s", root), b("b", root); Result r = call(s, &b, 10201); CHECK(r.end == DELIVERED && r.levelOfA == L_STRANGERS); }                    // a stranger's level is said
  { Side a("a", root), b("b", root); Result r = call(a, &b, 10201, false); CHECK(r.end == DELIVERED && !r.aProved && !r.bProved && r.text == "ПРИВЕТ"); }      // an old station of ours: as before
  { Side a("a", root), b("b", root); Result r = call(a, &b, 10201, true, false); CHECK(r.end == DELIVERED && !r.bProved && r.text == "ПРИВЕТ"); }
  // ---- the table of levels: one who is not in the called's book is turned away, told so, and nothing of it is kept
  { Side s("s", root), b("b", root); g_turnAway = true; Result r = call(s, &b, 10201); g_turnAway = false;
    CHECK(r.end == NOT_ADMITTED && r.aProved && r.bProved); CHECK(r.text.empty());
    r = call(s, &b, 10201); CHECK(r.end == DELIVERED && r.text == "ПРИВЕТ"); }                                  // put into the book, it is read
  // ---- what is not a certificate must not bring the panel down: lines after the signature are nobody's word
  { Who w; const char *key, *sig; size_t kn, body, sn;
    const char *bad1 = "NKC1\nserial=1\nnumber=10201\nfrom=20260101\nuntil=20300101\nkey=QUJD\nsig=QUJD\nname=X\nlevel=family\n";
    const char *bad2 = "NKC1\nserial=1\nnumber=10201\nname=X\nfrom=20260101\nuntil=20300101\nkey=QUJD\nsig=QUJD\nlevel=family\n";
    CHECK(!certParse(bad1, strlen(bad1), w, key, kn, body, sig, sn)); CHECK(!certParse(bad2, strlen(bad2), w, key, kn, body, sig, sn)); }
  // ---- a subscriber whose key is P-256 (a telephone's Secure Enclave), its certificate signed by the same root
  { Side a("a", root), e("e", root);
    Result r = call(a, &e, 10601); CHECK(r.end == DELIVERED && r.aProved && r.bProved && !r.aAlert && !r.bAlert && r.text == "ПРИВЕТ");
    r = call(e, &a, 10101, true, true, "10601 ТЕЛЕФОН"); CHECK(r.end == DELIVERED && r.aProved && r.bProved && r.levelOfA == L_FAMILY);
    r = call(a, &e, 10601); CHECK(r.bProved && !r.bAlert && !r.aAlert); }                                          // and the memory of calls fits
  // ---- a talk: invite, ring, answer, the end
  for (int scene = 0; scene < 7; scene++) {
    Side a(scene == 3 ? "s" : "a", root), b("b", root); Call *x = new Call, *y = new Call; Pipe ab, ba; uint32_t now = 1000;
    AuthConf ca = a.conf(), cb = b.conf(); const Media mine = {{10, 0, 0, 1}, 4000, 0xABCD1234, true}, his = {{10, 0, 0, 2}, 4002, 0, false};
    x->start(true, 10201, scene == 3 ? "10901 ГОСТЬ" : "10101 КУХНЯ", nullptr, put, &ab, now, scene == 4 ? nullptr : &ca, &mine); y->start(false, 0, "10201 СЫН", nullptr, put, &ba, now, &cb);
    bool rang = false, bothTalked = false; uint32_t rangAt = 0;
    for (int i = 0; i < 9000 && !(x->over() && y->over()); i++) {
      now += 10;
      std::string t = ab.q.substr(0, 40); ab.q.erase(0, t.size()); if (t.size()) y->feed((const uint8_t *)t.data(), t.size(), now);
      t = ba.q.substr(0, 40); ba.q.erase(0, t.size()); if (t.size()) x->feed((const uint8_t *)t.data(), t.size(), now);
      x->poll(now); y->poll(now);
      if (y->talk() == T_RINGING && !rang) { rang = true; rangAt = now; CHECK(y->theirs().video && y->theirs().port == 4000 && y->theirs().session == 0xABCD1234 && y->theirs().ip[3] == 1); }
      if (rang && now - rangAt == 3000 && scene == 0) y->answer(true, &his);
      if (rang && now - rangAt == (scene == 1 ? 3000u : 0u) && (scene == 1 || scene >= 5)) y->answer(false, nullptr, scene == 6);      // scene 5: refused in the same moment
      if (x->talk() == T_TALKING && y->talk() == T_TALKING && !bothTalked) { bothTalked = true; CHECK(x->theirs().port == 4002 && x->theirs().ip[3] == 2 && x->theirs().session == 0xABCD1234); 
        uint8_t k1[32], k2[32]; static uint8_t before[32];                      // one key on both sides, another one for every call
        CHECK(x->mediaKey(k1) && y->mediaKey(k2) && !memcmp(k1, k2, 32)); CHECK(memcmp(k1, before, 32)); memcpy(before, k1, 32); }
      if (bothTalked && x->talkedMs(now) == 20000) x->drop();                   // twenty seconds of talk, with signs of life, then A rings off
    }
    if (scene == 0) { CHECK(rang && bothTalked && x->end() == TALKED && y->talk() == T_OVER && x->talk() == T_OVER); CHECK(y->gotN() == 0); }
    if (scene == 1 || scene == 5) { CHECK(rang && !bothTalked && x->end() == REFUSED); }
    if (scene == 2) { CHECK(rang && !bothTalked && (x->end() == REFUSED || x->end() == NO_ANSWER) && now - rangAt >= 40000 && now - rangAt < 47000); }      // nobody came: it stops ringing by itself
    if (scene == 6) { CHECK(rang && !bothTalked && x->end() == QUIET); }      // it is night there: said so, not as a refusal
    if (scene == 3) { CHECK(!rang && x->end() == REFUSED); }                    // a stranger may write, not call
    if (scene == 4) { CHECK(!rang && x->end() == UNPROVED); }                   // one without papers cannot call at all
    delete x; delete y;
  }
  printf("itelex auth: %d of %d\n", all - bad, all); return bad != 0;
}
