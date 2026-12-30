#pragma once
// The cipher of call_media.h's seal with OpenSSL, for the tests and for the stand-in of the Sense on this computer.
#include "call_media.h"
#include <openssl/evp.h>
inline bool sslCipher(void *, bool seal, const uint8_t key[32], const uint8_t nonce[12], const uint8_t *aad, size_t aadN, uint8_t *data, size_t n, uint8_t tag[nkcall::kTag]) {
  EVP_CIPHER_CTX *c = EVP_CIPHER_CTX_new(); int k = 0, m = 0; bool ok;
  if (seal) ok = EVP_EncryptInit_ex(c, EVP_aes_256_gcm(), nullptr, key, nonce) == 1 && EVP_EncryptUpdate(c, nullptr, &k, aad, (int)aadN) == 1 && EVP_EncryptUpdate(c, data, &k, data, (int)n) == 1 &&
                 EVP_EncryptFinal_ex(c, data + k, &m) == 1 && EVP_CIPHER_CTX_ctrl(c, EVP_CTRL_GCM_GET_TAG, (int)nkcall::kTag, tag) == 1;
  else ok = EVP_DecryptInit_ex(c, EVP_aes_256_gcm(), nullptr, key, nonce) == 1 && EVP_DecryptUpdate(c, nullptr, &k, aad, (int)aadN) == 1 && EVP_DecryptUpdate(c, data, &k, data, (int)n) == 1 &&
            EVP_CIPHER_CTX_ctrl(c, EVP_CTRL_GCM_SET_TAG, (int)nkcall::kTag, tag) == 1 && EVP_DecryptFinal_ex(c, data + k, &m) == 1;
  EVP_CIPHER_CTX_free(c);
  return ok;
}
