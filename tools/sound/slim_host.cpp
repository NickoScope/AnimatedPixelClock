// slim_host.cpp - the panel's SlimProto player (src/sound/slim.cpp) and mixer on this computer, against a real server.
//   slim_host server_ip seconds out.wav     prints what happens; the sound as it would be heard goes into the WAV
#include <arpa/inet.h>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <deque>
#include <fcntl.h>
#include <memory>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#include <vector>
#include "../../src/sound/slim.h"
#include "../../src/sound/snd_core.h"
static uint32_t now() { timeval t; gettimeofday(&t, 0); return (uint32_t)(t.tv_sec * 1000ull + t.tv_usec / 1000); }
static uint32_t t0; static int dial(uint32_t ip, int port) { int fd = socket(AF_INET, SOCK_STREAM, 0); sockaddr_in a = {}; a.sin_family = AF_INET; a.sin_port = htons(port); a.sin_addr.s_addr = htonl(ip); if (connect(fd, (sockaddr *)&a, sizeof a)) { perror("connect"); return -1; } return fd; }
static void *za(size_t n) { return calloc(1, n); }
struct Track { ns32_radio::ByteRing ring; std::vector<uint8_t> mem; int fd = -1; std::string head; bool headDone = false, go = false, eof = false, live = false, told = false; SndFormat f; uint32_t rate, enough; uint8_t ch; uint64_t got = 0; Track() : mem(262144) { ring.init(mem.data(), mem.size()); } ~Track() { if (fd >= 0) close(fd); } };
struct Host : SlimHost {
  int fd; uint32_t server; Slim slim{*this}; SndCore core{za, free}; std::unique_ptr<Track> cur, next; bool begun = false, paused = false; int vol = -1;
  void say(const char *s) { printf("%6.2f %s\n", (now() - t0) / 1000.0, s); fflush(stdout); }
  void slimSend(const uint8_t *p, size_t n) override { if (send(fd, p, n, 0) != (ssize_t)n) perror("send"); }
  uint32_t slimMs() override { return now(); }
  Track *latest() { return next ? next.get() : cur.get(); }
  void slimFetch(uint32_t ip, uint16_t port, bool, const std::string &req, SndFormat f, uint32_t rate, uint8_t ch, uint32_t enough, bool hold, bool, bool nx) override {
    say(nx ? "fetch next" : "fetch"); std::unique_ptr<Track> t(new Track); t->f = f; t->rate = rate; t->ch = ch; t->enough = enough; t->go = !hold; t->fd = dial(ip ? ip : server, port); if (t->fd < 0) { slim.failed(); return; }
    slim.connected(); send(t->fd, req.data(), req.size(), 0); fcntl(t->fd, F_SETFL, O_NONBLOCK); if (nx && cur) next = std::move(t); else { core.streamStop(); cur = std::move(t); next.reset(); begun = false; } }
  void slimFormat(SndFormat f, uint32_t r, uint8_t c) override { char b[64]; snprintf(b, 64, "codc format %d, %u Hz, %d ch", f, r, c); say(b); if (Track *t = latest()) { t->f = f; t->rate = r; t->ch = c; } }
  void slimGo() override { if (Track *t = latest()) { t->go = true; if (t == cur.get() && !t->live) start(); } }
  void start() { core.stream.open(&cur->ring, cur->f, cur->rate, cur->ch); core.streamStart(&cur->ring, cur->enough); cur->live = true; }
  void slimStop() override { say("stop"); core.streamStop(); cur.reset(); next.reset(); begun = false; }
  void slimPause(bool p) override { say(p ? "pause" : "go on"); core.streamPause(p); paused = p; }
  void slimSkip(uint32_t) override {}
  void slimVolume(int v) override { if (v != vol) { char b[32]; snprintf(b, 32, "volume %d", v); say(b); } vol = v; core.volume(v); }
  void slimPower(bool p) override { say(p ? "power on" : "power off"); }
  void slimStatus(uint32_t &ms, uint32_t &s, uint32_t &u, uint64_t &g) override { ms = (uint32_t)(core.stream.played() / 48); s = 262144; u = 0; g = 0; if (Track *t = latest()) { u = t->ring.used(); g = t->got; } }
  void pump(Track *t) {
    if (!t || t->fd < 0) return; uint8_t b[4096];
    if (!t->headDone) { ssize_t n = recv(t->fd, b, 1, 0); while (n == 1) { t->head += (char)b[0]; if (t->head.size() > 4 && t->head.substr(t->head.size() - 4) == "\r\n\r\n") { t->headDone = true; slim.head(t->head); if (t->go && t == cur.get()) start(); break; } n = recv(t->fd, b, 1, 0); } return; }
    if (!t->go) return;
    while (t->ring.room() > sizeof b) { ssize_t n = recv(t->fd, b, sizeof b, 0); if (n > 0) { t->ring.write(b, n); t->got += n; } else { if (n == 0) { close(t->fd); t->fd = -1; t->eof = true; say("all read"); slim.decoded(); } break; } } }
  void render(std::vector<int16_t> &out) {
    int16_t sp[256], tp[256]; if (cur) core.streamLast(cur->eof); core.render(sp, tp, 128); out.insert(out.end(), tp, tp + 256);
    if (!cur || !cur->live) return;
    if (!begun && !core.streamFilling() && core.stream.played()) { begun = true; say((std::string("sounds: ") + core.stream.codec() + " " + std::to_string(core.stream.rate())).c_str()); slim.started(); }
    if (core.streamDone()) { if (core.stream.bad()) say(core.stream.why()); if (next && next->go) { cur = std::move(next); core.stream.open(&cur->ring, cur->f, cur->rate, cur->ch); core.streamNext(&cur->ring); cur->live = true; begun = false; say("next, no gap"); } else { say("the end"); core.streamStop(); cur.reset(); begun = false; slim.ended(); } } }
};
int main(int c, char **v) {
  if (c < 4) return 2; t0 = now(); static Host h; h.core.begin(8); h.core.volume(50); in_addr a; inet_aton(v[1], &a); h.server = ntohl(a.s_addr); h.fd = dial(h.server, 3483); if (h.fd < 0) return 1; fcntl(h.fd, F_SETFL, O_NONBLOCK);
  const uint8_t mac[6] = {2, 0, 0, 0xAA, 1, 2}; h.slim.hello(mac, "NickoScope-Test"); std::vector<int16_t> out; uint64_t made = 0;
  while (now() - t0 < atoi(v[2]) * 1000u) { uint8_t b[333]; ssize_t n = recv(h.fd, b, sizeof b, 0); if (n > 0) h.slim.feed(b, n); if (n == 0) { h.say("server closed"); break; } h.pump(h.cur.get()); h.pump(h.next.get()); h.slim.tick(); while (made < (uint64_t)(now() - t0) * 48) { h.render(out); made += 128; } usleep(2000); }
  FILE *f = fopen(v[3], "wb"); uint32_t nb = out.size() * 2, r = 48000, br = 192000, k = 36 + nb, s16 = 16; uint16_t one = 1, two = 2, al = 4, bi = 16; fwrite("RIFF", 1, 4, f); fwrite(&k, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&s16, 4, 1, f); fwrite(&one, 2, 1, f); fwrite(&two, 2, 1, f); fwrite(&r, 4, 1, f); fwrite(&br, 4, 1, f); fwrite(&al, 2, 1, f); fwrite(&bi, 2, 1, f); fwrite("data", 1, 4, f); fwrite(&nb, 4, 1, f); fwrite(out.data(), 1, nb, f); fclose(f);
}
