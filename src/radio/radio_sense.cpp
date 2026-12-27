// See radio_sense.h.
#include "radio_sense.h"
#if defined(RADIO_SENSE_ENABLED)
#include <Arduino.h>
#include <LittleFS.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include <esp_wifi.h>
#include <lwip/sockets.h>
#include "../control/control.h"
#include "../debug/dbg_log.h"
#include "../link/link.h"
#include "../sdfiles/sd_files.h"
#include "radio_motion.h"

namespace {
const char *kOff = "/radio_off";
const uint32_t kHoldS = 900;                     // somebody is here for a quarter of an hour after a movement
struct Slot { int8_t b[128], rssi; uint8_t speed; bool firstBad; };
const int kShapes = 240;                         // a minute of them and a card that is slow to come
const int kSlots = 32;
struct Room { Slot slot[kSlots]; RadioMotion motion; RadioSomebody who; RadioMotion::Shape shape[kShapes]; int shapes; };      // PSRAM, 28 KB
Room *s_room = nullptr;
volatile uint32_t s_in = 0, s_out = 0;
portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
uint8_t s_from[6] = {};
RadioMotion::Second s_last;
int  s_on = -1, s_sock = -1;
bool s_csi = false, s_slow = false;
int8_t s_said = -1;                              // the last mark, for the page
int8_t s_mark = -1;                              // 1 here, 0 gone, -1 not said; goes into the next line
float s_sum = 0, s_most = 0;
int  s_seconds = 0, s_moved = 0, s_packets = 0;
String s_lines;

// In the Wi-Fi task: a copy and out.
void taken(void *, wifi_csi_info_t *i) {
  if (!i || !i->buf || i->len < 128 || memcmp(i->mac, s_from, 6)) return;
  portENTER_CRITICAL(&s_mux);
  if (s_in - s_out < (uint32_t)kSlots) {
    Slot &t = s_room->slot[s_in % kSlots];
    memcpy(t.b, i->buf, sizeof t.b); t.rssi = i->rx_ctrl.rssi; t.firstBad = i->first_word_invalid;
    t.speed = i->rx_ctrl.sig_mode ? 128 | i->rx_ctrl.mcs : i->rx_ctrl.rate;
    s_in = s_in + 1;
  }
  portEXIT_CRITICAL(&s_mux);
}
void stop() {
  if (s_csi) { esp_wifi_set_csi(false); s_csi = false; }
  if (s_sock >= 0) { close(s_sock); s_sock = -1; }
}
bool start() {
  if (!s_room) { void *p = heap_caps_calloc(1, sizeof(Room), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); if (!p) return false; s_room = new (p) Room(); }
  const uint8_t *from = WiFi.BSSID();
  if (!from) return false;
  memcpy(s_from, from, 6);
  if (!s_csi) {
    wifi_csi_config_t c = {};
    c.lltf_en = true;                            // the old training field is in every packet, whatever its speed
    if (esp_wifi_set_csi_config(&c) != ESP_OK || esp_wifi_set_csi_rx_cb(taken, nullptr) != ESP_OK || esp_wifi_set_csi(true) != ESP_OK) return false;
    s_csi = true;
  }
  if (s_sock < 0) {
    s_sock = socket(AF_INET, SOCK_RAW, IPPROTO_ICMP);
    if (s_sock >= 0) fcntl(s_sock, F_SETFL, O_NONBLOCK);
  }
  return s_sock >= 0;
}
void ping() {
  static uint16_t seq = 0;
  uint8_t p[12] = {8, 0, 0, 0, 0x4E, 0x53, (uint8_t)(seq >> 8), (uint8_t)seq, 'l', 'i', 'n', 'k'}, drop[64];
  seq++;
  uint32_t sum = 0;
  for (int k = 0; k < 12; k += 2) sum += p[k] << 8 | p[k + 1];
  sum = (sum & 0xFFFF) + (sum >> 16); sum += sum >> 16;
  p[2] = (uint8_t)(~sum >> 8); p[3] = (uint8_t)~sum;
  sockaddr_in to = {};
  to.sin_family = AF_INET; to.sin_addr.s_addr = (uint32_t)WiFi.gatewayIP();
  for (int k = 0; k < 4 && recv(s_sock, drop, sizeof drop, MSG_DONTWAIT) > 0; k++) {}      // the answers' words are of no use
  sendto(s_sock, p, sizeof p, MSG_DONTWAIT, (sockaddr *)&to, sizeof to);
}
void write() {                                   // every 10 s a line, every minute to the card
  struct tm t;
  if (!s_seconds || !getLocalTime(&t, 0)) return;
  float cam = -1, light = -1, sound = 0;
  linkValue("camera", "motion", cam, 15000); linkValue("camera", "light", light, 15000); linkValue("sound", "level", sound, 15000);
  static uint32_t hand = 0;
  const uint32_t h = ctrlTouches();
  char l[160];
  snprintf(l, sizeof l, "%02d:%02d:%02d,%.2f,%.2f,%.2f,%.2f,%d,%d,%d,%.1f,%.0f,%.0f,%d,%s\n", t.tm_hour, t.tm_min, t.tm_sec, s_sum / s_seconds, s_most, s_last.drift, s_room->who.line,
           s_moved, s_packets / 10, s_last.rssi, cam, light, sound, h != hand, s_mark < 0 ? "" : s_mark ? "here" : "gone");
  hand = h; s_mark = -1;
  s_sum = s_most = 0; s_seconds = s_moved = s_packets = 0;
  if (s_lines.length() < 4096) s_lines += l;
  static uint32_t at = 0;
  if (millis() - at < 60000 || !sdCardIn()) return;
  at = millis();
  char path[40];
  strftime(path, sizeof path, "/presence/%Y-%m-%d.csv", &t);
  const char *e = sdFileAppend(path, (const uint8_t *)s_lines.c_str(), s_lines.length());
  if (e) dbgLogf("[radio] the line was not written: %s\n", e);
  else s_lines = "";
  if (e || !s_room->shapes) return;
  strftime(path, sizeof path, "/presence/%Y-%m-%d.shp", &t);
  if (!sdFileAppend(path, (const uint8_t *)s_room->shape, s_room->shapes * sizeof s_room->shape[0])) s_room->shapes = 0;
}
}  // namespace

bool radioOn() { if (s_on < 0) s_on = !LittleFS.exists(kOff); return s_on; }
void radioSet(bool on) {
  if (on == radioOn()) return;
  s_on = on;
  if (on) LittleFS.remove(kOff); else { File f = LittleFS.open(kOff, "w"); if (f) f.write('1'); stop(); }
}
void radioMark(bool here) { s_mark = s_said = here; dbgLogf("[radio] the owner says: %s\n", here ? "here" : "gone"); }
void radioLoop() {
  static uint32_t pingMs = 0, secondMs = 0, tryMs = 0;
  static uint8_t seconds = 0, few = 0;
  const uint32_t now = millis();
  if (!radioOn()) return;
  if (WiFi.status() != WL_CONNECTED) { stop(); return; }
  if (now < 30000) return;                       // the start has enough to do
  if (!tryMs || now - tryMs > 5000) { tryMs = now; if (!start()) { stop(); return; } }      // and again: the router may have changed
  if (!s_csi || s_sock < 0) return;
  // Unanswered pings wait in the Wi-Fi's internal memory, and there is little of it: a weak link gets two a second.
  static uint32_t slowMs = 0;
  const bool slow = (slowMs && now - slowMs < 10000) || heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT) < 16300;
  if (now - pingMs >= (slow ? 500u : 50u)) { pingMs = now; ping(); }
  Slot t;
  while (s_out != s_in) {
    portENTER_CRITICAL(&s_mux);
    t = s_room->slot[s_out % kSlots]; s_out = s_out + 1;
    portEXIT_CRITICAL(&s_mux);
    s_room->motion.packet(t.b, sizeof t.b, t.firstBad, t.rssi, t.speed);
  }
  if (now - secondMs < 1000) return;
  secondMs = now;
  s_last = s_room->motion.second();
  s_slow = slow;
  if (!slow && s_last.packets < 5) { if (++few >= 3) { slowMs = now; few = 0; } } else few = 0;
  const uint32_t unixS = (uint32_t)time(nullptr);
  for (int i = 0; i < RadioMotion::kSpeeds && unixS > 1700000000; i++) {
    const RadioMotion::Shape &p = s_room->motion.shape(i);
    if (p.packets < 3 || s_room->shapes >= kShapes) continue;
    s_room->shape[s_room->shapes] = p; s_room->shape[s_room->shapes++].time = unixS;
  }
  if (s_last.good) {
    const bool was = s_room->who.here(now / 1000, kHoldS);
    s_room->who.second(s_last.move, now / 1000);
    if (s_room->who.here(now / 1000, kHoldS) != was) dbgLogf("[radio] %s\n", was ? "nobody moved for a quarter of an hour" : "somebody is here");
    s_sum += s_last.move; s_seconds++;
    if (s_last.move > s_most) s_most = s_last.move;
    s_moved += s_room->who.moving;
  }
  s_packets += s_last.packets;
  if (++seconds >= 10) { seconds = 0; write(); }
}
void radioInfoJson(JsonObject o) {
  const uint32_t s = millis() / 1000;
  o["on"] = radioOn();
  if (!s_room) return;
  o["packets"] = s_last.packets; o["rssi"] = s_last.rssi;
  o["move"] = s_last.move; o["quiet"] = s_room->who.quiet; o["line"] = s_room->who.line; o["drift"] = s_last.drift;
  o["moving"] = s_room->who.moving; o["here"] = s_room->who.here(s, kHoldS);
  if (s_room->who.ago(s) != 0xFFFFFFFF) o["movedAgoS"] = s_room->who.ago(s);
  o["waiting"] = s_lines.length(); o["slow"] = s_slow; o["channel"] = WiFi.channel();
  o["ap"] = s_from[5];                           // enough to see that it is another access point
  if (s_said >= 0) o["mark"] = s_said ? "here" : "gone";
}
#endif
