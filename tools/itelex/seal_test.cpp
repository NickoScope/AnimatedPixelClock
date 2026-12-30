// The seal of call_media.h: what is sealed opens, and nothing else does. Built by check_itelex.py with OpenSSL.
#include "seal_ssl.h"
#include <stdio.h>
using namespace nkcall;
static int all = 0, bad = 0;
#define CHECK(c) do { all++; if (!(c)) { bad++; printf("FAIL %d: %s\n", __LINE__, #c); } } while (0)
int main() {
  uint8_t key[32], other[32], pk[kMostPacket], was[kMostPacket], cp[kMostPacket];
  for (int i = 0; i < 32; i++) { key[i] = (uint8_t)(i * 7 + 1); other[i] = (uint8_t)(i * 5 + 2); }
  size_t n = headPut(pk, {VOICE, TALK, 0xABCD1234, 77, 1540});
  for (int i = 0; i < kVoiceBytes; i++) pk[n + i] = (uint8_t)(i * 3);
  n += kVoiceBytes; memcpy(was, pk, n);
  const size_t m = seal(sslCipher, nullptr, key, true, pk, n);
  CHECK(m == n + kTag); CHECK((pk[3] & SEALED) && !memcmp(pk, was, 3) && !memcmp(pk + 4, was + 4, kHead - 4));      // the head stays readable
  CHECK(memcmp(pk + kHead, was + kHead, kVoiceBytes));                                                                 // the voice does not
  memcpy(cp, pk, m); CHECK(unseal(sslCipher, nullptr, key, true, cp, m) == n && !memcmp(cp + kHead, was + kHead, kVoiceBytes));
  memcpy(cp, pk, m); CHECK(!unseal(sslCipher, nullptr, other, true, cp, m));                 // another talk's key
  memcpy(cp, pk, m); CHECK(!unseal(sslCipher, nullptr, key, false, cp, m));                  // sent back to the one who said it
  const size_t spots[] = {3, 5, 8, 11, kHead + 2, m - 1};
  for (size_t at : spots) { memcpy(cp, pk, m); cp[at] ^= 4; CHECK(!unseal(sslCipher, nullptr, key, true, cp, m)); }      // a bit changed anywhere
  memcpy(cp, pk, m); CHECK(!unseal(sslCipher, nullptr, key, true, cp, m - 1));               // cut short
  memcpy(cp, was, n); CHECK(!unseal(sslCipher, nullptr, key, true, cp, n));                  // not sealed at all
  uint8_t a[12], b[12]; Head h{VOICE, TALK, 1, 5, 100}; headPut(pk, h); nonceOf(pk, true, a);
  h.seq = 6; headPut(pk, h); nonceOf(pk, true, b); CHECK(memcmp(a, b, 12));
  h.seq = 5; h.ms = 120; headPut(pk, h); nonceOf(pk, true, b); CHECK(memcmp(a, b, 12));
  h.ms = 100; h.type = VIDEO; headPut(pk, h); nonceOf(pk, true, b); CHECK(memcmp(a, b, 12));
  h.type = VOICE; headPut(pk, h); nonceOf(pk, false, b); CHECK(memcmp(a, b, 12));
  n = headPut(pk, {VIDEO, 0, 1, 1, 0}); memset(pk + n, 9, 4 + kPiece); CHECK(seal(sslCipher, nullptr, key, false, pk, n + 4 + kPiece) == kMostPacket);      // the largest still fits
  printf("itelex seal: %d of %d\n", all - bad, all);
  return bad != 0;
}
