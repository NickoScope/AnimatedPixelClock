// call_media.h over real UDP, in the Sense's place on this computer. tools/itelex/media_udp.py runs two of these.
//   media_udp send FILE.wav HOST PORT [PICTURE]     16 kHz mono 16 bit; a packet every 20 ms, the picture ten times a second
//   media_udp recv PORT OUT.wav SECONDS             what was heard, silence where nothing came; the last picture beside it
// Built with -DNK_SEAL and OpenSSL, and with NK_KEY (64 hex) and NK_CALLER (1: the sender is the one who called) set, the
// packets are sealed; a receiver with a key takes nothing that is not.
#include "call_media.h"
#if defined(NK_SEAL)
#include "seal_ssl.h"
#endif
#include <arpa/inet.h>
#include <chrono>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
#include <vector>
using namespace nkcall;
using Clock = std::chrono::steady_clock;
static std::vector<uint8_t> file(const char *p) { std::vector<uint8_t> v; FILE *f = fopen(p, "rb"); if (!f) { perror(p); exit(2); } uint8_t b[65536]; size_t n; while ((n = fread(b, 1, sizeof b, f))) v.insert(v.end(), b, b + n); fclose(f); return v; }
static uint8_t s_key[32]; static bool s_seal = false, s_caller = false;
static size_t out(uint8_t *pk, size_t n) {
#if defined(NK_SEAL)
  if (s_seal) return seal(sslCipher, nullptr, s_key, s_caller, pk, n);
#endif
  return n;
}
static size_t in(uint8_t *pk, size_t n) {
#if defined(NK_SEAL)
  if (s_seal) return unseal(sslCipher, nullptr, s_key, s_caller, pk, n);
#endif
  return n;
}
int main(int argc, char **argv) {
  if (argc < 5) return 2;
  if (const char *k = getenv("NK_KEY")) if (strlen(k) == 64) { for (int i = 0; i < 32; i++) { char b[3] = {k[2 * i], k[2 * i + 1], 0}; s_key[i] = (uint8_t)strtoul(b, nullptr, 16); } s_seal = true; }
  if (const char *c = getenv("NK_CALLER")) s_caller = c[0] == '1';
  const int fd = socket(AF_INET, SOCK_DGRAM, 0);
  sockaddr_in a = {}; a.sin_family = AF_INET;
  uint8_t pk[kMostPacket];
  if (argv[1][0] == 's') {
    const std::vector<uint8_t> wav = file(argv[2]), pic = argc > 5 ? file(argv[5]) : std::vector<uint8_t>();
    a.sin_port = htons(atoi(argv[4])); inet_aton(argv[3], &a.sin_addr);
    const int16_t *pcm = (const int16_t *)(wav.data() + 44); const int frames = (int)((wav.size() - 44) / 2 / kFrame);
    // As a Sense does: one random number for all this run sends. NK_SESSION names it, to send the very same packets twice.
    const uint32_t session = getenv("NK_SESSION") ? (uint32_t)strtoul(getenv("NK_SESSION"), nullptr, 10) : (uint32_t)std::chrono::steady_clock::now().time_since_epoch().count() ^ (uint32_t)getpid() * 2654435761u;
    Adpcm c; uint16_t seq = 0, vseq = 0, shot = 0; const auto t0 = Clock::now();
    for (int f = 0; f < frames; f++) {
      std::this_thread::sleep_until(t0 + std::chrono::milliseconds(20 * f));
      size_t n = headPut(pk, {VOICE, TALK, session, vseq++, (uint32_t)f * 20}); voicePack(c, pcm + f * kFrame, pk + n);
      sendto(fd, pk, out(pk, n + kVoiceBytes), 0, (sockaddr *)&a, sizeof a);
      if (!pic.empty() && f % 5 == 0) { for (int k = 0;; k++) { n = headPut(pk, {VIDEO, TALK, session, seq++, (uint32_t)f * 20}); const size_t m = videoPiece(pic.data(), pic.size(), shot, k, pk + n); if (!m) break; sendto(fd, pk, out(pk, n + m), 0, (sockaddr *)&a, sizeof a); } shot++; }
    }
    printf("sent %d frames of voice, %d pictures\n", frames, shot);
    return 0;
  }
  a.sin_port = htons(atoi(argv[2])); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (bind(fd, (sockaddr *)&a, sizeof a)) { perror("bind"); return 2; }
  fcntl(fd, F_SETFL, O_NONBLOCK);
  static VoiceIn v; static VideoIn pic; v.reset(); unsigned refused = 0;
  const int ticks = atoi(argv[4]) * 50; std::vector<int16_t> out((size_t)ticks * kFrame, 0); int spoken = 0, first = -1;
  const auto t0 = Clock::now();
  for (int t = 0; t < ticks; t++) {
    std::this_thread::sleep_until(t0 + std::chrono::milliseconds(20 * t));
    for (;;) { ssize_t n = recv(fd, pk, sizeof pk, 0); if (n <= 0) break; n = (ssize_t)in(pk, (size_t)n); if (!n) { refused++; continue; } Head h; if (!headGet(pk, (size_t)n, h)) continue;
      if (h.type == VOICE && n == (ssize_t)(kHead + kVoiceBytes)) { if (first < 0) first = t; v.put(h.seq, pk + kHead); } else if (h.type == VIDEO) pic.put(pk + kHead, (size_t)n - kHead); }
    spoken += v.take(&out[(size_t)t * kFrame]);
  }
  FILE *f = fopen(argv[3], "wb"); uint8_t hd[44] = {'R','I','F','F',0,0,0,0,'W','A','V','E','f','m','t',' ',16,0,0,0,1,0,1,0,0x80,0x3e,0,0,0,0x7d,0,0,2,0,16,0,'d','a','t','a'};
  const uint32_t bytes = (uint32_t)out.size() * 2, all = bytes + 36; memcpy(hd + 4, &all, 4); memcpy(hd + 40, &bytes, 4); fwrite(hd, 1, 44, f); fwrite(out.data(), 2, out.size(), f); fclose(f);
  if (pic.shown()) { const std::string j = std::string(argv[3]) + ".pic"; f = fopen(j.c_str(), "wb"); fwrite(pic.jpeg(), 1, pic.size(), f); fclose(f); }
  printf("heard %d frames, %u filled, %u too late, the first packet at %d ms; pictures whole %u, dropped %u; not opened %u\n", spoken, v.lost(), v.late(), first * 20, pic.shown(), pic.dropped(), refused);
  return 0;
}
