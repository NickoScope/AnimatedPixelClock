/*
 * AnimatedPixelClock - Network Module
 *
 * WiFi connection management, UDP packet handling, and NTP sync.
 */

#include "network.h"
#include "net_watch.h"
#include "../link/pipe.h"
#include <lwip/sockets.h>
#include "../debug/dbg_log.h"
#include "../util/psram_state.h"
#include "../display/display.h"
#include "../utils/utils.h"
#include "../timezones.h"
#include "../viz/visualizer.h"
#if defined(AUDIO_MIC_ENABLED)
#include "../audio/audio_mic.h"
#include "../boot/boot_screen.h"
#endif
#include "improv_setup.h"
#include <Preferences.h>
#if defined(AGENT_ENABLED)
#include "../sdfiles/sd_files.h"
#endif
#include <esp_wifi.h>
#include <esp_netif.h>

#if QR_SETUP_ENABLED
#include "qrcode.h"
#endif

// Global network objects
WiFiUDP udp;
WiFiManager wifiManager;
extern Preferences preferences;

// ========== WiFi Callbacks ==========
void configModeCallback(WiFiManager *myWiFiManager) {
  Serial.println("Config mode entered");
  Serial.println(WiFi.softAPIP());

  if (displayAvailable) {
#if QR_SETUP_ENABLED
    displayQRCodeSetup();
#else
    displaySetupInstructions();
#endif
  }
}

void saveConfigCallback() {
  if (displayAvailable) {
    displayConnecting();
  }
}

// ========== Static IP Application ==========
// Routers name a device by the hostname in its DHCP request (option 12), not
// by mDNS. arduino-esp32 2.0.17 sends "esp32s3-" and the last three MAC bytes
// (esp32s3-XXXXXX) unless told otherwise, and it only pushes a name to the
// station interface inside WiFi.mode() (WiFiGeneric.cpp: setHostname() stores
// it, mode(WIFI_STA) applies it). The firmware never called setHostname(), so
// a router listed the panel by that default while mDNS answered to its real
// name. Set before every mode change, and pushed to a running interface too;
// ESP-IDF says a change on a live interface takes effect no later than the
// next reconnect (esp_netif.h), lwIP may carry it in a DHCP renewal before.
//
// The factory name "pixelclock" is left out: every unnamed panel has it, and
// the chip's default is at least unique on the router's list. Accepted limit:
// renaming a panel back to "pixelclock" leaves its previous name in DHCP until
// the next reboot.
void netApplyHostname() {
  if (!settings.deviceName[0] || strcmp(settings.deviceName, "pixelclock") == 0) return;
  WiFi.setHostname(settings.deviceName);
  wifiManager.setHostname(settings.deviceName);
  esp_netif_t *sta = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
  if (sta) {
    const esp_err_t err = esp_netif_set_hostname(sta, settings.deviceName);
    if (err != ESP_OK) log_w("DHCP hostname not set: %s", esp_err_to_name(err));
  }
}

void applyStaticIP() {
  if (settings.useStaticIP) {
    IPAddress local_IP, gateway_IP, subnet_IP, dns1_IP;

    if (local_IP.fromString(settings.staticIP) &&
        gateway_IP.fromString(settings.gateway) &&
        subnet_IP.fromString(settings.subnet) &&
        dns1_IP.fromString(settings.dns1)) {

      Serial.println("Configuring Static IP...");
      Serial.print("IP: "); Serial.println(local_IP);
      Serial.print("Gateway: "); Serial.println(gateway_IP);
      Serial.print("Subnet: "); Serial.println(subnet_IP);
      Serial.print("DNS1: "); Serial.println(dns1_IP);

      wifiManager.setSTAStaticIPConfig(local_IP, gateway_IP, subnet_IP, dns1_IP);
    } else {
      Serial.println("Invalid static IP configuration, using DHCP");
    }
  }
}

// ========== Manual WiFi Connection ==========
bool connectManualWiFi(const char* ssid, const char* password) {
  if (displayAvailable) {
    display.clearDisplay();
    display.setTextSize(1);
    display.setCursor(10, 20);
    display.println("Connecting to");
    display.setCursor(10, 35);
    display.println(ssid);
    display.display();
  }

  netApplyHostname();
  WiFi.mode(WIFI_STA);

  // Apply static IP configuration if enabled
  if (settings.useStaticIP) {
    IPAddress local_IP, gateway_IP, subnet_IP, dns1_IP, dns2_IP;

    if (local_IP.fromString(settings.staticIP) &&
        gateway_IP.fromString(settings.gateway) &&
        subnet_IP.fromString(settings.subnet) &&
        dns1_IP.fromString(settings.dns1)) {

      dns2_IP.fromString(settings.dns2);

      Serial.println("Configuring Static IP for manual WiFi...");
      if (!WiFi.config(local_IP, gateway_IP, subnet_IP, dns1_IP, dns2_IP)) {
        Serial.println("Static IP configuration failed!");
      }
    } else {
      Serial.println("Invalid static IP configuration, using DHCP");
    }
  }

  WiFi.begin(ssid, password);

  int attempts = 0;
  int maxAttempts = 30;

  while (WiFi.status() != WL_CONNECTED && attempts < maxAttempts) {
    delay(1000);
    attempts++;

    if (displayAvailable && attempts % 5 == 0) {
      display.clearDisplay();
      display.setTextSize(1);
      display.setCursor(10, 20);
      display.println("Connecting...");
      display.setCursor(10, 35);
      display.print("Attempt: ");
      display.print(String(attempts).c_str());
      display.print("/");
      display.println(String(maxAttempts).c_str());
      display.display();
    }
  }

  Serial.println();

  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("WiFi Connected!");
    Serial.print("IP Address: ");
    Serial.println(WiFi.localIP());
    return true;
  } else {
    Serial.println("WiFi Connection Failed!");
    return false;
  }
}

// ========== Network Initialization ==========
void initNetwork() {
  netApplyHostname();   // before WiFiManager starts the station

  // Apply static IP if configured
  applyStaticIP();

  // Configure WiFiManager
  wifiManager.setConnectTimeout(30);
  wifiManager.setConfigPortalTimeout(180);
  wifiManager.setAPCallback(configModeCallback);
  wifiManager.setSaveConfigCallback(saveConfigCallback);
  wifiManager.setDebugOutput(false);

#if IMPROV_SETUP_ENABLED
  // Run the config portal non-blocking so we can pump the Improv-Serial
  // listener in parallel (the web-flasher "Configure WiFi" path). setup() still
  // blocks here until WiFi connects or the portal times out - see the loop
  // below - so the rest of boot behaves exactly as before.
  wifiManager.setConfigPortalBlocking(false);
#endif

  // A house has several access points of one name, and the SDK joins the first it hears, however far (seen 2026-12-26:
  // -60 dBm after one start, -76 and half the packets lost after another). These two only note it for WiFi.begin().
  // Not by esp_wifi_set_config() after an early WiFi.mode(): the radio then gave a counter, 0 1 2 3, for its CSI.
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
  WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
  bool connected = (strlen(AP_PASSWORD) > 0)
    ? wifiManager.autoConnect(AP_NAME, AP_PASSWORD)
    : wifiManager.autoConnect(AP_NAME);

#if IMPROV_SETUP_ENABLED
  if (!connected) {
    // autoConnect() started the captive portal (non-blocking). On genuinely
    // fresh devices (no stored SSID) also open an Improv-Serial window so a
    // browser that just flashed via the web flasher can push credentials over
    // USB. Returning users who only mistyped a password get the AP portal
    // alone - they need to fix what they typed, not a serial dialog over a
    // port that may not even be connected anymore.
    bool freshDevice = !wifiManager.getWiFiIsSaved();
    if (freshDevice) {
      improvSetupBegin(IMPROV_SETUP_WINDOW_MS);
    }

    while (!connected && wifiManager.getConfigPortalActive()) {
      // Service the captive portal (DNS + web server).
      if (wifiManager.process()) {
        connected = true;
        break;
      }
      // Service Improv-Serial. On success the library has already saved the
      // credentials and connected STA, so restart for a clean STA-only boot.
      if (freshDevice && improvSetupTick()) {
        Serial.println("Improv: credentials received, restarting");
        Serial.flush();
        delay(200);  // let the response reach the browser before reset
        ESP.restart();
      }
      delay(5);
    }
    improvSetupEnd();
  }
#endif

  if (!connected) {
    Serial.println("Failed to connect and hit timeout");
    if (displayAvailable) {
      display.clearDisplay();
      display.setCursor(10, 20);
      display.println("WiFi Timeout!");
      display.setCursor(10, 35);
      display.println("Restarting...");
      display.display();
    }
    delay(3000);
    ESP.restart();
  }

  Serial.println("WiFi Connected!");
  Serial.print("IP Address: ");
  Serial.println(WiFi.localIP());

  // Set WiFi TX power to maximum for better range
  WiFi.setTxPower(WIFI_POWER_19_5dBm);

  // Start UDP listener
  udp.begin(UDP_PORT);
  Serial.print("UDP listening on port ");
  Serial.println(UDP_PORT);

  // Start mDNS for app discovery
  initMDNS();
}

// ========== mDNS Service Discovery ==========
void initMDNS() {
  MDNS.end();  // Stop any previous mDNS instance
  if (MDNS.begin(settings.deviceName)) {
    MDNS.addService("http", "tcp", 80);
    MDNS.addServiceTxt("http", "tcp", "version", FIRMWARE_VERSION);
    MDNS.addServiceTxt("http", "tcp", "model", "AnimatedPixelClock");
    MDNS.addServiceTxt("http", "tcp", "mac", WiFi.macAddress().c_str());
    Serial.printf("mDNS started: %s.local\n", settings.deviceName);
  } else {
    Serial.println("mDNS failed to start");
  }
}

// ========== NTP Functions ==========
void applyTimezone() {
  // Configured servers, falling back to the compiled defaults. A blank
  // secondary is passed as nullptr so SNTP skips the slot.
  const char* ntp1 = strlen(settings.ntpServer1) > 0 ? settings.ntpServer1
                                                     : NTP_SERVER_PRIMARY;
  const char* ntp2 = strlen(settings.ntpServer2) > 0 ? settings.ntpServer2
                                                     : nullptr;

  // If timezone string is set, use automatic DST with configTzTime()
  if (strlen(settings.timezoneString) > 0) {
    configTzTime(settings.timezoneString, ntp1, ntp2);
    Serial.printf("Timezone set (automatic DST): %s\n", settings.timezoneString);
  }
  else {
    // Fallback: Try to map old GMT offset to default timezone
    const char* defaultTz = getDefaultTimezoneForOffset(settings.gmtOffset);
    if (defaultTz != nullptr) {
      configTzTime(defaultTz, ntp1, ntp2);
      Serial.printf("Auto-detected timezone: %s\n", defaultTz);
    }
    else {
      // Ultimate fallback: Manual offset without DST
      int gmtOffset_sec = settings.gmtOffset * 60;
      configTime(gmtOffset_sec, 0, ntp1, ntp2);
      Serial.printf("Manual offset (no DST): GMT%+d\n", settings.gmtOffset / 60);
    }
  }
  Serial.printf("NTP servers: %s, %s\n", ntp1, ntp2 ? ntp2 : "(none)");
}

void initNTP() {
  applyTimezone();
  ntpSynced = false;

#if !defined(BOOT_SCREEN_ENABLED)          // which says so itself
  if (displayAvailable) {
    display.clearDisplay();
    display.setTextSize(1);
    display.setCursor(10, 20);
    display.println("Syncing time...");
    display.display();
  }
#endif

  struct tm timeinfo;
  for (int i = 0; i < 30; i++) {
    if (getLocalTime(&timeinfo, 100)) {
      if (timeinfo.tm_year > 120) {
        ntpSynced = true;
        lastNtpSyncTime = millis();
        Serial.println("NTP time synchronized successfully");
        break;
      }
    }
    delay(100);
  }

  if (!ntpSynced) {
    Serial.println("NTP sync pending, will retry in background");
  }
}

// ========== Link Health ==========
// WiFi.status() stays WL_CONNECTED even when the stack moves no traffic at all,
// so the association record and a gateway ping decide instead.

#define NET_PROBE_RETRY_MS 60000UL
#define NET_REBOOT_AFTER_MS 360000UL

// The blind timer: how long the panel may be unreachable AND unable to find out
// why before it reboots. Deliberately far longer than NET_REBOOT_AFTER_MS,
// because the path that arms it has already caused one outage by acting too
// eagerly (see the comment at the `!sent` branch below). Fifteen minutes of a
// clock that is invisible on the network beats an hour of it.
#define NET_BLIND_REBOOT_MS 900000UL

static uint32_t netLastHttpMs = 0;
static uint32_t netLastTrafficMs = 0;
static uint32_t netBadSinceMs = 0;
static uint32_t netBlindSinceMs = 0;
static uint32_t netLastRecoverMs = 0;
static uint32_t netNextProbeMs = 0;
static uint32_t netHttpCount = 0;
static uint32_t netRecoverCount = 0;
static const char* netRecoverReason = "";
static int netPing = -1;                    // the socket of the round being asked
static bool netPingReplied = false;
static bool netPingDone = false;
static uint32_t netPingSent = 0;            // requests the socket actually took

static void netMarkAlive() {
  netLastTrafficMs = millis();
  netBadSinceMs = 0;
  netBlindSinceMs = 0;
}

// Arm, or keep armed, the blind timer: we cannot say whether the link works,
// and nothing has reached us. Deliberately separate from netBadSinceMs, which
// means "the gateway did not answer" - a claim this state cannot make.
static void netBlind(const char *why) {
  uint32_t now = millis();
  if (!netBlindSinceMs) {
    netBlindSinceMs = now ? now : 1;   // 0 is the disarmed value
    Serial.printf("Link blind (%s): cannot probe and nothing is arriving\n", why);
    return;
  }
  if (now - netBlindSinceMs > NET_BLIND_REBOOT_MS) {
    // Whose fault it is remains unknown, and that is the point: in this state
    // the panel is useless to everyone on the network, and a fresh boot is the
    // one action that reliably gets its buffers back. Confirmed needed on
    // 2026-09-21: the panel sat unreachable for over an hour, loop() running
    // and the clock still drawing on the wall, because both blind paths
    // returned without arming anything. resetReason came back POWERON, so the
    // six-minute backstop never fired once.
    Serial.printf("Link blind for %lu s (%s), restarting\n",
                  (unsigned long)((now - netBlindSinceMs) / 1000), why);
    Serial.flush();
    delay(100);
    ESP.restart();
  }
}

// Seconds the panel has been unable to tell whether its link works, 0 when it
// can. Exposed so the next diagnosis is a reading rather than an afternoon.
uint32_t netBlindSeconds() {
  return netBlindSinceMs ? (millis() - netBlindSinceMs) / 1000 : 0;
}

void netMarkHttp() {
  netHttpCount++;
  netLastHttpMs = millis();
  netMarkAlive();
}

void netMarkInbound() { netMarkAlive(); }
void netMarkOutboundOk() { netMarkAlive(); }

uint32_t netHttpServed() { return netHttpCount; }
uint32_t netSecsSinceHttp() { return netLastHttpMs ? (millis() - netLastHttpMs) / 1000 : 0; }

// The same in milliseconds, which is the scale a fetch has to decide on: the
// starters use it to stand aside for a browser that is mid-page. NET_HTTP_NEVER
// when nothing has asked yet, so "never" always reads as quiet.
uint32_t netMsSinceHttp() { return netLastHttpMs ? millis() - netLastHttpMs : NET_HTTP_NEVER; }
uint32_t netSecsSinceTraffic() { return (millis() - netLastTrafficMs) / 1000; }
uint32_t netRecoveryCount() { return netRecoverCount; }
const char* netLastRecoveryReason() { return netRecoverReason; }

// Three pings of the router from loop(), without a task. ESP-IDF's esp_ping makes a task with 3 KB of stack for every round, in
// the memory that is short at that very moment: on 2026-12-27 it could not be made while the agent was talking to Claude, and
// the watchdog of 2.20.2 took that for a dead link and cut the talk off.
static uint16_t netPingSeq = 0;
static uint8_t netPingAsked = 0;            // of this round
static uint32_t netPingAtMs = 0;            // the last one
static void netPingRelease() {
  if (netPing >= 0) close(netPing);
  netPing = -1;
}
static uint16_t netPingSum(const uint8_t *p, size_t n) {
  uint32_t sum = 0;
  for (size_t i = 0; i + 1 < n; i += 2) sum += (uint32_t)p[i] << 8 | p[i + 1];
  while (sum >> 16) sum = (sum & 0xFFFF) + (sum >> 16);
  return (uint16_t)~sum;
}
static void netPingTick() {
  if (netPing < 0 || netPingDone) return;
  uint8_t in[64];
  int n;
  while ((n = recv(netPing, in, sizeof in, MSG_DONTWAIT)) > 0) {      // the IP header, then an echo reply with our number
    const int h = (in[0] & 15) * 4;
    if (n >= h + 8 && in[h] == 0 && in[h + 4] == 0x4E && in[h + 5] == 0x53 && (uint16_t)(netPingSeq - (uint16_t)(in[h + 6] << 8 | in[h + 7])) < 3) {
      netPingReplied = netPingDone = true;
      return;
    }
  }
  const uint32_t now = millis();
  if (netPingAsked == 3) { if (now - netPingAtMs > 1000) netPingDone = true; return; }
  if (netPingAsked && now - netPingAtMs < 300) return;
  uint8_t out[24] = {8, 0, 0, 0, 0x4E, 0x53};
  netPingSeq++;
  out[6] = (uint8_t)(netPingSeq >> 8); out[7] = (uint8_t)netPingSeq;
  const uint16_t sum = netPingSum(out, sizeof out);
  out[2] = (uint8_t)(sum >> 8); out[3] = (uint8_t)sum;
  struct sockaddr_in to = {};
  to.sin_family = AF_INET;
  to.sin_addr.s_addr = (uint32_t)WiFi.gatewayIP();
  if (sendto(netPing, out, sizeof out, MSG_DONTWAIT, (struct sockaddr *)&to, sizeof to) == (int)sizeof out) netPingSent++;
  netPingAsked++;
  netPingAtMs = now;
}
static bool netStartProbe() {
  if (netPing >= 0 || !(uint32_t)WiFi.gatewayIP()) return false;
  netPing = socket(AF_INET, SOCK_RAW, IPPROTO_ICMP);
  if (netPing < 0) return false;
  netPingReplied = netPingDone = false;
  netPingSent = 0;
  netPingAsked = 0;
  return true;
}

static void netStory(const char *what);
static NetSuspect netSus;                // net_watch.h
#if defined(AGENT_TEST_HOST)
// The twin's fault of 2026-12-27: requests come in, the router's answers do not. Cured by a restart of the radio.
static bool netTestDeaf = false;
bool netTestAway = false;              // its own Wi-Fi is not to be used for what goes out
uint32_t netTestAnswers = 0;
void netTestDeafen(bool deaf) { netTestDeaf = deaf; netSus.raise(millis()); }
#endif
// Stopped and started, not unloaded. WiFi.mode(WIFI_OFF) gives Wi-Fi's buffers back and the next start asks for them again, 13 KB
// in whole pieces; with a station playing they were not to be had, and the panel stayed off the network for good (2.21.3,
// 2026-12-27, 21:20). A start that fails all the same leads to a restart of the panel: without it there is no way back.
static void netRadioRestart() {
  esp_wifi_disconnect();
  const esp_err_t stopped = esp_wifi_stop();
  delay(200);
  const esp_err_t started = stopped == ESP_OK ? esp_wifi_start() : stopped;
  if (started != ESP_OK) {
    char t[64];
    snprintf(t, sizeof t, "Wi-Fi не запускается, код %d: панель перезапускается", (int)started);
    netStory(t);
    Serial.println(t);
    Serial.flush();
    delay(500);
    ESP.restart();
  }
  WiFi.setSleep(false);
  esp_wifi_connect();
  netSus.restarted();
#if defined(AGENT_TEST_HOST)
  netTestDeaf = false;
#endif
}
// Full radio restart. WiFi.reconnect() alone does not recover this state.
static void netRecover(const char* why) {
  uint32_t now = millis();
  if (!netBadSinceMs) netBadSinceMs = now;
  if (now - netBadSinceMs > NET_REBOOT_AFTER_MS) {
    Serial.printf("Link dead (%s) despite recovery, restarting\n", why);
    Serial.flush();
    delay(100);
    ESP.restart();
  }

  netPingRelease();
  netStory((String("связь потеряна, Wi-Fi перезапускается: ") + why).c_str());
  netRecoverReason = why;
  netRecoverCount++;
  netLastRecoverMs = now;
  netNextProbeMs = now + NET_PROBE_RETRY_MS;
  netLastTrafficMs = now;

  Serial.printf("Link recovery (%s): restarting WiFi\n", why);
  netRadioRestart();

  wifiConnected = false;
  wifiDisconnectTime = now;  // makes the reconnect branch re-init UDP and mDNS
}

// The Wi-Fi task asked for a buffer and there was none: for two minutes after that the link is looked at closely. Without it a
// radio that ran dry stood dead for minutes, up to fifteen, with the picture running (2026-12-27, three times in a morning).
extern uint32_t allocFailCount(); extern const char *allocFailLastTask();   // main.cpp
// When and why the network was lost, on the card: it is there after the plug has been pulled.
static void netStory(const char *what) {
#if defined(AGENT_ENABLED)
  if (!sdCardIn()) return;
  char t[24] = "?", line[220];
  const time_t at = time(nullptr);
  struct tm l;
  if (at > 1700000000) { localtime_r(&at, &l); strftime(t, sizeof t, "%Y-%m-%d %H:%M:%S", &l); }
  const uint32_t caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT;
  const int n = snprintf(line, sizeof line, "%s  %s; для Wi-Fi %u байт, меньше всего %u, отказов %u, панель работает %u с, сигнал %d\n", t, what,
                         (unsigned)heap_caps_get_free_size(caps), (unsigned)heap_caps_get_minimum_free_size(caps), (unsigned)allocFailCount(), (unsigned)(millis() / 1000), (int)WiFi.RSSI());
  if (n > 0) sdFileAppend("/journal/net.txt", (const uint8_t *)line, min((size_t)n, sizeof line - 1));
#endif
}
// Which access point the panel is on, and how often it came and went: for /api/info, where the monitor on the owner's Raspberry reads
// it. The events come on the Wi-Fi library's own task and leave numbers only.
static volatile uint32_t s_joins = 0, s_drops = 0;
static volatile uint8_t s_dropWhy = 0;
static uint8_t s_ap[6] = {};
static uint32_t s_moves = 0;
static void netApWatch(const uint8_t *ap, int channel) {
  static bool listening = false;
  if (!listening) {
    listening = true;
    s_joins = 1;                              // it is on one already
    WiFi.onEvent([](arduino_event_id_t, arduino_event_info_t) { s_joins = s_joins + 1; }, ARDUINO_EVENT_WIFI_STA_CONNECTED);
    WiFi.onEvent([](arduino_event_id_t, arduino_event_info_t i) { s_drops = s_drops + 1; s_dropWhy = i.wifi_sta_disconnected.reason; }, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
  }
  if (!memcmp(s_ap, ap, 6)) return;
  static const uint8_t none[6] = {};
  char t[90];
  snprintf(t, sizeof t, "точка Wi-Fi ..%02x:%02x:%02x, канал %d", ap[3], ap[4], ap[5], channel);
  if (memcmp(s_ap, none, 6)) { s_moves++; netStory(t); }
  dbgLogf("[net] %s\n", t);
  memcpy(s_ap, ap, 6);
}
void netApJson(JsonObject o) {
  char t[12];
  snprintf(t, sizeof t, "%02x:%02x:%02x", s_ap[3], s_ap[4], s_ap[5]);      // the end of it is enough to tell them apart
  o["ap"] = t; o["channel"] = WiFi.channel(); o["joins"] = s_joins; o["drops"] = s_drops; o["dropWhy"] = s_dropWhy; o["moves"] = s_moves;
}
static bool netSuspect(uint32_t now) {
  static uint32_t seen = 0, toldMs = 0;
  const uint32_t n = allocFailCount();
  if (n != seen) {
    seen = n;
    if (!strcmp(allocFailLastTask(), "wifi")) {
      if (!netSus.sinceMs) netNextProbeMs = now;
      netSus.raise(now);
      if (!toldMs || now - toldMs > 60000) { toldMs = now | 1; netStory("Wi-Fi не получил память"); }
    }
  }
  return netSus.active(now);
}

static void netHealthTick() {
  uint32_t now = millis();
  const bool suspect = netSuspect(now);
  const uint32_t retryMs = suspect ? NET_SUSPECT_ROUND_MS : NET_CALM_ROUND_MS;
  if (!netLastTrafficMs) netLastTrafficMs = now;
  bool cooling = netLastRecoverMs && (now - netLastRecoverMs) < NET_PROBE_RETRY_MS;   // 0: never yet

  wifi_ap_record_t ap;
  if (esp_wifi_sta_get_ap_info(&ap) != ESP_OK) {
    if (!cooling) netRecover("no AP association");
    return;
  }
  netApWatch(ap.bssid, ap.primary);

  if (netPing >= 0) {
    netPingTick();
    if (!netPingDone) return;
    bool replied = netPingReplied;
#if defined(AGENT_TEST_HOST)
    if (replied) netTestAnswers++;
    if (netTestDeaf) replied = false;
#endif
    netPingRelease();
    netNextProbeMs = now + retryMs;
    const uint32_t sent = netPingSent;
    // On 2026-12-27 at 19:00 nothing had been refused memory, so nothing was suspected, and the panel was away for 100 s: the
    // old rule asked the router only after two minutes of silence. A ping of 24 bytes is asked for all the time now.
    if (!replied) netSus.raise(now);
    if (netSus.round(replied) && !cooling) { netRecover(sent ? "no answer after a shortage of memory" : "nothing leaves the board"); return; }
    if (replied) {
      netMarkAlive();
    } else if (!sent) {
      // Nothing left the board: the probe failed on this side, not out there.
      // Measured on the panel 2026-09-20 - "ping_sock: send error=0" three
      // times, then this watchdog restarted a Wi-Fi link that was working, and
      // the panel was unreachable for minutes. The cause was on the line above
      // it in the log: the Wi-Fi task could not get its 1,626 B buffer. Counting
      // that as "gateway unreachable" made this watchdog the outage it exists
      // to prevent. Try again later; do not count it, and never restart the
      // radio on it.
      //
      // What that reasoning missed, and what 2026-09-21 cost: declining to
      // blame the gateway is right, but declining to notice anything at all
      // left the panel with no way out. netBadSinceMs is set only inside
      // netRecover(), so a board that can never raise a probe can never count
      // a failure, never recover, and never reach the six-minute reboot. It
      // sits there, drawing the clock, invisible. Hence the blind timer, which
      // makes no claim about the gateway.
      Serial.println("Link probe could not be sent (no buffer): not counted against the gateway");
      netBlind("probe not sent");
      // The round REPEATING is another matter: netSus counts those, above.
    }
    return;
  }

  if ((int32_t)(now - netNextProbeMs) < 0) return;
  netNextProbeMs = now + retryMs;
  // The other blind path: the question itself could not be asked. That says something of the memory and nothing of the link,
  // so it is never counted for a restart; the blind timer has the last word.
  if (!netStartProbe()) {
    netBlind("probe session not created");
  }
}

// A page sent into a dead link holds loop() for 10 to 14 s, and one after another they kept the watchdog from its pings: the panel was
// away for 116 s at 20:37 on 2026-12-27, the picture still. While an answer is awaited the browser waits: 0.1 s as a rule.
bool netAsking() { return WiFi.status() == WL_CONNECTED && (netPing >= 0 || netSus.silent); }
bool netLinkGood() {
#if defined(AGENT_TEST_HOST)
  if (netTestAway) return false;
#endif
  return WiFi.status() == WL_CONNECTED && !netSus.silent;
}
bool netWayOut() { return WiFi.status() == WL_CONNECTED || pipeCan(); }

// ========== WiFi Reconnection Handling ==========
// Reconnection interval in milliseconds (try every 30 seconds)
#define WIFI_RECONNECT_INTERVAL 30000

void handleWiFiReconnection() {
  static unsigned long lastReconnectAttempt = 0;

  if (WiFi.status() != WL_CONNECTED) {
    // Update global flag for icon display
    wifiConnected = false;
    metricData.online = false;

    static uint32_t offRestartMs = 0;      // the last whole restart, or when the link was lost
    if (wifiDisconnectTime == 0) {
      wifiDisconnectTime = millis();
      offRestartMs = millis();
      netStory("точка доступа потеряна");
      Serial.println("WiFi disconnected");
    }

    // Periodic reconnection attempt every 30 seconds
    unsigned long currentMillis = millis();
    if (offRestartMs - wifiDisconnectTime > 0x7FFFFFFFUL) offRestartMs = wifiDisconnectTime;   // netRecover() set a newer one
    if (netOffRestartDue(currentMillis, offRestartMs)) {
      // No reboot from here: with the router off the clock and the music go on.
      offRestartMs = lastReconnectAttempt = currentMillis;
      netStory("точки доступа всё нет, Wi-Fi перезапускается целиком");
      netRadioRestart();
    } else if (currentMillis - lastReconnectAttempt > WIFI_RECONNECT_INTERVAL) {
      Serial.println("Attempting WiFi reconnection...");
      WiFi.reconnect();
      lastReconnectAttempt = currentMillis;
    }

    // NOTE: Auto-reboot removed - device continues as clock-only
    // NOTE: Display drawing removed - clock functions show small icon instead
  } else {
    // WiFi is connected
    wifiConnected = true;

    if (wifiDisconnectTime != 0) {
      Serial.println("WiFi reconnected successfully!");
      netStory("связь вернулась");
      Serial.print("IP Address: ");
      Serial.println(WiFi.localIP());
      wifiDisconnectTime = 0;
      ntpSynced = false;  // Force NTP resync after reconnection
      applyTimezone();    // Restart SNTP client and reapply timezone
      udp.stop();         // Re-initialize UDP socket (old fd is stale)
      udp.begin(UDP_PORT);
      initMDNS();         // Re-register mDNS after reconnection
      netMarkOutboundOk();
    }

    netHealthTick();
  }
}

// ========== UDP Packet Handling ==========
static PSRAM_ARRAY(char, s_udpBuffer, [2048]);   // PSRAM, allocated at boot (util/psram_state.h)
void handleUDP() {
  int packetSize = udp.parsePacket();
  if (packetSize) {
    netMarkInbound();
    char (&buffer)[2048] = s_udpBuffer;

    // Check size BEFORE reading to avoid processing truncated data
    if (packetSize > (int)sizeof(buffer) - 1) {
      Serial.printf("ERROR: Packet %d bytes exceeds buffer %d bytes, discarding.\n",
                    packetSize, (int)sizeof(buffer));
      udp.flush();
      return;  // Don't update lastReceived for bad packets
    }

    int len = udp.read(buffer, sizeof(buffer) - 1);
    if (len > 0) {
      buffer[len] = '\0';

      // Binary spectrum packets ("FFT1" + 32 bands) arrive at ~25 Hz - take
      // the fast path with no JSON parse and no serial logging. They do NOT
      // touch lastReceived/online: stats freshness stays truthful.
#if defined(AUDIO_MIC_ENABLED)
      // When the microphones own the visualizer a PC spectrum packet is
      // consumed here and dropped, never parsed as stats.
      if (len >= VIZ_PACKET_LEN && memcmp(buffer, "FFT1", 4) == 0 && !audioAcceptPcPacket()) {
        return;
      }
#endif
      if (vizIngest((const uint8_t*)buffer, len)) {
        return;
      }

      Serial.print("UDP packet: ");
      Serial.print(packetSize);
      Serial.print(" bytes, read: ");
      Serial.print(len);
      Serial.println(" bytes");

      // Only a packet that actually parsed proves the PC is alive.
      if (parseStats(buffer)) lastReceived = millis();
    }
  }
}

// ========== Stats Parsing ==========
void parseStatsV2(JsonDocument& doc) {
  // Parse status code (1=OK, 2=API error, 3=LHM not running, etc.)
  uint8_t newStatus = doc["status"] | STATUS_OK;

  if (newStatus != metricData.status) {
    // Status changed - log it
    switch (newStatus) {
      case STATUS_OK:
        Serial.println("Status: LHM OK");
        break;
      case STATUS_API_ERROR:
        Serial.println("Status: LHM API error - check REST API");
        break;
      case STATUS_LHM_NOT_RUNNING:
        Serial.println("Status: LHM not running!");
        break;
      case STATUS_LHM_STARTING:
        Serial.println("Status: LHM starting up...");
        break;
      default:
        Serial.printf("Status: Unknown error (%d)\n", newStatus);
        break;
    }
  }
  metricData.status = newStatus;

  const char* ts = doc["timestamp"];
  if (newStatus == STATUS_OK && ts && strlen(ts) > 0) {
    // Only stamp "Last OK" when status is healthy. Otherwise psutil metrics
    // (CPU/RAM/Disk) still send a fresh timestamp while LHM is down, which
    // would make the error screen's "Last OK" track the current time.
    strncpy(metricData.timestamp, ts, 5);
    metricData.timestamp[5] = '\0';
  } else if (!(ts && strlen(ts) > 0)) {
    // Empty timestamp signals stale data from Python script (LHM may be down)
    // Keep the previous timestamp - don't overwrite with empty
    Serial.println("Warning: Empty timestamp received (LHM may be recovering)");
  }

  JsonArray metricsArray = doc["metrics"];
  metricData.count = 0;

  for (JsonObject metricObj : metricsArray) {
    if (metricData.count >= MAX_METRICS) break;

    Metric& m = metricData.metrics[metricData.count];

    m.id = metricObj["id"] | 0;

    const char* name = metricObj["name"];
    if (name) {
      strncpy(m.name, name, METRIC_NAME_LEN - 1);
      m.name[METRIC_NAME_LEN - 1] = '\0';
      trimTrailingSpaces(m.name);
    }

    const char* unit = metricObj["unit"];
    if (unit) {
      strncpy(m.unit, unit, METRIC_UNIT_LEN - 1);
      m.unit[METRIC_UNIT_LEN - 1] = '\0';
    }

    m.value = metricObj["value"] | 0;

    if (m.id > 0 && m.id <= MAX_METRICS) {
      bool nameMatches = (settings.metricNames[m.id - 1][0] == '\0' ||
                          strcmp(settings.metricNames[m.id - 1], m.name) == 0);

      if (nameMatches) {
        if (settings.metricLabels[m.id - 1][0] != '\0') {
          strncpy(m.label, settings.metricLabels[m.id - 1], METRIC_NAME_LEN - 1);
          m.label[METRIC_NAME_LEN - 1] = '\0';
        } else {
          strncpy(m.label, m.name, METRIC_NAME_LEN - 1);
          m.label[METRIC_NAME_LEN - 1] = '\0';
        }

        m.displayOrder = settings.metricOrder[m.id - 1];
        m.companionId = settings.metricCompanions[m.id - 1];
        m.position = settings.metricPositions[m.id - 1];
        m.barPosition = settings.metricBarPositions[m.id - 1];
        m.barMin = settings.metricBarMin[m.id - 1];
        m.barMax = settings.metricBarMax[m.id - 1];
        m.barWidth = settings.metricBarWidths[m.id - 1];
        m.barOffsetX = settings.metricBarOffsets[m.id - 1];

        strncpy(settings.metricNames[m.id - 1], m.name, METRIC_NAME_LEN - 1);
        settings.metricNames[m.id - 1][METRIC_NAME_LEN - 1] = '\0';
      } else {
        Serial.printf("Metric ID %d name changed: '%s' -> '%s', using defaults\n",
                      m.id, settings.metricNames[m.id - 1], m.name);

        strncpy(m.label, m.name, METRIC_NAME_LEN - 1);
        m.label[METRIC_NAME_LEN - 1] = '\0';
        m.displayOrder = metricData.count;
        m.companionId = 0;
        m.position = 255;
        m.barPosition = 255;
        m.barMin = 0;
        m.barMax = 100;
        m.barWidth = 60;
        m.barOffsetX = 0;

        strncpy(settings.metricNames[m.id - 1], m.name, METRIC_NAME_LEN - 1);
        settings.metricNames[m.id - 1][METRIC_NAME_LEN - 1] = '\0';
        settings.metricLabels[m.id - 1][0] = '\0';
      }
    } else {
      strncpy(m.label, m.name, METRIC_NAME_LEN - 1);
      m.label[METRIC_NAME_LEN - 1] = '\0';
      m.displayOrder = metricData.count;
      m.companionId = 0;
      m.position = 255;
      m.barPosition = 255;
      m.barMin = 0;
      m.barMax = 100;
      m.barWidth = 60;
      m.barOffsetX = 0;
    }

    metricData.count++;
  }

  metricData.online = true;

  Serial.print("Received ");
  Serial.print(metricData.count);
  Serial.print(" metrics, ");
  int visibleCount = 0;
  for (int i = 0; i < metricData.count; i++) {
    if (metricData.metrics[i].position != 255) visibleCount++;
  }
  Serial.print(visibleCount);
  Serial.println(" visible (position assigned)");
}

bool parseStats(const char* json) {
  JsonDocument doc;
  DeserializationError error = deserializeJson(doc, json);

  if (error) {
    Serial.print("JSON parse error: ");
    Serial.println(error.c_str());
    return false;
  }

  parseStatsV2(doc);
  return true;
}

// ========== Display Status Screens ==========
void displaySetupInstructions() {
  display.clearDisplay();
  display.setTextSize(1);

  display.setCursor(20, 0);
  display.println("WiFi Setup");
  display.drawLine(0, 10, 128, 10, DISPLAY_WHITE);

  display.setCursor(0, 14);
  display.println("1.Connect to WiFi:");

  display.setCursor(0, 26);
  display.print("  ");
  display.println(AP_NAME);

  display.setCursor(0, 38);
  if (strlen(AP_PASSWORD) > 0) {
    display.print("  Pass: ");
    display.println(AP_PASSWORD);
  } else {
    display.println("  (no password)");
  }

  display.setCursor(0, 50);
  display.println("2.Open 192.168.4.1");

  display.display();
}

#if QR_SETUP_ENABLED
void displayQRCodeSetup() {
  // WiFi QR format: open AP uses T:nopass, secured uses T:WPA
  char qrData[80];
  if (strlen(AP_PASSWORD) > 0) {
    snprintf(qrData, sizeof(qrData), "WIFI:T:WPA;S:%s;P:%s;;", AP_NAME, AP_PASSWORD);
  } else {
    snprintf(qrData, sizeof(qrData), "WIFI:T:nopass;S:%s;;", AP_NAME);
  }

  // QR Version 3 = 29x29 modules, fits 53 alphanumeric chars with ECC_LOW
  QRCode qrcode;
  uint8_t qrcodeBytes[qrcode_getBufferSize(3)];
  qrcode_initText(&qrcode, qrcodeBytes, 3, ECC_LOW, qrData);

  display.clearDisplay();

  // Layout: text on left, QR code on right
  // QR: 29x29 modules * 2px = 58x58 pixels, right-aligned, vertically centered
  const uint8_t qrSize = qrcode.size;       // 29 for Version 3
  const uint8_t pixelSize = 2;              // 2x2 pixels per module
  const uint8_t qrDisplaySize = qrSize * pixelSize;  // 58 pixels
  const uint8_t qrX = SCREEN_WIDTH - qrDisplaySize - 1;  // right side with 1px margin
  const uint8_t qrY = (SCREEN_HEIGHT - qrDisplaySize) / 2;  // vertically centered

  // Draw QR code
  for (uint8_t y = 0; y < qrSize; y++) {
    for (uint8_t x = 0; x < qrSize; x++) {
      if (qrcode_getModule(&qrcode, x, y)) {
        display.fillRect(qrX + (x * pixelSize), qrY + (y * pixelSize),
                         pixelSize, pixelSize, DISPLAY_WHITE);
      }
    }
  }

  // Text labels on the left side (68px available, ~11 chars at 6px each)
  display.setTextSize(1);
  display.setCursor(0, 4);
  display.println("Scan QR");
  display.setCursor(0, 14);
  display.println("to join");
  display.setCursor(0, 24);
  display.println("WiFi");

  display.setCursor(0, 42);
  display.println("Open:");
  display.setCursor(0, 52);
  display.println("192.168.4.1");

  display.display();
}
#endif

void displayConnecting() {
#if defined(BOOT_SCREEN_ENABLED)
  bootStep("CONNECTING TO WIFI");
  return;
#endif
  display.clearDisplay();
  display.setTextSize(1);
  display.setCursor(20, 25);
  display.println("Connecting to");
  display.setCursor(30, 40);
  display.println("WiFi...");
  display.display();
}

void displayConnected() {
  display.clearDisplay();
  display.setTextSize(1);

  display.setCursor(25, 4);
  display.println("Connected!");

  display.setCursor(8, 18);
  display.println("IP (for Python):");

  String ip = WiFi.localIP().toString();
  int ip_width = ip.length() * 6;
  int ip_x = (SCREEN_WIDTH - ip_width) / 2;
  display.setCursor(ip_x, 30);
  display.println(ip.c_str());

  display.drawLine(0, 42, 128, 42, DISPLAY_WHITE);

  display.setCursor(4, 48);
  display.println("Open IP in browser");
  display.setCursor(12, 56);
  display.println("to change settings");

  display.display();
}

void displayErrorStatus(uint8_t status) {
  display.clearDisplay();
  display.setTextSize(1);

  // Header with warning
  display.setCursor(30, 0);
  display.println("PC MONITOR");
  display.drawLine(0, 10, 128, 10, DISPLAY_WHITE);

  // Status icon (exclamation mark in box)
  display.drawRect(4, 16, 20, 20, DISPLAY_WHITE);
  display.setTextSize(2);
  display.setCursor(10, 18);
  display.print("!");
  display.setTextSize(1);

  // Status message
  display.setCursor(30, 18);
  switch (status) {
    case STATUS_API_ERROR:
      display.println("LHM API Error");
      display.setCursor(30, 28);
      display.println("Check REST API");
      break;
    case STATUS_LHM_NOT_RUNNING:
      display.println("LHM Not Running");
      display.setCursor(30, 28);
      display.println("Start LHM app");
      break;
    case STATUS_LHM_STARTING:
      display.println("LHM Starting");
      display.setCursor(30, 28);
      display.println("Please wait...");
      break;
    default:
      display.println("Unknown Error");
      display.setCursor(30, 28);
      display.print("Code: ");
      display.println(status);
      break;
  }

  display.drawLine(0, 42, 128, 42, DISPLAY_WHITE);

  // Show timestamp if available
  if (metricData.timestamp[0] != '\0') {
    display.setCursor(4, 48);
    display.print("Last OK: ");
    display.println(metricData.timestamp);
  }

  // Show IP for reference
  display.setCursor(4, 56);
  display.print("IP: ");
  display.println(WiFi.localIP().toString().c_str());

  display.display();
}
