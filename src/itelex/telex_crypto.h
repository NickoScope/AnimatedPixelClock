#pragma once
// The chip's side of telex_auth.h: mbedTLS on the panel. The private work runs in a task of its own, a second at the most.
#include "telex_auth.h"
#if defined(ITELEX_ENABLED)
telex::Crypto *telexCrypto();
// The panel's own key, PEM, kept by the caller. For now a key in a file, and only a test build takes one: a real panel
// is to make its key inside its chip (NickoScope-Telex docs/SUBSCRIBERS.md, stage Г).
void telexCryptoKey(const char *pem);
// At once, in the caller's task: for what the owner uploads. keyB64: a public key.
bool telexVerifyNow(const char *keyB64, const uint8_t *msg, size_t n, const uint8_t *sig, size_t sigN);
// The cipher of a talk's packets (src/link/call_media.h, nkcall::Cipher): AES-256-GCM. ctx: what telexGcmOpen gave for the key.
void *telexGcmOpen(const uint8_t key[32]);
void telexGcmClose(void *ctx);
bool telexGcm(void *ctx, bool seal, const uint8_t key[32], const uint8_t nonce[12], const uint8_t *aad, size_t aadN, uint8_t *data, size_t n, uint8_t tag[16]);
bool telexKeyPublic(const char *pem, char *b64, size_t cap);       // the public half of a key, as a certificate carries it
#endif
