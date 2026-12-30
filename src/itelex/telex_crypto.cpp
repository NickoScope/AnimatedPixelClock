// See telex_crypto.h.
#include "telex_crypto.h"
#if defined(ITELEX_ENABLED)
#include <Arduino.h>
#include <atomic>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <mbedtls/base64.h>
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
struct Job {
  std::atomic<int> state{1};                         // 0 working, 1 yes, -1 no; nothing asked yet reads as done
  bool sign = false;
  const char *key = nullptr; size_t keyN = 0;
  const uint8_t *msg = nullptr, *sig = nullptr; size_t n = 0, sigN = 0;
  uint8_t out[telex::kSigMost]; size_t outN = 0;
} J;
void work(void *) {
  const uint32_t t0 = millis();
  bool ok = false;
  if (!J.sign) ok = verify(J.key, J.keyN, J.msg, J.n, J.sig, J.sigN);
  else if (s_pem) {
    mbedtls_pk_context pk;
    mbedtls_pk_init(&pk);
    uint8_t h[32];
    sha(J.msg, J.n, h);
    J.outN = 0;
    ok = !mbedtls_pk_parse_key(&pk, (const uint8_t *)s_pem, strlen(s_pem) + 1, nullptr, 0) && !mbedtls_pk_sign(&pk, MBEDTLS_MD_SHA256, h, 32, J.out, &J.outN, rng, nullptr);
    mbedtls_pk_free(&pk);
  }
  dbgLogf("[telex] %s: %s, %u ms, stack left %u\n", J.sign ? "signed" : "checked", ok ? "yes" : "no", (unsigned)(millis() - t0), (unsigned)uxTaskGetStackHighWaterMark(nullptr));
  J.state = ok ? 1 : -1;
  vTaskDelete(nullptr);
}
void start() {
  J.state = 0;
  if (xTaskCreate(work, "telexsig", 4608, nullptr, 1, nullptr) != pdPASS) { dbgLogf("[telex] no memory for the signing task\n"); J.state = -1; }
}
struct Chip : telex::Crypto {
  void random(uint8_t *to, size_t n) override { esp_fill_random(to, n); }
  void sha256(const uint8_t *p, size_t n, uint8_t out[32]) override { sha(p, n, out); }
  void verifyStart(const char *k, size_t kn, const uint8_t *msg, size_t n, const uint8_t *sig, size_t sn) override { J.sign = false; J.key = k; J.keyN = kn; J.msg = msg; J.n = n; J.sig = sig; J.sigN = sn; start(); }
  void signStart(const uint8_t *msg, size_t n) override { J.sign = true; J.msg = msg; J.n = n; start(); }
  int done(uint8_t *sig, size_t *sn) override {
    const int r = J.state;
    if (r == 1 && sig && J.sign) { if (*sn < J.outN) return -1; memcpy(sig, J.out, J.outN); *sn = J.outN; }
    return r;
  }
} s_chip;
}  // namespace
telex::Crypto *telexCrypto() { return &s_chip; }
void telexCryptoKey(const char *pem) { s_pem = pem; }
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
