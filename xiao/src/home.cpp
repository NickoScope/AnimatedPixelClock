#include "home.h"
#include <Arduino.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <atomic>
#include <mutex>
#include "ap_choice.h"

namespace {
std::mutex s_lock;                             // s_net, s_why
lnk::Net s_net = {};
std::string s_why = "Sense ждёт имя сети";
std::atomic<uint8_t> s_reason{0};              // why the Wi-Fi let go last (wifi_err_reason_t)
std::atomic<bool> s_task{false}, s_anew{false};
std::atomic<int> s_held{0};
void tell(const char *t) { std::lock_guard<std::mutex> g(s_lock); s_why = t; }

// A home has several points of one name: the strongest first, but one that has just refused goes behind the others.
bool join() {
  static ApChoice points;
  lnk::Net n;
  { std::lock_guard<std::mutex> g(s_lock); n = s_net; }
  tell("Sense входит в Wi-Fi");
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(false);                // this task does it, and looks for the strongest each time
  WiFi.setSleep(false);
  esp_wifi_set_bandwidth(WIFI_IF_STA, WIFI_BW_HT20);      // half the width hears less of the neighbours
  const int found = WiFi.scanNetworks();
  int best = -1, most = -1000;
  for (int i = 0; i < found; i++) {
    if (WiFi.SSID(i) != n.ssid) continue;
    const int k = points.worth(WiFi.BSSID(i), WiFi.RSSI(i));
    if (k > most) { most = k; best = i; }
  }
  if (best < 0) { WiFi.scanDelete(); tell("Sense не слышит домашний Wi-Fi"); WiFi.disconnect(false); return false; }
  uint8_t mac[6];
  memcpy(mac, WiFi.BSSID(best), 6);
  const int ch = WiFi.channel(best), db = WiFi.RSSI(best);
  WiFi.scanDelete();
  s_reason = 0;
  WiFi.begin(n.ssid, n.pass, ch, mac);
  for (const uint32_t t0 = millis(); millis() - t0 < 10000;) {
    if (WiFi.status() == WL_CONNECTED) { points.joined(mac); return true; }
    delay(100);
  }
  points.refused(mac);
  char w[90];
  snprintf(w, sizeof w, "Wi-Fi не пускает: канал %d, %d дБм, код %u", ch, db, (unsigned)s_reason);
  tell(w);
  WiFi.disconnect(false);                      // the radio stays on: somebody may hold a socket
  return false;
}

// Joined once, it stayed with a point however weak. Nobody on the network and a weak signal: is another one better by far?
bool better() {
  const int now = WiFi.RSSI(), found = WiFi.scanNetworks();
  uint8_t mine[6] = {};
  if (const uint8_t *m = WiFi.BSSID()) memcpy(mine, m, 6);
  int most = -1000;
  for (int i = 0; i < found; i++) if (WiFi.SSID(i) == WiFi.SSID() && memcmp(WiFi.BSSID(i), mine, 6)) most = max(most, (int)WiFi.RSSI(i));
  WiFi.scanDelete();
  return most > now + 8;
}

void keep(void *) {
  WiFi.onEvent([](arduino_event_id_t, arduino_event_info_t i) { s_reason = i.wifi_sta_disconnected.reason; }, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
  uint32_t lookMs = 0;
  for (uint32_t pause = 1000;;) {
    if (s_anew.exchange(false)) WiFi.disconnect(false);
    if (WiFi.status() == WL_CONNECTED) {
      pause = 1000;
      if (!s_held && WiFi.RSSI() < -68 && millis() - lookMs > 300000) { lookMs = millis(); if (better() && !s_held) WiFi.disconnect(false); }
      delay(500);
      continue;
    }
    if (join()) continue;
    for (const uint32_t t0 = millis(); millis() - t0 < pause && !s_anew;) delay(100);
    pause = min<uint32_t>(pause * 2, 15000);
  }
}
}  // namespace

HomeHold::HomeHold() { s_held++; }
HomeHold::~HomeHold() { s_held--; }

void homeTake(const lnk::Frame &f) {
  if (f.type != lnk::NET || f.n < sizeof(lnk::Net)) return;
  lnk::Net n;
  memcpy(&n, f.data, sizeof n);
  n.ssid[sizeof n.ssid - 1] = n.pass[sizeof n.pass - 1] = 0;
  if (!n.ssid[0]) return;                      // a panel that has lost its own network knows no name: the one from before is right
  {
    std::lock_guard<std::mutex> g(s_lock);
    if (!strcmp(s_net.ssid, n.ssid) && !strcmp(s_net.pass, n.pass)) return;
    s_net = n;
  }
  s_anew = true;
  if (!s_task.exchange(true) && xTaskCreatePinnedToCore(keep, "home", 6144, nullptr, 1, nullptr, 0) != pdPASS) s_task = false;
}

bool homeOnline(const std::function<bool()> &want, std::string &why) {
  for (const uint32_t t0 = millis(); want() && millis() - t0 < 12000; delay(50)) if (WiFi.status() == WL_CONNECTED) return true;
  std::lock_guard<std::mutex> g(s_lock);
  why = s_why;
  return false;
}
