// See telex_crypto.h.
#include "telex_crypto.h"
#if defined(ITELEX_ENABLED)
#include <Arduino.h>
#include <atomic>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <mbedtls/base64.h>
#include <mbedtls/ecdh.h>
#include <mbedtls/ecp.h>
#include <mbedtls/gcm.h>
#include <mbedtls/pk.h>
#include <mbedtls/sha256.h>
#include "../debug/dbg_log.h"

namespace {
const char *s_pem = nullptr;
int rng(void *, unsigned char *b, size_t n) { esp_fill_random(b, n); return 0; }
void sha(const uint8_t *p, size_t n, uint8_t out[32]) { mbedtls_sha256_ret(p, n, out, 0); }
bool verify(const char *b64, size_t bn, const uint8_t *msg, size_t n, const uint8_t *sig, size_t sigN) {
  uint8_t *der = (uint8_t *)heap_caps_malloc(900, MALLOC_CAP_SPIRAM), h[32];
  if (!der) return false;
  const size_t dn = telex::b64dec(b64, bn, der, 900);
  mbedtls_pk_context pk;
  mbedtls_pk_init(&pk);
  sha(msg, n, h);
  const bool ok = dn && !mbedtls_pk_parse_public_key(&pk, der, dn) && !mbedtls_pk_verify(&pk, MBEDTLS_MD_SHA256, h, 32, sig, sigN);
  mbedtls_pk_free(&pk);
  heap_caps_free(der);
  return ok;
}
// A key for one call: X25519 (RFC 7748). The numbers travel low byte first.
bool x25519(const uint8_t *scalar, const uint8_t *theirs, uint8_t out[32]) {      // theirs null: the public half of scalar
  mbedtls_ecp_group g; mbedtls_ecp_point q, r; mbedtls_mpi d, z;
  mbedtls_ecp_group_init(&g); mbedtls_ecp_point_init(&q); mbedtls_ecp_point_init(&r); mbedtls_mpi_init(&d); mbedtls_mpi_init(&z);
  bool ok = !mbedtls_ecp_group_load(&g, MBEDTLS_ECP_DP_CURVE25519) && !mbedtls_mpi_read_binary_le(&d, scalar, 32);
  if (ok && !theirs) ok = !mbedtls_ecp_mul(&g, &r, &d, &g.G, rng, nullptr) && !mbedtls_mpi_write_binary_le(&r.X, out, 32);
  else if (ok) {
    uint8_t u[32]; memcpy(u, theirs, 32); u[31] &= 0x7f;                          // the top bit is not part of the number
    ok = !mbedtls_mpi_read_binary_le(&q.X, u, 32) && !mbedtls_mpi_lset(&q.Z, 1) && !mbedtls_ecdh_compute_shared(&g, &z, &q, &d, rng, nullptr) && !mbedtls_mpi_write_binary_le(&z, out, 32);
  }
  mbedtls_ecp_group_free(&g); mbedtls_ecp_point_free(&q); mbedtls_ecp_point_free(&r); mbedtls_mpi_free(&d); mbedtls_mpi_free(&z);
  return ok;
}
void hexTo(const char *h, uint8_t *o) { for (int i = 0; i < 32; i++) { char b[3] = {h[2 * i], h[2 * i + 1], 0}; o[i] = (uint8_t)strtoul(b, nullptr, 16); } }
bool asRfc7748() {                                   // section 6.1 of it: Alice's and Bob's keys and what they share
  uint8_t a[32], A[32], B[32], K[32], got[32];
  hexTo("77076d0a7318a57d3c16c17251b26645df4c2f87ebc0992ab177fba51db92c2a", a); hexTo("8520f0098930a754748b7ddcb43ef75a0dbf3a0d26381af4eba4a98eaa9b4e6a", A);
  hexTo("de9edb7d7b7dc1b4d35b61c2ece435373f8343c85b78674dadfc7e146f882b4f", B); hexTo("4a5d9d5ba4ce2de1728e3bf480350f25e07e21c947d19e3376f09b3c1e161742", K);
  a[0] &= 248; a[31] &= 127; a[31] |= 64;
  return x25519(a, nullptr, got) && !memcmp(got, A, 32) && x25519(a, B, got) && !memcmp(got, K, 32);
}
struct Job {
  std::atomic<int> state{1};                         // 0 working, 1 yes, -1 no; nothing asked yet reads as done
  bool sign = false;
  uint8_t kind = 0;                                  // 0 verify, 1 sign, 2 a key for a call, 3 the secret of a call
  uint8_t *a = nullptr, *o = nullptr; const uint8_t *b = nullptr;
  const char *key = nullptr; size_t keyN = 0;
  const uint8_t *msg = nullptr, *sig = nullptr; size_t n = 0, sigN = 0;
  uint8_t out[telex::kSigMost]; size_t outN = 0;
} J;
void work(void *) {
  const uint32_t t0 = millis();
  bool ok = false;
  static const uint8_t none[32] = {0};
  if (J.kind == 2) {
    static int8_t right = 0;                         // once after a start: does this board reckon as the standard says
    if (!right) { right = asRfc7748() ? 1 : -1; dbgLogf("[telex] X25519 as RFC 7748 says: %s\n", right > 0 ? "yes" : "NO"); }
    esp_fill_random(J.a, 32); J.a[0] &= 248; J.a[31] &= 127; J.a[31] |= 64;
    ok = right > 0 && x25519(J.a, nullptr, J.o);
  } else if (J.kind == 3) ok = x25519(J.a, J.b, J.o) && memcmp(J.o, none, 32);      // all zeros: a key chosen to give everybody the same secret
  else if (!J.sign) ok = verify(J.key, J.keyN, J.msg, J.n, J.sig, J.sigN);
  else if (s_pem) {
    mbedtls_pk_context pk;
    mbedtls_pk_init(&pk);
    uint8_t h[32];
    sha(J.msg, J.n, h);
    J.outN = 0;
    ok = !mbedtls_pk_parse_key(&pk, (const uint8_t *)s_pem, strlen(s_pem) + 1, nullptr, 0) && !mbedtls_pk_sign(&pk, MBEDTLS_MD_SHA256, h, 32, J.out, &J.outN, rng, nullptr);
    mbedtls_pk_free(&pk);
  }
  dbgLogf("[telex] %s: %s, %u ms, stack left %u\n", J.kind == 2 ? "a key for this call" : J.kind == 3 ? "the secret of this call" : J.sign ? "signed" : "checked", ok ? "yes" : "no", (unsigned)(millis() - t0), (unsigned)uxTaskGetStackHighWaterMark(nullptr));
  J.state = ok ? 1 : -1;
  vTaskDelete(nullptr);
}
// A task for each piece of work, 3 KB of the chip's own memory while it lasts (5 KB for a P-256 key). The stack of the one before is given back
// a moment after it ends, and until then there may be no room for the next: then the work waits, three seconds at the most.
bool s_waits = false; uint32_t s_waitMs = 0;
// The stack by the work, for the chip's own memory is scarce and must be had in one piece: RSA used 1.9 KB and the key of a
// call 2 KB (measured on twins, 30 December 2026), a P-256 key 3.5 KB. A family of RSA keys never asks for the large one.
bool ec() {
  if (J.kind >= 2) return false;
  if (J.sign) return s_pem && strstr(s_pem, "EC PRIVATE KEY");
  return J.keyN < 200;                               // a P-256 public key is 124 letters of base64, an RSA-2048 one 392
}
bool spawn() { return xTaskCreate(work, "telexsig", ec() ? 5120 : 3072, nullptr, 1, nullptr) == pdPASS; }
void start() {
  J.state = 0;
  s_waits = !spawn();
  if (s_waits) s_waitMs = millis();
}
void again() {                                       // from done(): the loop's task, as start() is
  if (!s_waits) return;
  if (spawn()) { s_waits = false; dbgLogf("[telex] the signing task waited %u ms for memory\n", (unsigned)(millis() - s_waitMs)); }
  else if (millis() - s_waitMs > 3000) { s_waits = false; dbgLogf("[telex] no memory for the signing task\n"); J.state = -1; }
}
struct Chip : telex::Crypto {
  void ephemeralStart(uint8_t secret[32], uint8_t pub[32]) override { J.kind = 2; J.a = secret; J.o = pub; start(); }
  void agreeStart(const uint8_t secret[32], const uint8_t theirs[32], uint8_t out[32]) override { J.kind = 3; J.a = (uint8_t *)secret; J.b = theirs; J.o = out; start(); }
  void random(uint8_t *to, size_t n) override { esp_fill_random(to, n); }
  void sha256(const uint8_t *p, size_t n, uint8_t out[32]) override { sha(p, n, out); }
  void verifyStart(const char *k, size_t kn, const uint8_t *msg, size_t n, const uint8_t *sig, size_t sn) override { J.kind = 0; J.sign = false; J.key = k; J.keyN = kn; J.msg = msg; J.n = n; J.sig = sig; J.sigN = sn; start(); }
  void signStart(const uint8_t *msg, size_t n) override { J.kind = 1; J.sign = true; J.msg = msg; J.n = n; start(); }
  int done(uint8_t *sig, size_t *sn) override {
    again();
    const int r = J.state;
    if (r == 1 && sig && J.sign) { if (*sn < J.outN) return -1; memcpy(sig, J.out, J.outN); *sn = J.outN; }
    return r;
  }
} s_chip;
}  // namespace
telex::Crypto *telexCrypto() { return &s_chip; }
void telexCryptoKey(const char *pem) { s_pem = pem; }
void *telexGcmOpen(const uint8_t key[32]) {
  mbedtls_gcm_context *g = (mbedtls_gcm_context *)malloc(sizeof(mbedtls_gcm_context));
  if (!g) return nullptr;
  mbedtls_gcm_init(g);
  if (mbedtls_gcm_setkey(g, MBEDTLS_CIPHER_ID_AES, key, 256)) { mbedtls_gcm_free(g); free(g); return nullptr; }
  return g;
}
void telexGcmClose(void *ctx) { if (ctx) { mbedtls_gcm_free((mbedtls_gcm_context *)ctx); free(ctx); } }
bool telexGcm(void *ctx, bool seal, const uint8_t *, const uint8_t nonce[12], const uint8_t *aad, size_t aadN, uint8_t *data, size_t n, uint8_t tag[16]) {
  mbedtls_gcm_context *g = (mbedtls_gcm_context *)ctx;
  if (!g) return false;
  if (seal) return !mbedtls_gcm_crypt_and_tag(g, MBEDTLS_GCM_ENCRYPT, n, nonce, 12, aad, aadN, data, data, 16, tag);
  return !mbedtls_gcm_auth_decrypt(g, n, nonce, 12, aad, aadN, tag, 16, data, data);
}
bool telexVerifyNow(const char *k, const uint8_t *msg, size_t n, const uint8_t *sig, size_t sn) { return verify(k, strlen(k), msg, n, sig, sn); }
bool telexKeyPublic(const char *pem, char *b64, size_t cap) {
  mbedtls_pk_context pk;
  mbedtls_pk_init(&pk);
  uint8_t der[600];
  size_t n = 0;
  int len = -1;
  if (!mbedtls_pk_parse_key(&pk, (const uint8_t *)pem, strlen(pem) + 1, nullptr, 0)) len = mbedtls_pk_write_pubkey_der(&pk, der, sizeof der);      // written at the end of der
  mbedtls_pk_free(&pk);
  return len > 0 && !mbedtls_base64_encode((unsigned char *)b64, cap, &n, der + sizeof der - len, (size_t)len);
}
#endif
