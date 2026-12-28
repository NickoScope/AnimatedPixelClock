/*
 * AnimatedPixelClock - Web Server Module
 *
 * Web server handlers for configuration interface.
 * Extracted from PCMonitor_WifiPortal.cpp
 */

#include "web.h"
#include "upload_route.h"
#include "../board/board_i2c.h"
#include "../util/psram_state.h"

#include "../net/net_broker.h"
#include "../config/config.h"
#include "../config/settings.h"
#include "../network/network.h"
#include "../utils/utils.h"
#include "../utils/crash_report.h"
#include "../clocks/clocks.h"
#include "../display/display.h"
#include "../ambient/ambient.h"
#include "../ambient/anim_store.h"
#include "../notify/notify.h"
#include "../timezones.h"
#include "../viz/visualizer.h"
#include "../weather/weather.h"
#include "../climate/climate_model.h"
#include "../presence/presence_model.h"   // the presence settings' bounds, in every build
#if defined(CLIMATE_ENABLED)
#include "../rtc/board_rtc.h"
#include "../night/night_clock.h"
#include "../climate/climate.h"
#endif
#if defined(IR_ENABLED)
#include "../ir/ir.h"
#endif
#if defined(SKY_ENABLED)
#include "../sky/sky.h"
#endif
#if defined(TRANSIT_ENABLED)
#include "../transit/transitions.h"
#endif
#if defined(PANEL_LUA_ENABLED)
#include "../panel_lua/panel_lua.h"
#endif
#if defined(PRESENCE_ENABLED)
#include "../presence/presence.h"
#endif
#include "lang_js.h"
#include "web_assets.h"   // the portal as gzip: page, style, script, icon, Panel group
#include "web_panel.h"
#if defined(CONTROL_ENCODER_ENABLED)
static void handlePanelCss();
static void handlePanelJs();
#endif
#include <WebServer.h>
#include <Update.h>
#include <LittleFS.h>
#include <ArduinoJson.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <esp_task_wdt.h>
#include <lwip/sockets.h>
#include <errno.h>
#include <esp_system.h>
#include <esp_heap_caps.h>
#include <esp_ota_ops.h>     // the running partition and its app descriptor: GET /api/firmware/image
#include <nvs.h>
#if defined(AGENT_ENABLED)
#include "../agent/agent.h"
#include "../link/link.h"
#include "../link/sense_image.h"
#endif
#include <esp_partition.h>
#include "../clocks/cycle_config.h"
#if defined(SYNC_EVENTS_ENABLED)
#include "../sync/sync_events.h"
#endif
#include "../network/net_watch.h"
#include "../net/in_flight.h"
#include "../health/black_box.h"
#include "web_heap_backoff.h"
#include "../network/net_lock.h"
#include "../network/net_turns.h"
#include "../debug/dbg_log.h"
static String lastAnimationError;
static bool writeAllGuarded(int sock, const char* data, size_t len, uint32_t totalDeadline);
static void sendJsonGuarded(int code, const String& json);
static void sendBytesGuarded(int code, const char* contentType, const char* data, size_t len);
static bool webRefuseBig();   // the radio's back-off: web_heap_backoff.h
bool webBusyRefuse();         // the same door, for src/web/web_panel.cpp
static void handleFirmwareImage();   // GET|HEAD /api/firmware/image

// GET|HEAD /api/firmware/image exists only in a build with no Wi-Fi password
// compiled in. HARDCODED_WIFI_PASSWORD (user_config.h, or a -D flag) sits in
// the image as plain text, and this route hands the image to anyone on the
// network who sends one header - a guard against a browser, not against a
// person. sizeof of the literal: "" is 1, any password more. A pointer in its
// place is 4 and leaves the route out too, which is the safe way round. A
// compile-time constant, so where it is false the route's registration is dead
// code and handleFirmwareImage is never emitted (checked 2026-09-30: a build
// with -DHARDCODED_WIFI_SSID and -DHARDCODED_WIFI_PASSWORD has the password in
// its image and neither "/api/firmware/image" nor the handler's symbol).
// The setup access point's AP_PASSWORD (user_config.h:26) sits in the image as plain text too,
// when one is set; it is empty today (the integration session's note, 2026-09-30).
static constexpr bool kFirmwareImageRoute = sizeof(HARDCODED_WIFI_PASSWORD) == 1 && sizeof(AP_PASSWORD) == 1;

// Set when an OTA file part starts; the done handler restarts only after one.
static bool s_otaSeen = false;
// Set when that part came from another site's page (webOriginForeign): nothing
// is written, and the done handler answers 403. multipart/form-data needs no
// CORS preflight, so without this any page open in a browser on the network
// could flash the panel (the 2026-09-30 gate audit, from the upstream code).
static bool s_otaRefused = false;
static bool s_otaSense = false, s_otaLooked = false;   // the file begins with the Sense's firmware; its first bytes were looked at

// JSON documents built for a response come from PSRAM when there is some.
// Internal SRAM is the scarce heap on this board - the HUB75 buffers and lwip
// live in it and /api/info has shown its low-water mark near 16 KB - and a
// response is built, sent and freed within one request. web_panel.cpp's routes
// use it too (web_panel.h).
class WebJsonAllocator : public ArduinoJson::Allocator {
 public:
  void *allocate(size_t n) override {
    void *p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return p ? p : heap_caps_malloc(n, MALLOC_CAP_8BIT);
  }
  void deallocate(void *p) override { heap_caps_free(p); }
  void *reallocate(void *p, size_t n) override {
    void *q = heap_caps_realloc(p, n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return q ? q : heap_caps_realloc(p, n, MALLOC_CAP_8BIT);
  }
};

// Serialise a document straight into PSRAM and send it from there, instead of
// through a String. Both the document's blocks and a String's repeated reallocs
// are under CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL (4096) in this build, so they
// come out of the internal heap - the one the radio needs, on routes a browser
// polls without pause and which are never held back. /api/portal already did
// this by hand (handlePortalValues); this is the same, named once.
static void sendDocFromPsram(JsonDocument &doc, int code = 200) {
  const size_t n = measureJson(doc);
  char *buf = (char *)heap_caps_malloc(n + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  // No falling back to the internal heap for a large body: MALLOC_CAP_8BIT
  // alone takes internal first, which is the heap this whole change exists to
  // protect. A small reply may still come from there.
  if (!buf && n <= 2048) buf = (char *)heap_caps_malloc(n + 1, MALLOC_CAP_8BIT);
  if (!buf) {
    static const char kOom[] = "{\"error\":\"out of memory\"}";
    sendJsonBytesGuarded(503, kOom, sizeof kOom - 1);   // no String: we have just run out
    return;
  }
  serializeJson(doc, buf, n + 1);
  sendJsonBytesGuarded(code, buf, n);
  heap_caps_free(buf);
}

#if defined(IR_ENABLED)
// The Remote card's one reply: the table of buttons and the functions on offer.
static void sendIrTable() {
  JsonDocument doc(webJsonAllocator());
  irDetailJson(doc.to<JsonObject>());
  doc["success"] = true;
  sendDocFromPsram(doc);
}
static void irBad(const char *why) {
  server.send(strncmp(why, "refused", 7) == 0 ? 403 : 400, "application/json",
              String("{\"success\":false,\"error\":\"") + why + "\"}");
}
#endif

ArduinoJson::Allocator *webJsonAllocator() {
  static WebJsonAllocator alloc;
  return &alloc;
}

// ========== Web Server Object ==========
// `server` itself: paced_server.cpp

// Runtime mode override flags (defined in main.cpp)
extern bool httpForceClock;
extern bool httpForceAmbient;
extern bool httpForceViz;
#if defined(AUDIO_MIC_ENABLED)
#include "../audio/audio_mic.h"
#endif

// ========== Web Server Setup ==========
static uint32_t runningFirmwareBytes = 0;

// Remembers the URI of the request being handled, for loop()'s slow-request line:
// WebServer clears uri() by the time handleClient() returns. Registered first,
// it is asked about every request and never takes one.
class UriRecorder : public RequestHandler {
public:
  bool canHandle(HTTPMethod method, String uri) override {
    (void)method;
    strncpy(last, uri.c_str(), sizeof(last) - 1);
    last[sizeof(last) - 1] = '\0';
    count++;
    return false;
  }
  char last[64] = "";
  uint32_t count = 0;                        // requests seen: the twin's sync reads who wrote (sync_events.h)
};
static UriRecorder s_uriRecorder;
const char *webLastUri() { return s_uriRecorder.last; }
uint32_t webRequestCount() { return s_uriRecorder.count; }

void webSendPage(const char *page) {
  for (const uint32_t t0 = millis(); heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT) < 12300 && millis() - t0 < 300;) delay(5);
  server.send_P(200, "text/html; charset=utf-8", page);
}

static void handleLang();
void setupWebServer() {
 server.addHandler(&s_uriRecorder);   // first, so it sees every request
 // WebServer keeps only the request headers it is told to collect, in one list
 // that each call replaces: If-None-Match for the page, Content-Type for the
 // Panel routes' readBody(), Origin for the two routes that accept executable
 // code (web_panel.cpp, originIsForeign). A header not in this list reads as
 // absent, and a guard that asks for one that was never collected is a guard
 // that never fires - which is how the Origin check shipped doing nothing.
 // X-Twin-Sync is GET|HEAD /api/firmware/image's door (handleFirmwareImage).
 static const char* kHeaders[] = {"If-None-Match", "Content-Type", "Origin", "X-Twin-Sync", "X-Agent-Pin"};
 server.collectHeaders(kHeaders, sizeof(kHeaders) / sizeof(kHeaders[0]));
 // Arduino's getSketchSize verifies the entire flash image. Cache it before
 // rendering starts, never repeat it in the five-second /api/info poll.
 runningFirmwareBytes = ESP.getSketchSize();
 server.on("/", handleRoot);
 server.on("/api/portal", HTTP_GET, handlePortalValues);   // the page's values
 server.on("/portal.css", HTTP_GET, handlePortalCss);
 server.on("/portal.js", HTTP_GET, handlePortalJs);
 server.on("/lang.js", HTTP_GET, handleLang);
 server.on("/favicon.svg", HTTP_GET, handleFavicon);
 server.on("/favicon.ico", HTTP_GET, handleFavicon);
#if defined(CONTROL_ENCODER_ENABLED)
 server.on("/panel.css", HTTP_GET, handlePanelCss);
 server.on("/panel.js", HTTP_GET, handlePanelJs);
#endif
 server.on("/save", HTTP_POST, handleSave);
 // POST only, with {"confirm":"factory-reset"} and from this panel's own page
 // (handleReset). It was on every method: a GET wiped the settings and Wi-Fi,
 // so one <img src=".../reset"> on any page open in a browser on this network
 // reset the panel (found by the functional test, 2026-09-30). A GET now only
 // says how.
 server.on("/reset", HTTP_POST, handleReset);
 server.on("/reset", HTTP_GET, []() {
   server.send(405, "text/plain", "Factory reset is a POST from the portal's Firmware page.\n");
 });
 server.on("/metrics", handleMetricsAPI);
 server.on("/api/info", HTTP_GET, handleDeviceInfo);
 server.on("/api/diagnostics", HTTP_GET, handleDeviceInfo);
 // The panel's log over the network, off by default (src/debug/dbg_log.h).
 // GET /api/log?since=N      the bytes after N, at most DBG_LOG_READ_MAX
 // GET /api/log?on=1 | on=0  the switch, remembered in NVS
 // It is never held back by the radio's back-off: a read is capped small on
 // purpose, because the log has to stay readable exactly when things are bad.
 server.on("/api/log", HTTP_GET, []() {
   netMarkHttp();
   if (server.hasArg("on")) {
     const String v = server.arg("on");
     if (v != "0" && v != "1") { sendJsonGuarded(400, "{\"error\":\"on: 0 or 1\"}"); return; }
     dbgLogSetEnabled(v == "1");
   }
   if (server.hasArg("clear")) dbgLogClear();
   char head[192];
   const uint32_t since = (uint32_t)strtoul(server.arg("since").c_str(), nullptr, 10);
   char *out = dbgLogReadBuf();   // PSRAM, carved from the log's own block
   uint32_t from = 0;
   const uint32_t n = (dbgLogEnabled() && out) ? dbgLogRead(since, out, DBG_LOG_READ_MAX, &from) : 0;
   snprintf(head, sizeof head, "%u", (unsigned)from);
   server.sendHeader("X-Log-From", head);
   snprintf(head, sizeof head, "%u", (unsigned)dbgLogSeq());
   server.sendHeader("X-Log-Seq", head);
   snprintf(head, sizeof head, "%u", (unsigned)dbgLogDropped());
   server.sendHeader("X-Log-Dropped", head);
   // The body's length in BYTES. A reader must not measure it in JavaScript
   // string units: one non-ASCII byte and the cursor is wrong for ever.
   snprintf(head, sizeof head, "%u", (unsigned)n);
   server.sendHeader("X-Log-Bytes", head);
   server.sendHeader("X-Log-On", dbgLogEnabled() ? "1" : "0");
   server.sendHeader("Cache-Control", "no-store");
   sendBytesGuarded(200, "text/plain; charset=utf-8", out ? out : "", n);
 });
#if defined(CLIMATE_ENABLED)
 // GET /api/climate/pause?s=0-600 - start no reading of the board's sensor for
 // that long, so the weather screen's stale state can be seen on the panel;
 // s=0 resumes. Runtime only, not saved, like the display routes below.
 server.on("/api/climate/pause", HTTP_GET, []() {
   server.sendHeader("Access-Control-Allow-Origin", "*");
   const long s = server.hasArg("s") ? server.arg("s").toInt() : -1;
   if (s < 0 || s > 600) {
     server.send(400, "application/json", "{\"success\":false,\"error\":\"s must be 0-600\"}");
     return;
   }
   climatePause((uint32_t)s);
   server.send(200, "application/json", String("{\"success\":true,\"pausedS\":") + s + "}");
 });
#endif
#if defined(PRESENCE_ENABLED)
 // GET /api/presence/mirror?on=0|1 - flip the room radar left to right, or report
 // it when asked without an argument. The portal has the same checkbox, but its
 // save posts the whole form, so a one-setting route is what a script can use.
 // Unlike the display routes above this one is persisted: it is a stored setting.
#if defined(IR_ENABLED)
 // The remote: ten buttons, a function each (src/ir/ir_map.h). The portal's
 // half of the serial console; every route answers with the whole table, so
 // the Remote card redraws from one reply.
 //   GET /api/ir                               the table, the functions this build offers
 //   GET /api/ir/press?btn=3[&hold=1200]       press a button, whatever it is set to
 //   GET /api/ir/do?fn=bright_up[&page=20][&hold=1200]   run a function, no button needed
 //   GET /api/ir/fn?btn=5&fn=page&page=20      what a button does (kept in NVS)
 //   GET /api/ir/learn?btn=3, /api/ir/cancel, /api/ir/clear?btn=3|all
 server.on("/api/ir", HTTP_GET, []() { sendIrTable(); });
 server.on("/api/ir/press", HTTP_GET, []() {
   uint8_t slot = 0;
   if (!ir::slotByNumber(server.arg("btn").c_str(), &slot)) { irBad("btn must be 1..10"); return; }
#if defined(SYNC_EVENTS_ENABLED)
   syncNoteSimulated(syncHttpBy());
#endif
   const long hold = server.arg("hold").toInt();
   irSimulate(slot, (uint32_t)(hold < 0 ? 0 : hold > 10000 ? 10000 : hold));   // a press is held seconds, not weeks
   sendIrTable();
 });
 server.on("/api/ir/do", HTTP_GET, []() {
   uint8_t fn = 0;
   if (!ir::fnByName(server.arg("fn").c_str(), &fn) || !irActionBuilt(fn)) { irBad("no such function in this build"); return; }
   const long page = server.arg("page").toInt();
   if (fn == ir::kFnPage && (page < 0 || page > 255)) { irBad("page must be 0..255"); return; }
#if defined(SYNC_EVENTS_ENABLED)
   syncNoteSimulated(syncHttpBy());   // what it does next is this request's doing, the twin's own or not
#endif
   const long hold = server.arg("hold").toInt();
   irSimulateFn(fn, (uint8_t)page, (uint32_t)(hold < 0 ? 0 : hold > 10000 ? 10000 : hold));
   sendIrTable();
 });
 server.on("/api/ir/fn", HTTP_GET, []() {
   uint8_t slot = 0, fn = 0;
   if (!ir::slotByNumber(server.arg("btn").c_str(), &slot)) { irBad("btn must be 1..10"); return; }
   if (!ir::fnByName(server.arg("fn").c_str(), &fn) || !irActionBuilt(fn)) { irBad("no such function in this build"); return; }
   const long page = server.arg("page").toInt();
   if (fn == ir::kFnPage && (!server.hasArg("page") || page < 0 || page > 255)) { irBad("page must be 0..255"); return; }
   irSetFn(slot, fn, (uint8_t)page);
   sendIrTable();
 });
 server.on("/api/ir/learn", HTTP_GET, []() {
   uint8_t slot = 0;
   if (!ir::slotByNumber(server.arg("btn").c_str(), &slot)) { irBad("btn must be 1..10"); return; }
   irLearnArm(slot);
   sendIrTable();
 });
 server.on("/api/ir/cancel", HTTP_GET, []() {
   irLearnCancel();
   sendIrTable();
 });
 // POST: forgetting learned codes needs the physical remote to undo, and a
 // GET is one <img> away on any page (the 2026-09-30 gate audit).
 server.on("/api/ir/clear", HTTP_POST, []() {
   if (webOriginForeign()) { irBad("refused: this request came from another origin"); return; }
   if (server.arg("btn") == "all") { irClearAll(); sendIrTable(); return; }
   uint8_t slot = 0;
   if (!ir::slotByNumber(server.arg("btn").c_str(), &slot)) { irBad("btn must be 1..10 or all"); return; }
   irClearSlot(slot);
   sendIrTable();
 });
#endif

 server.on("/api/presence/mirror", HTTP_GET, []() {
   server.sendHeader("Access-Control-Allow-Origin", "*");
   if (!server.hasArg("on")) {
     server.send(200, "application/json",
                 String("{\"success\":true,\"mirrorX\":") + (settings.presenceMirrorX ? "true" : "false") + "}");
     return;
   }
   const String v = server.arg("on");
   if (v != "0" && v != "1") {
     server.send(400, "application/json", "{\"success\":false,\"error\":\"on must be 0 or 1\"}");
     return;
   }
   settings.presenceMirrorX = (v == "1");
   saveSettings();
   presenceSettingsChanged();
   server.send(200, "application/json",
               String("{\"success\":true,\"mirrorX\":") + (settings.presenceMirrorX ? "true" : "false") + "}");
 });
#endif
 server.on("/api/anim/play", HTTP_GET, handleAnimPlay);
 server.on("/api/export", HTTP_GET, handleExportConfig);
 server.on("/api/import", HTTP_POST, handleImportConfig);
 server.on("/api/rename", HTTP_POST, handleRename);
 server.on("/api/ntptest", HTTP_GET, handleNtpTest);
 server.on("/api/notify", HTTP_POST, handleNotify);
 server.on("/api/notify/dismiss", HTTP_GET, handleNotifyDismiss);

 // Custom animation storage (uploaded .pca files, see tools/gif2pca.py)
 server.on("/api/anim/list", HTTP_GET, handleAnimList);
 // POST: a delete cannot be undone, and a GET is one <img> away on any page
 // (the 2026-09-30 gate audit). webOriginForeign() in the handler.
 server.on("/api/anim/delete", HTTP_POST, handleAnimDelete);
 serverOnUpload(server, "/api/anim/upload", handleAnimUploadDone, handleAnimUploadChunk);

 // Runtime control API (display power, mode, brightness, clock style, reboot)
 server.on("/api/status", HTTP_GET, handleStatus);
 server.on("/api/display/on", HTTP_GET, handleDisplayOn);
 server.on("/api/display/off", HTTP_GET, handleDisplayOff);
 server.on("/api/display/brightness", HTTP_GET, handleSetBrightness);
 server.on("/api/mode/clock", HTTP_GET, handleModeClock);
 server.on("/api/mode/auto", HTTP_GET, handleModeAuto);
 server.on("/api/mode/ambient", HTTP_GET, handleModeAmbient);
 server.on("/api/mode/viz", HTTP_GET, handleModeViz);
 server.on("/api/clock/style", HTTP_GET, handleSetClockStyle);
 server.on("/api/reboot", HTTP_GET, handleReboot);
#if defined(CONTROL_ENCODER_ENABLED)
#if defined(NIGHT_CLOCK_ENABLED)
 nightWebBegin();   // /api/night
#endif
 panelWebBegin();   // the Panel group: /api/panel, /api/knob and one per page module
#endif

 // The running app, as it sits in its OTA slot: the other half of /update, for
 // the twin's sync (handleFirmwareImage). HEAD is its headers alone - which
 // build this is - and is never refused for memory. Both want X-Twin-Sync: 1.
 // Not in a build that carries a Wi-Fi password (kFirmwareImageRoute says why):
 // a constant, so the registration and the handler behind it fold away there.
 if (kFirmwareImageRoute) {
   server.on("/api/firmware/image", HTTP_GET, handleFirmwareImage);
   server.on("/api/firmware/image", HTTP_HEAD, handleFirmwareImage);
 }

 // OTA Firmware Update handlers. serverOnUpload (upload_route.h): a POST body
 // that is not a multipart file used to reach the chunk handler below with no
 // upload behind server.upload(). Without a file there is nothing to answer
 // "OK" to, and no reason to restart.
 serverOnUpload(server, "/update", []() {
 if (s_otaRefused) {
   s_otaRefused = false;
   s_otaSeen = false;
   server.send(403, "text/plain", "Refused: this upload came from another site's page. Use the panel's own portal.");
   return;
 }
 if (!s_otaSeen) {
   server.send(400, "text/plain", "No firmware in the request: send the .bin as a multipart file part.");
   return;
 }
 s_otaSeen = false;
#if defined(XIAO_LINK_ENABLED)
 if (s_otaSense) {
   const char *why = senseUploadError() ? senseUploadError() : senseUploadGoing() ? "the upload was cut off in the Sense's firmware" : nullptr;
   if (why) { server.send(500, "text/plain", String("Update failed: ") + why + ". The panel's firmware was not changed."); return; }
   if (!Update.progress()) { server.send(200, "text/plain", "OK"); delay(1000); ESP.restart(); }      // only the Sense's came
 }
#endif
 if (!Update.hasError() && !Update.isFinished()) {
   // The file part started and never ended: the transfer was cut.
   Update.abort();
   server.send(500, "text/plain", "Update failed: the upload was cut off; the firmware was not changed.");
   return;
 }
 if (Update.hasError()) {
   // Surface the real reason (non-200 so the UI knows it failed). The common
   // case once the firmware outgrows an older default partition table is a
   // space error - a one-time full serial flash rewrites the partition table
   // and so repartitions to the larger OTA slots.
   String msg = String("Update failed: ") + Update.errorString() +
                ". If this is a size/space error the firmware no longer fits this "
                "device's OTA partition - re-flash once over USB (full flash) to repartition.";
   server.send(500, "text/plain", msg);
   return; // keep running the current firmware
 }
 server.send(200, "text/plain", "OK");
 delay(1000);
 ESP.restart();
 }, []() {
 HTTPUpload& upload = server.upload();  webAlive();
 esp_task_wdt_reset();  // a slow OTA otherwise trips the 15s watchdog mid-flash
 if (upload.status == UPLOAD_FILE_START) {
 s_otaSeen = true;
 s_otaRefused = webOriginForeign();
 if (s_otaRefused) { Serial.println("Update: refused, from another origin"); return; }
 Serial.printf("Update: %s\n", upload.filename.c_str());
 s_otaSense = s_otaLooked = false;
 // Whoever sends it may vanish without a word, and the library waits for the next byte for ever, the picture still: asked
 // after 10 s of silence whether they are there, and given up 15 s later.
 {
   const int fd = server.client().fd();
   int on = 1, idle = 10, gap = 5, times = 3;
   if (fd >= 0) {
     setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &on, sizeof on);
     setsockopt(fd, IPPROTO_TCP, TCP_KEEPIDLE, &idle, sizeof idle);
     setsockopt(fd, IPPROTO_TCP, TCP_KEEPINTVL, &gap, sizeof gap);
     setsockopt(fd, IPPROTO_TCP, TCP_KEEPCNT, &times, sizeof times);
   }
 }
 if (!Update.begin(UPDATE_SIZE_UNKNOWN)) { // Start with max available size
 Update.printError(Serial);
 }
 } else if (s_otaRefused) {
 // nothing of a refused upload is written
 } else if (upload.status == UPLOAD_FILE_WRITE) {
 // Write uploaded data. A file may begin with the Sense's firmware (link/sense_image.h).
 size_t skip = 0;
#if defined(XIAO_LINK_ENABLED)
 if (!s_otaLooked) { s_otaLooked = true; s_otaSense = senseUploadIs(upload.buf, upload.currentSize); }
 if (s_otaSense && senseUploadError()) return;
 if (s_otaSense) skip = senseUploadTake(upload.buf, upload.currentSize);
 if (s_otaSense && senseUploadError()) { Update.abort(); return; }
#endif
 if (skip < upload.currentSize && Update.write(upload.buf + skip, upload.currentSize - skip) != upload.currentSize - skip) {
 Update.printError(Serial);
 }
 } else if (upload.status == UPLOAD_FILE_END) {
 if (s_otaSense && !Update.progress()) {
 Update.abort();                                   // nothing but the Sense's: the panel's firmware stays
 } else if (Update.end(true)) { // true = set size to current progress
 Serial.printf("Update Success: %u bytes\nRebooting...\n", upload.totalSize);
 } else {
 Update.printError(Serial);
 }
 } else if (upload.status == UPLOAD_FILE_ABORTED) {
 Update.abort();
 s_otaSeen = false;
 Serial.println("Update: the upload was cut off");
 }
 });

 server.begin();
}

// API endpoint to return current metrics as JSON (uses ArduinoJson for proper string escaping)
void handleMetricsAPI() {
 JsonDocument doc(webJsonAllocator());
 JsonArray metricsArray = doc["metrics"].to<JsonArray>();

 for (int i = 0; i < metricData.count; i++) {
   Metric& m = metricData.metrics[i];
   JsonObject obj = metricsArray.add<JsonObject>();
   obj["id"] = m.id;
   obj["name"] = m.name;
   obj["label"] = m.label;
   obj["unit"] = m.unit;
   obj["value"] = m.value;           // live value (for the 1:1 preview)
   obj["displayOrder"] = m.displayOrder;
   obj["companionId"] = m.companionId;
   obj["position"] = m.position;
   obj["barPosition"] = m.barPosition;
   obj["barMin"] = m.barMin;
   obj["barMax"] = m.barMax;
   obj["barWidth"] = m.barWidth;
   obj["barOffsetX"] = m.barOffsetX;
 }

 // Device-side context for the live preview: connection state + current time.
 doc["online"] = metricData.online;
 struct tm ti;
 char ts[6] = "--:--";
 if (getLocalTime(&ti, 0)) strftime(ts, sizeof(ts), "%H:%M", &ti);
 doc["time"] = ts;

 sendDocFromPsram(doc);
}

// API endpoint to return device info for app discovery
void handleDeviceInfo() {
 JsonDocument doc(webJsonAllocator());
 doc["version"] = FIRMWARE_VERSION;
 doc["mac"] = WiFi.macAddress();
 doc["ip"] = WiFi.localIP().toString();
 doc["hostname"] = String(settings.deviceName) + ".local";
 doc["deviceName"] = settings.deviceName;
 doc["rssi"] = WiFi.RSSI();
 doc["uptime"] = millis() / 1000;
 doc["freeHeap"] = ESP.getFreeHeap();
 doc["model"] = "AnimatedPixelClock";
 doc["build"] = __DATE__ " " __TIME__;
 doc["chip"] = ESP.getChipModel();
 doc["flashBytes"] = ESP.getFlashChipSize();
 doc["firmwareBytes"] = runningFirmwareBytes;
 doc["otaFreeBytes"] = ESP.getFreeSketchSpace();
 doc["minFreeHeap"] = ESP.getMinFreeHeap();
 doc["screenHz"] = display.refreshRateHz();
#if defined(SPIRAM_DMA_BUFFER)
 doc["screenIn"] = "psram";
#else
 doc["screenIn"] = "internal";
#endif
 // Internal only: with PSRAM on, MALLOC_CAP_8BIT would report the 2MB block and
 // hide internal-SRAM pressure, which is what actually breaks WiFi and lwip.
 doc["largestHeapBlock"] = (uint32_t)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
 doc["freeInternalHeap"] = (uint32_t)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
 // The pool the Wi-Fi driver actually draws its RX/TX buffers from: internal AND
 // DMA-capable (the failure on 2026-09-22 was "1626 B, caps 0x80c" = INTERNAL |
 // DMA | 8BIT). The HUB75 framebuffer is DMA-capable internal RAM too, so this
 // pool is a strict subset of the one above and can be empty while the one
 // above still looks healthy. Watching only freeInternalHeap is how that hides.
 doc["dmaFree"]    = (uint32_t)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
 doc["dmaLargest"] = (uint32_t)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
 doc["dmaMin"]     = (uint32_t)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
 // Page and effect state kept in PSRAM rather than in that pool (util/psram_state.h).
 doc["stateInPsram"] = (uint32_t)psramStateBytes();
 { extern uint32_t loopMaxMs(); doc["loopMaxMs"] = loopMaxMs(); }   // longest loop() pass, last 10 s
 // The network broker, when it is built and up (src/net/net_broker.h). The one
 // that matters here is `netStackFreeMin`: the 12 KB stack was chosen as the
 // largest of the four it replaces, and this is the reading it gets cut from.
 { NbStats nb; nbGetStats(&nb);
   if (nbUp()) {
     JsonObject o = doc["netBroker"].to<JsonObject>();
     o["onAir"] = nb.onAir < NB_CALLER_COUNT ? (int)nb.onAir : -1;   // -1: the wire is idle
     o["onAirMs"] = nb.onAirMs;
     o["waiting"] = nb.waiting;
     o["served"] = nb.served;
     o["failed"] = nb.failed;
     o["stackFreeMin"] = nb.stackFreeMin;
   } }
 { extern uint32_t allocFailCount(); extern uint32_t allocFailLastBytes(); extern const char *allocFailLastTask();
   doc["allocFails"] = allocFailCount();             // failed heap allocations since boot (main.cpp)
   doc["allocFailBytes"] = allocFailLastBytes();
   doc["allocFailTask"] = allocFailLastTask(); }
 { extern uint32_t allocFailWifiAgeMs(); extern uint32_t webRefusedCount();
   const uint32_t age = allocFailWifiAgeMs();
   // How long ago the radio last went short, and how many big portal blobs were
   // refused because of it (web_heap_backoff.h).
   doc["wifiFailAgeS"] = age >= ALLOC_FAIL_WIFI_NEVER ? -1 : (int)(age / 1000UL);
   doc["webRefused"] = webRefusedCount(); }
 { extern bool netReserveHeld(); extern uint32_t netReserveDrops();
   // The contiguous block held back for the radio's recovery (net_reserve.h).
   doc["netReserve"] = netReserveHeld();
   doc["netReserveDrops"] = netReserveDrops(); }
  if (blackBoxSaid()[0]) doc["lastHang"] = blackBoxSaid();
 { // the remote log (src/debug/dbg_log.h): off by default, PSRAM when on
   doc["logOn"] = dbgLogEnabled();
   doc["logSeq"] = dbgLogSeq();
   doc["logKept"] = dbgLogKept();
   doc["logDropped"] = dbgLogDropped(); }
 { extern const char *loopSlowPart(); extern uint32_t loopSlowPartMs();       // and the part of loop() that took longest
   doc["loopSlowPart"] = loopSlowPart(); doc["loopSlowPartMs"] = loopSlowPartMs(); }
 doc["resetReason"] = (int)esp_reset_reason();
 { extern void healthInfoJson(JsonObject out); healthInfoJson(doc.as<JsonObject>()); }   // OTA state
 crashReportToJson(doc);   // "lastCrash", when the SDK saved a crash to flash
 doc["animationStorageBytes"] = (uint32_t)animFsTotal();
 doc["animationFreeBytes"] = (uint32_t)animFsFree();
 doc["animationsUsable"] = animFsUsable();
 doc["animationPlaying"] = ambientCustomPlaying();
 doc["animationFailureCode"] = ambientCustomFailReason();
 doc["lastAnimationError"] = lastAnimationError;
 doc["pcOnline"] = metricData.online;
 doc["ntpSynced"] = ntpSynced;
 doc["psramBytes"] = (uint32_t)ESP.getPsramSize();
 doc["psramFreeBytes"] = (uint32_t)ESP.getFreePsram();
 doc["wifiStatus"] = (int)WiFi.status();
 doc["httpServed"] = netHttpServed();
 doc["secsSinceHttp"] = netSecsSinceHttp();
 doc["secsSinceTraffic"] = netSecsSinceTraffic();
 doc["linkRecoveries"] = netRecoveryCount();
 netApJson(doc["wifi"].to<JsonObject>());
 // The brightness as NVS holds it (-1 cannot open, -2 no key) and the last
 // single-key save's outcome (-1 none yet, 0 failed, else the value + 1).
 doc["brightnessNvs"] = savedBrightnessNvs();
#if defined(XIAO_LINK_ENABLED)
 linkInfoJson(doc["link"].to<JsonObject>());         // the XIAO on the header: src/link
#endif
 {
   // How full the settings partition is, in 32-byte entries. Full, it refuses
   // new keys in silence: that is how a PIN could not be stored (2026-12-25).
   nvs_stats_t st;
   if (nvs_get_stats(nullptr, &st) == ESP_OK) {
     JsonObject n = doc["nvs"].to<JsonObject>();
     n["used"] = st.used_entries; n["free"] = st.free_entries; n["total"] = st.total_entries; n["spaces"] = st.namespace_count;
   }
 }
 doc["brightnessLastSave"] = lastBrightnessSave();
 doc["linkBlindS"] = netBlindSeconds();   // >0: it cannot even tell whether the link works
 doc["lastLinkRecovery"] = netLastRecoveryReason();
#if defined(BOARD_WAVESHARE_RGB_MATRIX)
 doc["i2c"] = boardI2cWho();
#endif
 WeatherData weather = getWeather();
 doc["weatherValid"] = weather.valid;
 if (weather.valid) doc["weatherAgeSeconds"] = (millis() - weather.fetchedAt) / 1000;
#if defined(CLIMATE_ENABLED)
#if defined(RTC_CHIP_ENABLED)
 rtcInfoJson(doc["rtc"].to<JsonObject>());         // the board's PCF85063A: src/rtc
#endif
 climateInfoJson(doc["climate"].to<JsonObject>());   // the board's SHTC3: src/climate
#endif
#if defined(TRANSIT_ENABLED)
 transitInfo(doc["transit"].to<JsonObject>());   // the changes of screens: src/transit
#endif
#if defined(PANEL_LUA_ENABLED)
 panelLuaJson(doc["screenReads"].to<JsonObject>());   // what the screen asks of the panel: src/panel_lua
#endif
#if defined(SKY_ENABLED)
 skyInfoJson(doc["sky"].to<JsonObject>());   // the aircraft: src/sky
#endif
#if defined(PRESENCE_ENABLED)
 presenceInfoJson(doc["presence"].to<JsonObject>());   // the room radar: src/presence
#endif
#if defined(IR_ENABLED)
 irInfoJson(doc["ir"].to<JsonObject>());   // the remote: src/ir
#endif
#if defined(AUDIO_MIC_ENABLED)
 audioInfoJson(doc.as<JsonObject>());   // audioSource, audioLevelDb, audioBpm, audioClipping, ...
#endif
 // /api/diagnostics is this same document as a file to keep. Nobody needs to
 // download it in the middle of an episode, and /api/info - the same bytes, and
 // the one route that must never go quiet - is still there for reading.
 // The refusal first: a 503 must not go out wearing a filename, or the browser
 // saves the error as the diagnostics file.
 if (server.uri() == "/api/diagnostics") {
   if (webRefuseBig()) return;
   server.sendHeader("Content-Disposition", "attachment; filename=pixelclock-diagnostics.json");
 }

 sendDocFromPsram(doc);
}

// ========== Runtime Control API ==========
// All endpoints are GET (automation-friendly), unauthenticated, and runtime-only
// (no flash writes) so frequent toggling from automations doesn't wear the NVS.

// GET /api/status - report live display/mode state as JSON
void handleStatus() {
 JsonDocument doc(webJsonAllocator());

 bool pcOnline = metricData.online;
 bool showViz = httpForceViz && vizShouldDisplay();
 bool showStats = !showViz && pcOnline && !httpForceClock && !httpForceAmbient;

 doc["displayOn"] = !isDisplayForcedOff() && !isDisplayScheduledOff() && settings.displayBrightness > 0;
 doc["forcedOff"] = isDisplayForcedOff();
 doc["scheduledOff"] = isDisplayScheduledOff();
 doc["mode"] = showViz ? "viz"
               : (ambientActive() ? "ambient" : (showStats ? "metrics" : "clock"));
 doc["forcedClock"] = httpForceClock;
 doc["forcedAmbient"] = httpForceAmbient;
 doc["forcedViz"] = httpForceViz;
 // Percent, rounded (see setDisplayBrightnessPercent). Never 0 for a lit panel:
 // byte 1 would round to 0, and a client writing that back switches it off.
 doc["brightness"] = settings.displayBrightness
     ? max(1, (settings.displayBrightness * 100 + 127) / 255) : 0;
 doc["clockStyle"] = settings.clockStyle;
 doc["tronBikeStyle"] = settings.tronBikeStyle;
 doc["pcOnline"] = pcOnline;
 doc["uptime"] = millis() / 1000;

 sendDocFromPsram(doc);
}

// GET /api/display/on - turn the panel back on (restore normal/scheduled brightness)
void handleDisplayOn() {
 setDisplayForcedOff(false);
 server.sendHeader("Access-Control-Allow-Origin", "*");
 server.send(200, "application/json", "{\"success\":true,\"displayOn\":true}");
}

// GET /api/display/off - hold the panel off (suppresses scheduled brightness re-applies)
void handleDisplayOff() {
 setDisplayForcedOff(true);
 server.sendHeader("Access-Control-Allow-Origin", "*");
 server.send(200, "application/json", "{\"success\":true,\"displayOn\":false}");
}

// GET /api/display/brightness?value=0-100 - set brightness percentage
void handleSetBrightness() {
 server.sendHeader("Access-Control-Allow-Origin", "*");
 if (!server.hasArg("value")) {
   server.send(400, "application/json", "{\"error\":\"Missing value (0-100)\"}");
   return;
 }
 int value = server.arg("value").toInt();
 if (value < 0) value = 0;
 if (value > 100) value = 100;
 setDisplayBrightnessPercent((uint8_t)value);
 server.send(200, "application/json",
             "{\"success\":true,\"brightness\":" + String(value) + "}");
}

// GET /api/mode/clock - force clock display even when the PC is online
void handleModeClock() {
 httpForceClock = true;
 httpForceAmbient = false;
 httpForceViz = false;
 server.sendHeader("Access-Control-Allow-Origin", "*");
 server.send(200, "application/json", "{\"success\":true,\"mode\":\"clock\"}");
}

// GET /api/mode/auto - resume automatic mode (metrics when PC online, clock otherwise)
void handleModeAuto() {
 httpForceClock = false;
 httpForceAmbient = false;
 httpForceViz = false;
 server.sendHeader("Access-Control-Allow-Origin", "*");
 server.send(200, "application/json", "{\"success\":true,\"mode\":\"auto\"}");
}

// GET /api/mode/ambient - force the ambient screensaver regardless of schedule
void handleModeAmbient() {
 httpForceAmbient = true;
 httpForceClock = false;
 httpForceViz = false;
 server.sendHeader("Access-Control-Allow-Origin", "*");
 server.send(200, "application/json", "{\"success\":true,\"mode\":\"ambient\"}");
}

// GET /api/mode/viz - force the audio spectrum visualizer (needs the companion
// streaming spectrum packets; falls back to the clock if the stream dies)
void handleModeViz() {
 httpForceViz = true;
 httpForceClock = false;
 httpForceAmbient = false;
 vizNoteForced();
 server.sendHeader("Access-Control-Allow-Origin", "*");
 server.send(200, "application/json", "{\"success\":true,\"mode\":\"viz\"}");
}

// GET /api/clock/style?id=0-16 - switch the active clock animation
void handleSetClockStyle() {
 server.sendHeader("Access-Control-Allow-Origin", "*");
 if (!server.hasArg("id")) {
   server.send(400, "application/json", "{\"error\":\"Missing id (0-16)\"}");
   return;
 }
 int id = server.arg("id").toInt();
 if (id < 0 || id > 16) {
   server.send(400, "application/json", "{\"error\":\"id must be 0-16\"}");
   return;
 }
 settings.clockStyle = (uint8_t)id;
 resetClockAnimationState();
 server.send(200, "application/json",
             "{\"success\":true,\"clockStyle\":" + String(id) + "}");
}

// GET /api/reboot - soft restart (non-destructive, unlike /reset which wipes config)
void handleReboot() {
 server.sendHeader("Access-Control-Allow-Origin", "*");
 server.send(200, "application/json", "{\"success\":true,\"message\":\"Rebooting\"}");
 delay(500);
 ESP.restart();
}

void handleRename() {
 server.sendHeader("Access-Control-Allow-Origin", "*");
 if (webOriginForeign()) {
   server.send(403, "application/json", "{\"success\":false,\"error\":\"refused: this request came from another origin\"}");
   return;
 }

 if (!server.hasArg("plain")) {
   server.send(400, "application/json", "{\"error\":\"Missing body\"}");
   return;
 }

 JsonDocument doc(webJsonAllocator());
 DeserializationError error = deserializeJson(doc, server.arg("plain"));
 if (error) {
   server.send(400, "application/json", "{\"error\":\"Invalid JSON\"}");
   return;
 }

 const char* name = doc["name"];
 if (!name || strlen(name) == 0 || strlen(name) > 31) {
   server.send(400, "application/json", "{\"error\":\"Name must be 1-31 characters\"}");
   return;
 }

 // Validate: letters, numbers, hyphens only, must start with letter
 bool valid = isalpha(name[0]);
 for (unsigned int i = 0; valid && i < strlen(name); i++) {
   if (!isalnum(name[i]) && name[i] != '-') valid = false;
 }
 if (!valid) {
   server.send(400, "application/json", "{\"error\":\"Invalid name. Use letters, numbers, hyphens. Must start with a letter.\"}");
   return;
 }

 safeCopyString(settings.deviceName, name, sizeof(settings.deviceName));
 saveSettings();
 initMDNS();
 netApplyHostname();

 server.send(200, "application/json", "{\"success\":true,\"name\":\"" + String(settings.deviceName) + "\"}");
}

// POST /api/notify - show a banner over the current screen.
// Body: {"text":"...","color":"#RRGGBB","icon":"bell","duration":5000,"position":"top"}
// Only "text" is required.
void handleNotify() {
 server.sendHeader("Access-Control-Allow-Origin", "*");
 if (webOriginForeign()) {    // a text/plain POST needs no preflight; Home Assistant and curl send no Origin
   server.send(403, "application/json", "{\"success\":false,\"error\":\"refused: this request came from another origin\"}");
   return;
 }

 if (!settings.notifyEnabled) {
   server.send(403, "application/json", "{\"error\":\"Notifications disabled in settings\"}");
   return;
 }
 if (!server.hasArg("plain")) {
   server.send(400, "application/json", "{\"error\":\"Missing body\"}");
   return;
 }

 JsonDocument doc(webJsonAllocator());
 DeserializationError error = deserializeJson(doc, server.arg("plain"));
 if (error) {
   server.send(400, "application/json", "{\"error\":\"Invalid JSON\"}");
   return;
 }

 const char* text = doc["text"];
 if (!text || strlen(text) == 0) {
   server.send(400, "application/json", "{\"error\":\"Missing text\"}");
   return;
 }
 if (strlen(text) > NOTIFY_TEXT_MAX) {
   server.send(400, "application/json",
               "{\"error\":\"Text too long (max " + String(NOTIFY_TEXT_MAX) + " chars)\"}");
   return;
 }

 uint16_t color = DISPLAY_WHITE;
 const char* colorStr = doc["color"];
 if (colorStr && strlen(colorStr) == 7 && colorStr[0] == '#') {
   bool ok = true;
   for (int k = 1; k < 7; k++) { if (!isxdigit((int)colorStr[k])) { ok = false; break; } }
   if (ok) {
     long rgb = strtol(colorStr + 1, nullptr, 16);
     uint8_t r8 = (rgb >> 16) & 0xFF, g8 = (rgb >> 8) & 0xFF, b8 = rgb & 0xFF;
     color = ((r8 >> 3) << 11) | ((g8 >> 2) << 5) | (b8 >> 3);
   }
 }

 int icon = -1;
 const char* iconStr = doc["icon"];
 if (iconStr && strlen(iconStr) > 0) {
   icon = notifyIconIdByName(iconStr);
   if (icon < 0) {
     server.send(400, "application/json",
                 "{\"error\":\"Unknown icon. Valid: " + String(notifyIconNames()) + "\"}");
     return;
   }
 }

 long duration = doc["duration"] | 5000;
 if (duration < 1000) duration = 1000;
 if (duration > 60000) duration = 60000;

 uint8_t position = settings.notifyPosition;
 const char* posStr = doc["position"];
 if (posStr) {
   if (!strcmp(posStr, "top")) position = 1;
   else if (!strcmp(posStr, "bottom")) position = 0;
 }

 notifySet(text, color, (int8_t)icon, (uint32_t)duration, position);
 server.send(200, "application/json", "{\"success\":true}");
}

// GET /api/notify/dismiss - clear the current banner early.
void handleNotifyDismiss() {
 server.sendHeader("Access-Control-Allow-Origin", "*");
 notifyDismiss();
 server.send(200, "application/json", "{\"success\":true}");
}

// ========== Custom Animation Storage API ==========
// Uploaded .pca animations (tools/gif2pca.py) on LittleFS, played by ambient
// style 6. Disabled when the FS partition is too small (4MB min_spiffs).

// GET /api/anim/list - {"usable":bool,"free":n,"total":n,"current":s,"anims":[...]}
void handleAnimList() {
 server.sendHeader("Access-Control-Allow-Origin", "*");
 JsonDocument doc(webJsonAllocator());
 doc["usable"] = animFsUsable();
 doc["playing"] = ambientCustomPlaying();
 doc["failReason"] = ambientCustomFailReason();
 doc["maxAlloc"] = (uint32_t)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
 doc["free"] = (uint32_t)animFsFree();
 doc["total"] = (uint32_t)animFsTotal();
 size_t available = animFsFree() > ANIM_FS_FREE_MARGIN ? animFsFree() - ANIM_FS_FREE_MARGIN : 0;
 uint32_t maxUpload = available < PCA_MAX_BYTES ? available : PCA_MAX_BYTES;
 doc["maxUploadBytes"] = maxUpload;
 doc["maxFrames"] = maxUpload > 44 ? (maxUpload - 44) / (PCA_FRAME_BYTES + 2) : 0;
 doc["reason"] = animFsUsable() ? "" : "Animation filesystem is unavailable or too small";
 doc["current"] = settings.ambientCustomFile;
 JsonArray anims = doc["anims"].to<JsonArray>();
 if (animFsUsable()) {
   File dir = LittleFS.open(ANIM_DIR);
   for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
     String name = f.name(); // basename on the ESP32 core
     if (!name.endsWith(".pca")) continue;
     name.remove(name.length() - 4);
     PcaHeader hdr;
     if (!animValidatePca(f, &hdr)) continue;
     JsonObject o = anims.add<JsonObject>();
     o["name"] = name;
     o["bytes"] = (uint32_t)f.size();
     o["frames"] = hdr.frameCount;
   }
 }
 sendDocFromPsram(doc);
}

// Start an uploaded animation without changing unrelated saved settings.
void handleAnimPlay() {
 String name = server.arg("name");
 if (!animFsUsable() || !animValidName(name.c_str())) {
   server.send(400, "application/json", "{\"error\":\"invalid animation name or storage unavailable\"}"); return;
 }
 File f = LittleFS.open(animPath(name.c_str()), "r");
 bool valid = animValidatePca(f, nullptr); if (f) f.close();
 if (!valid) { server.send(404, "application/json", "{\"error\":\"animation not found or invalid\"}"); return; }
 safeCopyString(settings.ambientCustomFile, name.c_str(), sizeof(settings.ambientCustomFile));
 settings.ambientStyle = 6; ambientCustomInvalidate();
 httpForceAmbient = true; httpForceClock = false; httpForceViz = false;
 server.send(200, "application/json", "{\"success\":true}");
}

// GET /api/anim/delete?name=<basename>
void handleAnimDelete() {
 server.sendHeader("Access-Control-Allow-Origin", "*");
 if (webOriginForeign()) {
   server.send(403, "application/json", "{\"success\":false,\"error\":\"refused: this request came from another origin\"}");
   return;
 }
 String name = server.arg("name");
 if (!animFsUsable() || !animValidName(name.c_str()) ||
     !LittleFS.exists(animPath(name.c_str()))) {
   server.send(404, "application/json", "{\"success\":false,\"error\":\"not found\"}");
   return;
 }
 ambientCustomInvalidate(); // the player may hold this file open
 LittleFS.remove(animPath(name.c_str()));
 animFsRefresh();
 server.send(200, "application/json", "{\"success\":true}");
}

// POST /api/anim/upload (multipart). Streams into a temp file with the size
// cap enforced per chunk, validates the finished file, then renames it into
// place - so /api/anim/list can never see a partial or corrupt animation.
static File animUpFile;
static uint32_t animUpWritten = 0;
static uint32_t animUpCap = 0;
static String animUpName;
static const char* animUpError = nullptr;
// Set when a file part starts: a POST without one reaches only the done
// handler, which must not answer success with the previous upload's name.
static bool animUpSeen = false;

static void animUploadAbort(const char* why) {
 if (animUpFile) animUpFile.close();
 if (LittleFS.exists(ANIM_TMP)) LittleFS.remove(ANIM_TMP);
 animFsRefresh();
 if (!animUpError) animUpError = why;
 lastAnimationError = why;
}

void handleAnimUploadChunk() {
 HTTPUpload& upload = server.upload();  webAlive();
 // A large upload keeps loop() inside handleClient for many seconds and
 // LittleFS writes are slow - feed the task WDT per chunk or it reboots
 // the device mid-upload (same starvation class as the page streaming fix).
 esp_task_wdt_reset();
 if (upload.status == UPLOAD_FILE_START) {
   animUpSeen = true;
   animUpError = nullptr;
   animUpWritten = 0;
   if (webOriginForeign()) { animUpError = "refused: this request came from another origin"; return; }
   if (!animFsUsable()) { animUpError = "animation storage unavailable on this board"; return; }
   // Name from ?name= or the uploaded filename (minus extension).
   animUpName = server.arg("name");
   if (animUpName.length() == 0) {
     animUpName = upload.filename;
     int dot = animUpName.lastIndexOf('.');
     if (dot > 0) animUpName.remove(dot);
   }
   if (!animValidName(animUpName.c_str())) { animUpError = "bad name (use 1-24 of A-z 0-9 _ -)"; return; }
   size_t freeBytes = animFsFree();
   uint32_t cap = freeBytes > ANIM_FS_FREE_MARGIN ? freeBytes - ANIM_FS_FREE_MARGIN : 0;
   animUpCap = cap < PCA_MAX_BYTES ? cap : PCA_MAX_BYTES;
   if (animUpCap < PCA_HEADER_BYTES + PCA_FRAME_BYTES) { animUpError = "not enough free space"; return; }
   ambientCustomInvalidate(); // release any open handle before FS writes
   animUpFile = LittleFS.open(ANIM_TMP, "w");
   if (!animUpFile) animUpError = "cannot open temp file";
 } else if (upload.status == UPLOAD_FILE_WRITE) {
   if (animUpError) return;
   if (animUpWritten + upload.currentSize > animUpCap) {
     animUploadAbort("file too large");
     return;
   }
   if (animUpFile.write(upload.buf, upload.currentSize) != upload.currentSize) {
     animUploadAbort("write failed (flash full?)");
     return;
   }
   animUpWritten += upload.currentSize;
 } else if (upload.status == UPLOAD_FILE_END) {
   if (animUpError) return;
   animUpFile.close();
   File f = LittleFS.open(ANIM_TMP, "r");
   bool ok = animValidatePca(f, nullptr);
   if (f) f.close();
   if (!ok) {
     animUploadAbort("not a valid .pca file");
     return;
   }
   String target = animPath(animUpName.c_str());
   // LittleFS rename replaces atomically; keep the old file if replacement fails.
   if (!LittleFS.rename(ANIM_TMP, target)) animUploadAbort("rename failed");
   else animFsRefresh();
 } else if (upload.status == UPLOAD_FILE_ABORTED) {
   animUploadAbort("upload aborted");
 }
}

void handleAnimUploadDone() {
 server.sendHeader("Access-Control-Allow-Origin", "*");
 if (!animUpSeen) {
   server.send(400, "application/json",
               "{\"success\":false,\"error\":\"no file in the request: send the .pca as a multipart part\"}");
   return;
 }
 animUpSeen = false;
 if (animUpError) {
   lastAnimationError = animUpError;
   String msg = String("{\"success\":false,\"error\":\"") + animUpError + "\"}";
   server.send(strncmp(animUpError, "refused", 7) == 0 ? 403 : 400, "application/json", msg);
 } else {
   lastAnimationError = "";
   String msg = String("{\"success\":true,\"name\":\"") + animUpName + "\"}";
   server.send(200, "application/json", msg);
 }
}

// ========== Config Page (static gzip + /api/portal) ==========
// The page is one gzip blob in web_assets.h, the same for every build, and
// nothing in it is filled in here: it fetches /api/portal for the setting values,
// the color pickers, the timezone names and which Panel pages this build carries,
// and keeps Save disabled until they are in. It used to be a %TOKEN% template
// walked in loop(): 128 KB at 70-100 KB/s, the panel frozen for 1.8 s.

// RGB565 -> "#rrggbb" for the web color inputs. out holds 8 bytes.
static void rgb565ToHex(uint16_t c, char* out) {
  uint8_t r = (uint8_t)(((c >> 11) & 0x1F) * 255 / 31);
  uint8_t g = (uint8_t)(((c >> 5) & 0x3F) * 255 / 63);
  uint8_t b = (uint8_t)((c & 0x1F) * 255 / 31);
  snprintf(out, 8, "#%02x%02x%02x", r, g, b);
}

static String rgb565ToHex(uint16_t c) {
  char buf[8];
  rgb565ToHex(c, buf);
  return String(buf);
}

// One editable color per row. `style` = the clock style this element belongs to
// (its picker shows inside that style's settings subcard), -2 = PC-monitor stats
// (own card on the Display-layout page, not a clock style). The per-style time
// digit color has its own row (DIGIT_STYLES) so it can also cover styles
// that have no settings subcard. APPEND rows as modes are colored.
struct SpriteColorRow { uint8_t slot; int style; const char* label; };
static const SpriteColorRow SPRITE_COLOR_ROWS[] = {
    {COL_STAT_TEXT, -2, "Metric text"},
    {COL_STAT_BAR, -2, "Bar fill"},
    {COL_STAT_BAR_BG, -2, "Bar outline"},
    {COL_MARIO_HAT, 0, "Hat"},
    {COL_MARIO_OVERALLS, 0, "Overalls"},
    {COL_MARIO_SKIN, 0, "Skin"},
    {COL_MARIO_SHOES, 0, "Shoes"},
    {COL_PACMAN, 6, "Pac-Man"},
    {COL_PELLET, 6, "Pellets"},
    {COL_SNAKE, 7, "Snake"},
    {COL_SNAKE_FOOD, 7, "Food"},
    {COL_INVADER, 3, "Invader / ship"},
    {COL_LASER, 3, "Laser"},
    {COL_TET_I, 8, "I piece"},
    {COL_TET_O, 8, "O piece"},
    {COL_TET_T, 8, "T piece"},
    {COL_TET_S, 8, "S piece"},
    {COL_TET_Z, 8, "Z piece"},
    {COL_TET_J, 8, "J piece"},
    {COL_TET_L, 8, "L piece"},
    {COL_DINO, 11, "Dino"},
    {COL_DINO_CACTUS, 11, "Cactus"},
    {COL_DINO_PTERO, 11, "Pterodactyl"},
    {COL_DINO_GROUND, 11, "Ground"},
    {COL_DINO_CLOUD, 11, "Clouds"},
    {COL_AST_SHIP, 10, "Ship"},
    {COL_AST_ROCK, 10, "Rocks"},
    {COL_PONG_BALL, 5, "Ball"},
    {COL_PONG_PADDLE, 5, "Paddle"},
    {COL_GOOMBA, 0, "Goomba"},
    {COL_SPINY, 0, "Spiny"},
    {COL_KOOPA, 0, "Koopa"},
    {COL_COIN, 0, "Coin"},
    {COL_STAR, 0, "Star"},
    {COL_MUSHROOM, 0, "Mushroom"},
    {COL_FIREBALL, 0, "Fireball"},
    {COL_MATRIX_RAIN, 12, "Rain"},
    {COL_MATRIX_HEAD, 12, "Rain head"},
    {COL_TRON_BLUE, 16, "Blue light cycle"},
    {COL_TRON_ORANGE, 16, "Orange light cycle"},
    {COL_WEATHER_ICON, 14, "Icon"},
    {COL_WEATHER_ACCENT, 14, "Rain / effects"},
    {COL_WEATHER_TEMP, 14, "Temperature"},
    {COL_VIZ_LOW, -3, "Bars (bottom)"},
    {COL_VIZ_MID, -3, "Bars (middle)"},
    {COL_VIZ_PEAK, -3, "Bars (top) + peaks"},
    {COL_SCOPE_GRID, -4, "Graticule"},
    {COL_SCOPE_TRACE, -4, "Trace"},
    {COL_SCOPE_PEAK, -4, "Trace at full deflection"},
};

// The color slot of one style's time digits and colon.
static uint8_t digitColorSlot(int style) {
  return (uint8_t)(style == 16 ? COL_DIGITS_S16 : style == 15 ? COL_DIGITS_S15 : COL_DIGITS_S0 + style);
}

// Maps a clock style to its settings-subcard id. The page's bottom "Colors" card puts
// each style's color rows in a <div id="<panelId>Colors"> that syncClockPanels()
// shows/hides alongside the matching subcard. panelId MUST match STYLE_PANELS[]
// in web_pages.h - a mismatch would silently hide that style's color rows.
struct StyleCard { int style; const char* panelId; };
static const StyleCard STYLE_CARDS[] = {
    {0, "marioSettings"},   {3, "spaceSettings"},  {5, "pongSettings"},
    {6, "pacmanSettings"},  {7, "snakeSettings"},  {8, "tetrisSettings"},
    {10, "asteroidsSettings"}, {11, "dinoSettings"}, {12, "matrixSettings"},
    {14, "weatherSettings"}, {16, "tronSettings"},
};

// Clock styles that appear in the style selector, each shown a per-style digit
// color row. Order = display order. (Style 4 is a non-selectable variant of 3 and
// has no picker; its digit slot still exists and defaults to white.)
static const int DIGIT_STYLES[] = {0, 1, 2, 3, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};

// "HH:MM" for a native time input. out holds 6 bytes.
static const char* hhmm(char* out, uint8_t h, uint8_t m) {
  snprintf(out, 6, "%02u:%02u", h % 24, m % 60);
  return out;
}

static void failPortalOom() {
  server.send(503, "application/json", "{\"success\":false,\"error\":\"out of memory\"}");
}

// GET /api/portal - what the config page shows that is not markup. "form" holds
// the value of every control in the settings form, keyed by its name, as the
// template used to substitute it. tools/web_assets_gen.py refuses a form control
// this does not fill: the page would show its HTML default, and Save would write
// that back.
//
// Same-origin only, unlike the other JSON routes (no Access-Control-Allow-Origin):
// it carries the static IP setup and the weather key, which only the page itself
// showed before. Built and serialized in PSRAM.
void handlePortalValues() {
  if (webHostForeign()) { sendBytesGuarded(403, "text/plain", "wrong host\n", 11); return; }
  // Measured at 1,740 ms and then 4,239 ms while the radio was starving
  // (2026-09-20). It was exempted as "a small JSON route" and it is not one; and
  // if the page itself is being refused, its values are of no use anyway.
  if (webRefuseBig()) return;
  netMarkHttp();
  JsonDocument doc(webJsonAllocator());
  doc["ver"] = FIRMWARE_VERSION;
  doc["built"] = __DATE__;
  // Which release images fit this board: the portal offers an update from the
  // web flasher's site only when they do (the releases are built for this one).
#if defined(BOARD_WAVESHARE_RGB_MATRIX)
  doc["board"] = "waveshare";
#else
  doc["board"] = "other";
#endif
  doc["ip"] = WiFi.localIP().toString();
  doc["freeHeap"] = ESP.getFreeHeap();
  doc["minBright"] = isZeroBrightnessAllowed() ? 0 : 1;
  {
#if defined(CONTROL_ENCODER_ENABLED)
    String features = panelWebFeatures();   // the page drops the Panel parts not listed
#else
    String features;                        // no Panel group at all
#endif
#if defined(NIGHT_CLOCK_ENABLED)
    features += features.length() ? " nightclock" : "nightclock";   // the Night clock card
#endif
#if defined(CLIMATE_ENABLED)
    features += features.length() ? " climate" : "climate";   // the Indoor sensor card
#if defined(MQTT_BUS_ENABLED)
    features += " climateha";                                  // and its Home Assistant switch
#endif
#endif
#if defined(PRESENCE_ENABLED)
    features += features.length() ? " presence" : "presence";  // the Presence radar card
#endif
#if defined(IR_ENABLED)
    features += features.length() ? " ir" : "ir";              // the Remote card
#endif
    doc["features"] = features;
  }
  doc["scopeTrailMax"] = SCOPE_TRAIL_MAX;
  doc["scopeTrailDefault"] = SCOPE_TRAIL_DEFAULT;

  // The color pickers, built by the page from the tables above.
  JsonArray rows = doc["colorRows"].to<JsonArray>();
  for (const SpriteColorRow& r : SPRITE_COLOR_ROWS) {
    JsonArray row = rows.add<JsonArray>();
    row.add(r.slot);
    row.add(r.style);
    row.add(r.label);
  }
  JsonArray cards = doc["styleCards"].to<JsonArray>();
  for (const StyleCard& c : STYLE_CARDS) {
    JsonArray card = cards.add<JsonArray>();
    card.add(c.style);
    card.add(c.panelId);
  }
  JsonArray digits = doc["digitRows"].to<JsonArray>();
  for (int style : DIGIT_STYLES) {
    JsonArray digit = digits.add<JsonArray>();
    digit.add(style);
    digit.add(digitColorSlot(style));
  }
  JsonArray colors = doc["spriteColors"].to<JsonArray>();
  char hex[8];
  for (int i = 0; i < COL_COUNT; i++) {
    rgb565ToHex(settings.spriteColors[i], hex);
    colors.add(hex);
  }

  JsonObject form = doc["form"].to<JsonObject>();

  // Timezone: the region names, and the selected one. A custom zone (index 255)
  // is matched by its POSIX string, which several regions share; the last match
  // wins, as the browser kept the last of the options the template marked selected.
  size_t tzCount;
  const TimezoneRegion* regions = getSupportedTimezones(&tzCount);
  JsonArray tz = doc["timezones"].to<JsonArray>();
  int tzSelected = -1;   // none: "-- Select Region --"
  for (size_t i = 0; i < tzCount; i++) {
    tz.add(regions[i].name);
    bool match = (settings.timezoneIndex < 255) ? (i == settings.timezoneIndex)
                                                : (strcmp(settings.timezoneString, regions[i].posixString) == 0);
    if (match) tzSelected = (int)i;
  }
  form["timezoneRegion"] = tzSelected;

  // --- Clock ---
  form["clockStyle"] = settings.clockStyle;
  form["cycleConfig"] = settings.cycleConfig;
  form["tronBikeStyle"] = settings.tronBikeStyle;
  form["marioBounceHeight"] = settings.marioBounceHeight;
  form["marioBounceSpeed"] = settings.marioBounceSpeed;
  form["marioWalkSpeed"] = settings.marioWalkSpeed;
  form["marioSmoothAnimation"] = settings.marioSmoothAnimation;
  form["marioIdleEncounters"] = settings.marioIdleEncounters;
  form["marioEncounterFreq"] = settings.marioEncounterFreq;
  form["marioEncounterSpeed"] = settings.marioEncounterSpeed;
  form["spaceCharacterType"] = settings.spaceCharacterType;
  form["spacePatrolSpeed"] = settings.spacePatrolSpeed;
  form["spaceAttackSpeed"] = settings.spaceAttackSpeed;
  form["spaceLaserSpeed"] = settings.spaceLaserSpeed;
  form["spaceExplosionGravity"] = settings.spaceExplosionGravity;
  form["pongBallSpeed"] = settings.pongBallSpeed;
  form["pongBounceStrength"] = settings.pongBounceStrength;
  form["pongBounceDamping"] = settings.pongBounceDamping;
  form["pongPaddleWidth"] = settings.pongPaddleWidth;
  form["pongHorizontalBounce"] = settings.pongHorizontalBounce;
  form["pongDigitShatter"] = settings.pongDigitShatter;
  form["pacmanSpeed"] = settings.pacmanSpeed;
  form["pacmanEatingSpeed"] = settings.pacmanEatingSpeed;
  form["pacmanMouthSpeed"] = settings.pacmanMouthSpeed;
  form["pacmanPelletCount"] = settings.pacmanPelletCount;
  form["pacmanPelletRandomSpacing"] = settings.pacmanPelletRandomSpacing;
  form["pacmanBounceEnabled"] = settings.pacmanBounceEnabled;
  form["snakeSpeed"] = settings.snakeSpeed;
  form["snakeLength"] = settings.snakeLength;
  form["snakeWallBorder"] = settings.snakeWallBorder;
  form["snakeShowDate"] = settings.snakeShowDate;
  form["tetrisFallSpeed"] = settings.tetrisFallSpeed;
  form["tetrisDotSpeed"] = settings.tetrisDotSpeed;
  form["tetrisBlockStyle"] = settings.tetrisBlockStyle;
  form["tetrisAnimStyle"] = settings.tetrisAnimStyle;
  form["tetrisDotOrder"] = settings.tetrisDotOrder;
  form["tetrisDatePosition"] = settings.tetrisDatePosition;
  form["tetrisIdleTumble"] = settings.tetrisIdleTumble;
  form["tetrisSmallClock"] = settings.tetrisSmallClock;
  form["tetrisSmallClockPos"] = settings.tetrisSmallClockPos;
  form["tetrisSmoothGame"] = settings.tetrisSmoothGame;
  form["tetrisDigitBounce"] = settings.tetrisDigitBounce;
  form["tetrisShowDate"] = settings.tetrisShowDate;
  form["asteroidsShipSpeed"] = settings.asteroidsShipSpeed;
  form["asteroidsRockSpeed"] = settings.asteroidsRockSpeed;
  form["asteroidsRockCount"] = settings.asteroidsRockCount;
  form["asteroidsShowDate"] = settings.asteroidsShowDate;
  form["asteroidsTransparent"] = settings.asteroidsTransparent;
  form["dinoSpeed"] = settings.dinoSpeed;
  form["dinoCactusFreq"] = settings.dinoCactusFreq;
  form["dinoShowClouds"] = settings.dinoShowClouds;
  form["dinoShowDate"] = settings.dinoShowDate;
  form["matrixRainSpeed"] = settings.matrixRainSpeed;
  form["matrixRainDensity"] = settings.matrixRainDensity;
  form["matrixShowDate"] = settings.matrixShowDate;
  form["matrixTransparent"] = settings.matrixTransparent;
  form["weatherEnabled"] = settings.weatherEnabled;
  // Four places through dtostrf, the digits String(float, 4) gave the template.
  char num[24];
  form["weatherLat"] = dtostrf(settings.weatherLat, 6, 4, num);
  form["weatherLon"] = dtostrf(settings.weatherLon, 6, 4, num);
  form["weatherFahrenheit"] = settings.weatherUseFahrenheit;
  form["weatherApiKey"] = settings.weatherApiKey;
  form["climateEnabled"] = settings.climateEnabled;
  form["climateIntervalS"] = settings.climateIntervalS;
  form["climateTempOffset"] = dtostrf(settings.climateTempOffset / 10.0, 1, 1, num);
  form["climateHumOffset"] = dtostrf(settings.climateHumOffset / 10.0, 1, 1, num);
  form["climateRhFollowsT"] = settings.climateRhFollowsT;
  form["climateShow"] = settings.climateShow;
  form["climateHa"] = settings.climateHa;
  form["irEnabled"] = settings.irEnabled;
  form["irCard"] = 1;   // the card's marker: handleSave() reads the checkbox only when it came with the form

  form["presenceScaleM"] = settings.presenceScaleM;
  form["presenceMirrorX"] = settings.presenceMirrorX;
  form["presenceSource"] = settings.presenceSource;
  form["use24Hour"] = settings.use24Hour ? 1 : 0;
  form["dateFormat"] = settings.dateFormat;

  // --- Display ---
  char time[6];
  form["colonBlinkMode"] = settings.colonBlinkMode;
  form["colonBlinkRate"] = settings.colonBlinkRate;
  form["displayBrightness"] = settings.displayBrightness;
  form["enableScheduledDimming"] = settings.enableScheduledDimming;
  form["dimStartTime"] = hhmm(time, settings.dimStartHour, settings.dimStartMinute);
  form["dimEndTime"] = hhmm(time, settings.dimEndHour, settings.dimEndMinute);
  form["dimBrightness"] = settings.dimBrightness;
  form["enableScheduledOff"] = settings.enableScheduledOff;
  form["offStartTime"] = hhmm(time, settings.offStartHour, settings.offStartMinute);
  form["offEndTime"] = hhmm(time, settings.offEndHour, settings.offEndMinute);
  form["ambientStyle"] = settings.ambientStyle;
  form["ambientCustomFile"] = settings.ambientCustomFile;
  form["ambientShowClock"] = settings.ambientShowClock;
  form["ambientEnabled"] = settings.ambientEnabled;
  form["ambientStartHour"] = settings.ambientStartHour;
  form["ambientEndHour"] = settings.ambientEndHour;
  form["notifyEnabled"] = settings.notifyEnabled;
  form["notifyPosition"] = settings.notifyPosition;

  // --- Audio visualizer ---
  form["vizStyle"] = settings.vizStyle;
  form["vizShowClock"] = settings.vizShowClock;
  form["scopeGrid"] = settings.scopeGrid;
  form["scopeFill"] = settings.scopeFill;
  form["scopeFlat"] = settings.scopeFlat;
  form["scopeTrail"] = settings.scopeTrail;
  form["scopeGain"] = settings.scopeGain;
  form["audioSource"] = settings.audioSource;
  form["micGainDb"] = settings.micGainDb;
  form["micGateDb"] = settings.micGateDb;
  form["micAgc"] = settings.micAgc;
  form["vizBeatFx"] = settings.vizBeatFx;
#if defined(VIZ_WOW_ENABLED)
  doc["vizWow"] = true;         // the page lists styles 7-14 and their beat setting
#endif
#if defined(AUDIO_MIC_ENABLED)
  doc["audioMic"] = true;       // the page shows its Sound source card
#endif
#if defined(AUDIO_MIC_ONLY)
  doc["audioMicOnly"] = true;   // and hides the source choice
#endif

  // --- Display layout ---
  form["clockPosition"] = settings.clockPosition;
  form["rowMode"] = settings.displayRowMode;
  form["clockOffset"] = settings.clockOffset;
  form["showClock"] = settings.showClock;
  form["rpmKFormat"] = settings.useRpmKFormat;
  form["netMBFormat"] = settings.useNetworkMBFormat;

  // --- Network ---
  form["deviceName"] = settings.deviceName;
  form["useStaticIP"] = settings.useStaticIP ? 1 : 0;
  form["staticIP"] = settings.staticIP;
  form["gateway"] = settings.gateway;
  form["subnet"] = settings.subnet;
  form["dns1"] = settings.dns1;
  form["dns2"] = settings.dns2;
  form["showIPAtBoot"] = settings.showIPAtBoot;
  form["ntpServer1"] = settings.ntpServer1;
  form["ntpServer2"] = settings.ntpServer2;

  if (doc.overflowed()) { failPortalOom(); return; }
  const size_t n = measureJson(doc);
  char* buf = (char*)heap_caps_malloc(n + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!buf) buf = (char*)heap_caps_malloc(n + 1, MALLOC_CAP_8BIT);
  if (!buf) { failPortalOom(); return; }
  serializeJson(doc, buf, n + 1);
  server.sendHeader("Cache-Control", "no-store");
  sendBytesGuarded(200, "application/json", buf, n);
  heap_caps_free(buf);
}

// ---- Guarded response streaming ----
// WiFiClient::write() blocks in 1s select retries when the peer stops reading
// (TCP zero window) and keeps the connection alive on EAGAIN, so a stalled
// browser used to hold loop() inside one handleClient() call until the 15s
// task watchdog rebooted the device mid page load. These helpers write to the
// socket non-blocking instead, wait for drain in short slices that keep the
// watchdog fed, and drop a client that stops draining. A healthy client is
// never cut off: the idle limit only trips when NO bytes move at all.
static const uint32_t STREAM_IDLE_LIMIT_MS = 4000;   // no bytes drained -> stalled
static const uint32_t STREAM_TOTAL_LIMIT_MS = 30000; // hard cap per response

// One TCP segment as THIS build defines it. It was 1460 - "1500 - 20 - 20" -
// which is 24 bytes past CONFIG_LWIP_TCP_MSS here, so every chunk straddled a
// segment boundary. Taken from the macro so it cannot drift from sdkconfig.
//
// Honest note on what this does and does not buy. It does NOT stop lwIP holding
// our bytes: TCP_SND_BUF is 5,760 B per stream in this build, the loop below
// refills to that same ceiling either way, and the steady state is identical
// with or without the cap. The measured win on 2026-09-20 came from the other
// half of that commit - 41,343 B of panel.css and panel.js taken out of the
// browser's first burst. Nor is there a lever to reach for: this lwIP marks
// SO_SNDBUF "Unimplemented" (lwip/sockets.h:211) and has no TCP_SNDBUF option
// at all, and TCP_SND_BUF comes from sdkconfig in a pre-built SDK. Checked,
// not assumed - an earlier note here claimed a per-socket setting was applied
// below, and nothing was.
#define WEB_SEND_CHUNK TCP_MSS

static bool writeAllGuarded(int sock, const char* data, size_t len, uint32_t totalDeadline) {
  uint32_t idleDeadline = millis() + STREAM_IDLE_LIMIT_MS;
  while (len > 0) {
    uint32_t now = millis();
    if ((int32_t)(now - totalDeadline) >= 0 || (int32_t)(now - idleDeadline) >= 0) {
      return false; // client stalled
    }
    esp_task_wdt_reset();
    // One segment at a time, never the whole file. Offering lwIP all 38 KB of
    // panel.js lets it buffer as much as its window allows, and those buffers
    // come out of the internal heap the radio needs - measured 2026-09-20: one
    // portal load in a real browser cost seventeen failed 1,626 B allocations
    // in the Wi-Fi task and left 556 B of internal heap. A segment is the
    // largest amount that can leave in one packet anyway, so nothing is lost by
    // offering only that much and waiting for it to drain.
    const size_t chunk = len < WEB_SEND_CHUNK ? len : WEB_SEND_CHUNK;
    for (uint32_t w0 = millis(); !webPieceMayGo(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT), millis() - w0); delay(10)) {
      esp_task_wdt_reset();
      idleDeadline = millis() + STREAM_IDLE_LIMIT_MS;
    }
    if (netInFlight(sock) > webInFlightMost(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT), TCP_MSS, TCP_SND_BUF)) { delay(2); continue; }   // the deadlines above go on: a client that confirms nothing is dropped
    int sent = send(sock, data, chunk, MSG_DONTWAIT);
    if (sent > 0) {
      data += sent;
      len -= (size_t)sent;
      idleDeadline = millis() + STREAM_IDLE_LIMIT_MS;
      continue;
    }
    if (sent < 0 && errno != EAGAIN) return false; // client gone
    // Send buffer full - wait for the client to drain it (200ms slices so the
    // watchdog stays fed while we wait).
    fd_set wset;
    FD_ZERO(&wset);
    FD_SET(sock, &wset);
    struct timeval tv = {0, 200000};
    if (select(sock + 1, nullptr, &wset, nullptr, &tv) < 0) return false;
  }
  return true;
}

// A whole response body, after whatever headers are already queued: bounded
// blocking, watchdog fed, stalled client dropped. server.send() with a body
// does none of that.
static void sendBytesGuarded(int code, const char* contentType, const char* data, size_t len) {
  server.setContentLength(len);
  server.send(code, contentType, "");
  WiFiClient client = server.client();
  int sock = client.fd();
  if (sock < 0 ||
      !writeAllGuarded(sock, data, len, millis() + STREAM_TOTAL_LIMIT_MS)) {
    client.stop(); // stalled client - drop it, keep the clock alive
  }
}

static void sendJsonGuarded(int code, const String& json) {
  sendJsonBytesGuarded(code, json.c_str(), json.length());
}

void sendJsonBytesGuarded(int code, const char* data, size_t len, bool cors) {
  netMarkHttp();
  if (cors) server.sendHeader("Access-Control-Allow-Origin", "*");
  sendBytesGuarded(code, "application/json", data, len);
}

// A body too large for any buffer this board should hold, read a piece at a
// time and sent as it is read: GET /api/firmware/image (the running app,
// megabytes) and GET /api/lua/source (a script, up to LUA_USER_SRC_MAX). The
// same guarantees as sendBytesGuarded - non-blocking writes, the watchdog fed,
// a client that stops draining dropped - because it is the same writer.
//
// The piece is on the loop task's stack, and that is deliberate. esp_flash_read
// reads straight into the caller's buffer only when the buffer is in internal
// DRAM (IDF 4.4.7 hal/spi_flash_hal_iram.c:153-158, supports_direct_read); for
// a PSRAM buffer it takes a bounce buffer from the internal heap on every call
// (spi_flash/spi_flash_os_func_app.c:172-191, get_buffer_malloc) - the heap the
// radio's receive buffers come from. A piece on the stack costs that heap
// nothing, and a static one would cost it for ever.
//
// 1,024 B is **our choice**: under one TCP segment (WEB_SEND_CHUNK, TCP_MSS =
// 1,436 here), so each piece leaves in one send(), and small beside the
// -Wstack-usage=2048 ratchet (platformio.ini) on the loop task's 8,192 B
// (CONFIG_ARDUINO_LOOP_STACK_SIZE); this function's frame is 1,120 B by
// -fstack-usage. Measured on the twin (2026-09-30, uxTaskGetStackHighWaterMark
// around the call): the image left the loop task's lowest free stack where the
// portal's routes had put it, 4,948 B; a script, read through LittleFS, took
// it to 3,876 B, the deepest the loop went in that run. A smaller piece means
// more flash reads, and every one of them disables the cache and holds the
// other core for its length (esp_flash_read -> spi1_start -> cache_disable,
// spi_flash_os_func_app.c:95-117).
#define WEB_STREAM_PIECE 1024

bool sendStreamGuarded(int code, const char* contentType, uint32_t len, WebStreamRead read, void* ctx,
                       uint32_t totalMs) {
  server.setContentLength(len);
  server.send(code, contentType, "");
  WiFiClient client = server.client();
  const int sock = client.fd();
  const uint32_t deadline = millis() + (totalMs ? totalMs : STREAM_TOTAL_LIMIT_MS);
  uint8_t piece[WEB_STREAM_PIECE];
  bool ok = sock >= 0;
  for (uint32_t off = 0; ok && off < len;) {
    const size_t n = (len - off) < sizeof(piece) ? (size_t)(len - off) : sizeof(piece);
    ok = read(ctx, off, piece, n) && writeAllGuarded(sock, (const char*)piece, n, deadline);
    off += n;
  }
  // The headers, Content-Length among them, left before the first read, so a
  // failure part-way cannot become an error status any more: the body stops
  // short. As in sendBytesGuarded, stop() releases only this copy of the
  // client; handleClient() closes the connection when the handler returns.
  if (!ok) client.stop();
  // Marked once, at the end: the quiet window a fetch waits for (net_turns.h)
  // has to start when the last piece was offered, not seconds earlier when the
  // request came in, or a fetch would start while lwIP still holds the tail.
  netMarkHttp();
  return ok;
}

// ---- GET /api/firmware/image ----
// The application this panel is running, byte for byte as it sits in its OTA
// slot: what `pio run` writes as firmware.bin and a release ships as
// OTA_ONLY_firmware-v<version>-...bin. For the twin's sync (tools/twin), so a
// twin can run whatever build its panel runs, a local one included, not only a
// release. HEAD answers the same headers with no body: the cheap way to ask
// which build this is.
//
//   X-Firmware-Version  FIRMWARE_VERSION (config.h), as /api/info and the mDNS
//                       TXT record give it. Not esp_app_desc_t.version: the
//                       prebuilt IDF libraries fix that field when they are
//                       built (esp_app_desc.c: PROJECT_VER), and in this
//                       framework it reads "esp-idf: v4.4.7 38eeba213a" in
//                       every build.
//   X-App-Elf-Sha256    esp_app_desc_t.app_elf_sha256 in hex: the SHA-256 of
//                       the ELF this image was linked from, which esptool writes
//                       into the image (--elf-sha256-offset 0xb0, added by
//                       framework-arduinoespressif32 tools/platformio-build.py:
//                       252). tools/twin/twin.py app_elf_sha reads the same 32
//                       bytes out of an image file.
//
// The length is runningFirmwareBytes: ESP.getSketchSize(), which is
// esp_image_verify's image_len (Esp.cpp:189-204) - the 24-byte image header,
// every segment with its 8-byte header, padding to a 16-byte boundary whose
// last byte is the checksum, and the 32-byte SHA-256 when hash_appended is set (IDF 4.4.7
// bootloader_support/src/esp_image_format.c:494, 519, 863-881, 814-819). It was
// measured at boot, where the image was also verified, checksum and hash; 0
// means it did not verify (image_load zeroes its result on any failure, :255),
// and then nothing is sent. The slot cannot change under a running app: an OTA
// writes the other one.
//
// Only for a caller that sends the request header X-Twin-Sync: 1; anything else
// gets a 403 before the image is touched or memory is asked about. A web page
// cannot send it. In no-cors mode the browser drops it: that request's headers
// carry the guard "request-no-cors", which lets through only the no-CORS-
// safelisted ones (Fetch Standard, Headers). In cors mode a header outside the
// safelist sends an OPTIONS preflight first, and this server answers that with
// WebServer's 404 - no route here takes OPTIONS - so the real request never
// leaves. Without the header, any page open in a browser on this network could
// make the panel send megabytes, frozen for seconds, as often as it liked. The
// twin app's sync sends it; by hand, curl -H 'X-Twin-Sync: 1'.
//
// No Access-Control-Allow-Origin, on the image or on the refusals, unlike the
// JSON routes: a native client needs none, and no web page should be able to
// read the firmware out of a panel through a visitor's browser.
//
// The route is compiled only when no Wi-Fi password is (kFirmwareImageRoute).
//
// While the image goes, loop() is inside this handler, as it is inside /update
// during an OTA: the picture holds still and other requests wait.
// **Our choice, not a measured figure:** 120 s for the whole transfer - the
// 30 s every other response gets would need about 78 KB/s for a 2.3 MB image,
// and this is the one response that size. Not measured on a panel: the twin
// sent 2,331,024 B in 3.7 s (2026-09-30). A client that stops draining is
// still dropped after STREAM_IDLE_LIMIT_MS without progress, as everywhere else.
#define FIRMWARE_STREAM_LIMIT_MS 120000UL

static bool readRunningApp(void* ctx, uint32_t offset, uint8_t* buf, size_t len) {
  return esp_partition_read((const esp_partition_t*)ctx, offset, buf, len) == ESP_OK;
}

// A refusal from this route: the JSON on a GET, its headers alone on a HEAD
// (WebServer sends whatever body it is given, whatever the method), and no
// Access-Control-Allow-Origin on either - sendJsonGuarded would add one.
static void firmwareImageFail(bool head, int code, const char* json) {
  netMarkHttp();
  server.sendHeader("Cache-Control", "no-store");
  const size_t n = strlen(json);
  if (head) {
    server.setContentLength(n);
    server.send(code, "application/json", "");
    return;
  }
  sendBytesGuarded(code, "application/json", json, n);
}

static void handleFirmwareImage() {
  const bool head = server.method() == HTTP_HEAD;
  // The door first: a refusal costs nothing, and a request that cannot get in
  // should not count against the memory back-off either.
  if (server.header("X-Twin-Sync") != "1") {
    firmwareImageFail(head, 403,
                      "{\"success\":false,\"error\":\"send the request header X-Twin-Sync: 1 to read the image\"}");
    return;
  }
  // Headers only cost what the refusal itself would: HEAD is never refused,
  // like handleRoot's 304.
  if (!head && webRefuseBig()) return;
  const esp_partition_t* part = esp_ota_get_running_partition();
  const uint32_t len = runningFirmwareBytes;
  if (!part || len == 0 || len > part->size) {
    firmwareImageFail(head, 500, "{\"success\":false,\"error\":\"the running image did not verify at boot\"}");
    return;
  }
  // Read through a volatile pointer, as esp_ota_get_app_elf_sha256 does
  // (esp_app_desc.c:78-101): the field is zero at compile time and written by
  // esptool afterwards. That function keeps only CONFIG_APP_RETRIEVE_LEN_ELF_SHA
  // = 16 hex digits of it in this build's sdkconfig, so it cannot be used here.
  const volatile uint8_t* elf = esp_ota_get_app_description()->app_elf_sha256;
  char sha[65];
  for (int i = 0; i < 32; i++) snprintf(sha + 2 * i, 3, "%02x", (unsigned)elf[i]);
  server.sendHeader("X-Firmware-Version", FIRMWARE_VERSION);
  server.sendHeader("X-App-Elf-Sha256", sha);
  server.sendHeader("Content-Disposition", "attachment; filename=\"firmware-" FIRMWARE_VERSION ".bin\"");
  server.sendHeader("Cache-Control", "no-store");
  if (head) {
    netMarkHttp();
    server.setContentLength(len);
    server.send(200, "application/octet-stream", "");
    return;
  }
  const uint32_t t0 = millis();
  const bool ok = sendStreamGuarded(200, "application/octet-stream", len, readRunningApp, (void*)part,
                                    FIRMWARE_STREAM_LIMIT_MS);
  dbgLogf("[web] firmware image from %s: %u B %s in %u ms\n", part->label, (unsigned)len,
          ok ? "sent" : "cut short", (unsigned)(millis() - t0));
}

// Send a gzip blob from web_assets.h (tools/web_assets_gen.py). Every browser
// takes gzip, and no uncompressed copy is kept: the 4MB boards have no room for
// two. PROGMEM is memory-mapped on ESP32, so the blob feeds send() directly.
//
// While the Wi-Fi task is failing its own allocations, these blobs are refused
// instead of sent: they are the kilobytes that take seconds under load and keep
// the queue fed, and the radio's buffers matter more than this second's repaint
// (web_heap_backoff.h has the measurement and the reasoning). The socket is
// dropped with the refusal so the queue drains at once. The small JSON routes
// are never refused - /api/info is how anyone finds out what is happening.
static uint32_t s_webRefused = 0, s_webRefusedInARow = 0, s_webLastRefuseMs = 0;
uint32_t webRefusedCount() { return s_webRefused; }

// Called first in each big-blob handler, before any header of its own is
// queued: a 503 must not carry the page's ETag, and WebServer has no way to
// take a header back. Returns true when it has already answered.
//
// The socket is not closed here. `server.client()` hands back a copy, so
// stopping it releases that copy and nothing else (WiFiClient.cpp: the fd goes
// with the last WiFiClientSocketHandle reference, and the server still holds
// one). It needs no help: with 2.0.17's keep-alive branch commented out,
// handleClient() assigns `_currentClient = WiFiClient()` as soon as the handler
// returns, which closes it. This path is not free of allocation either - the
// headers and the reply build half a dozen Strings - but that is kilobytes
// saved against the blob it replaces.
bool webBusyRefuse() { return webRefuseBig(); }

static bool webRefuseBig() {
  extern uint32_t allocFailWifiAgeMs();
  // A background fetch is on the network: it is holding 12-16 KB of internal
  // RAM and this response would want 9-15 KB more. Refuse now, cheaply, and let
  // the browser come back in a second - the fetch is over in seconds and ends
  // itself, so the refusal streak that guards against a starving radio must NOT
  // apply here: its eighth refusal would let 38 KB through in the middle of a
  // TLS handshake, which is the one moment this exists to prevent.
  // Either the network is busy, or the memory from the last client has not
  // come back yet. Both mean the same thing to a big response: wait your turn.
#if defined(NET_TX_STATIC)
  // What goes out goes by the Sense (src/net/tls_client.h), and Wi-Fi has its buffers for sending: only the memory counts. The
  // lock is held while the agent thinks, and for a rock song that shut the portal for more than a minute (2026-12-27).
  const bool taken = false;
#else
  const bool taken = netLockBusy();
#endif
  if (taken || webHeapTooTight(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                      heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT),
                      nbAllMigrated(), heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT))) {
    s_webRefused++;
    netMarkHttp();
    server.sendHeader("Retry-After", "1");
    server.sendHeader("Cache-Control", "no-store");
    server.setContentLength(0);
    server.send(503, "text/plain", "");
    return true;
  }
  // A streak left over from an earlier episode is dropped first
  // (web_heap_backoff.h says why it is keyed on time, not on a sampled flag).
  s_webRefusedInARow = webHeapStreakNow(s_webRefusedInARow, millis() - s_webLastRefuseMs);
  if (!webHeapBackoffActive(allocFailWifiAgeMs(), s_webRefusedInARow)) {
    s_webRefusedInARow = 0;
    return false;
  }
  s_webRefused++;
  s_webRefusedInARow++;
  s_webLastRefuseMs = millis();
  netMarkHttp();
  server.sendHeader("Retry-After", "1");
  server.sendHeader("Cache-Control", "no-store");
  server.setContentLength(0);
  server.send(503, "text/plain", "");
  return true;
}

// Precondition: call webRefuseBig() first and return if it answered. This
// function is no longer self-guarding - the check moved out so a 503 cannot
// carry a header the handler had already queued.
static void sendGzip(const uint8_t* gz, size_t len, const char* contentType, const char* cacheControl) {
  netMarkHttp();
  server.sendHeader("Cache-Control", cacheControl);
  server.sendHeader("Content-Encoding", "gzip");
  sendBytesGuarded(200, contentType, (const char*)gz, len);
}

// GET / - the page. It has no version in its URL, so unlike the assets it is not
// kept for a year: the browser asks every time, and the ETag gets it a 304 until
// a firmware with a different page is running.
void handleRoot() {
  // The conditional GET goes first, before any refusal. A 304 is headers only -
  // about the same bytes as the refusal itself - so refusing one saves nothing,
  // and it would take the portal away from exactly the browser that already has
  // the page cached: the owner coming back to see what is wrong. It would also
  // spend one of the refusal streak's slots on a request that never needed it.
  // The ETag is set inside each branch, so the 503 path still carries none.
  if (server.header("If-None-Match") == WEB_INDEX_ETAG) {
    netMarkHttp();
    server.sendHeader("ETag", WEB_INDEX_ETAG);
    server.sendHeader("Cache-Control", "no-cache");
    // No body. WebServer writes a Content-Length regardless; let it describe the
    // page the browser already holds rather than claim an empty one.
    server.setContentLength(sizeof(WEB_INDEX_GZ));
    server.send(304, "text/html", "");
    return;
  }
  if (webRefuseBig()) return;
  server.sendHeader("ETag", WEB_INDEX_ETAG);
  sendGzip(WEB_INDEX_GZ, sizeof(WEB_INDEX_GZ), "text/html", "no-cache");
}

// The assets, versioned by a hash of their bytes (?v=), and the icon: cached
// hard by the browser, fetched once.
static void streamStatic(const uint8_t* gz, size_t len, const char* contentType) {
  if (webRefuseBig()) return;
  sendGzip(gz, len, contentType, "public, max-age=31536000, immutable");
}

void handlePortalCss() {
  streamStatic(WEB_PORTAL_CSS_GZ, sizeof(WEB_PORTAL_CSS_GZ), "text/css");
}

void handlePortalJs() {
  streamStatic(WEB_PORTAL_JS_GZ, sizeof(WEB_PORTAL_JS_GZ), "application/javascript");
}

// The two languages of every page (src/web/lang). No version in its address, since pages of every module ask for it: a 304 mostly.
static void handleLang() {
  server.sendHeader("ETag", "\"" LANG_VER "\"");
  if (server.header("If-None-Match") == "\"" LANG_VER "\"") { netMarkHttp(); server.sendHeader("Cache-Control", "no-cache"); server.send(304, "application/javascript", ""); return; }
  sendGzip(kLangJs, sizeof(kLangJs), "application/javascript", "no-cache");
}

void handleFavicon() {
  streamStatic(WEB_FAVICON_GZ, sizeof(WEB_FAVICON_GZ), "image/svg+xml");
}

#if defined(CONTROL_ENCODER_ENABLED)
static void handlePanelCss() {
  streamStatic(WEB_PANEL_CSS_GZ, sizeof(WEB_PANEL_CSS_GZ), "text/css");
}

static void handlePanelJs() {
  streamStatic(WEB_PANEL_JS_GZ, sizeof(WEB_PANEL_JS_GZ), "application/javascript");
}
#endif

// Parse an "HH:MM" time-input value into hour (0-23) + minute (0-59). Returns
// false (leaving outputs untouched) if the string is malformed or out of range.
static bool parseHHMM(const String &v, uint8_t &hour, uint8_t &minute) {
 int colon = v.indexOf(':');
 if (colon < 1) return false;
 int h = v.substring(0, colon).toInt();
 int m = v.substring(colon + 1).toInt();
 if (h < 0 || h > 23 || m < 0 || m > 59) return false;
 hour = (uint8_t)h;
 minute = (uint8_t)m;
 return true;
}

void handleSave() {
  if (webOriginForeign()) {   // a urlencoded POST needs no preflight: another site's page could send one
    server.send(403, "application/json", "{\"success\":false,\"error\":\"refused: this request came from another origin\"}");
    return;
  }
  // Writing settings parses a form, touches NVS and answers - heavy, and the
  // owner's panel hung on exactly this (a brightness change) while the rail
  // board was fetching. It waits its turn like everything else.
  if (webRefuseBig()) return;
 if (server.hasArg("cycleConfig")) {
   String cycle = server.arg("cycleConfig"); CycleEntry checked[CYCLE_COUNT];
   if (cycle.length() >= sizeof(settings.cycleConfig) || !parseCycleConfig(cycle.c_str(), checked)) {
     server.send(400, "application/json", "{\"success\":false,\"message\":\"Invalid rotation: enable a clock and use 5-3600 seconds\"}"); return;
   }
   strcpy(settings.cycleConfig, cycle.c_str());
 }
 if (server.hasArg("clockStyle")) {
 settings.clockStyle = server.arg("clockStyle").toInt();
 }

 // Handle new timezone region selector (value is now an index into timezone database)
 if (server.hasArg("timezoneRegion")) {
 String tzVal = server.arg("timezoneRegion");
 if (tzVal.length() > 0) {
 int idx = tzVal.toInt();
 size_t tzCount;
 const TimezoneRegion* regions = getSupportedTimezones(&tzCount);
 if (idx >= 0 && idx < (int)tzCount) {
 settings.timezoneIndex = (uint8_t)idx;
 strncpy(settings.timezoneString, regions[idx].posixString, 63);
 settings.timezoneString[63] = '\0';
 settings.gmtOffset = regions[idx].gmtOffsetMinutes;
 settings.daylightSaving = true;
 }
 }
 }

 // Legacy: handle old gmtOffset/dst fields if timezoneRegion is not set
 if (server.hasArg("gmtOffset") && strlen(settings.timezoneString) == 0) {
 settings.gmtOffset = server.arg("gmtOffset").toInt();
 }
 if (server.hasArg("dst") && strlen(settings.timezoneString) == 0) {
 settings.daylightSaving = server.arg("dst").toInt() == 1;
 }

 if (server.hasArg("use24Hour")) {
 settings.use24Hour = server.arg("use24Hour").toInt() == 1;
 }
 if (server.hasArg("dateFormat")) {
 settings.dateFormat = server.arg("dateFormat").toInt();
 }

 // Save clock position
 if (server.hasArg("clockPosition")) {
 settings.clockPosition = server.arg("clockPosition").toInt();
 }

 // Save clock offset
 if (server.hasArg("clockOffset")) {
 settings.clockOffset = server.arg("clockOffset").toInt();
 }

 // Save clock visibility checkbox
 settings.showClock = server.hasArg("showClock");

 // Save row mode selection
 if (server.hasArg("rowMode")) {
 settings.displayRowMode = server.arg("rowMode").toInt();
 }

 // Save RPM format preference
 settings.useRpmKFormat = server.hasArg("rpmKFormat");

 // Save network speed format preference
 settings.useNetworkMBFormat = server.hasArg("netMBFormat");

 // Save colon blink settings
 if (server.hasArg("colonBlinkMode")) {
 settings.colonBlinkMode = server.arg("colonBlinkMode").toInt();
 }
 if (server.hasArg("colonBlinkRate")) {
 settings.colonBlinkRate = server.arg("colonBlinkRate").toInt();
 }

 // Refresh rate is always adaptive (the manual-Hz control was removed); force Auto
 // so any value persisted by an older firmware can't pin a fixed rate. Animation
 // boost is always on (its checkbox was removed) - it is what keeps motion smooth.
 settings.refreshRateMode = 0;
 settings.boostAnimationRefresh = true;

 bool brightnessSettingsChanged = false;

 // Save display brightness
 if (server.hasArg("displayBrightness")) {
 uint8_t newBrightness = sanitizeBrightnessValue(server.arg("displayBrightness").toInt());
 if (newBrightness != settings.displayBrightness) {
 settings.displayBrightness = newBrightness;
 brightnessSettingsChanged = true;
 }
 }

 // Save scheduled dimming settings
 bool scheduledDimmingEnabled = server.hasArg("enableScheduledDimming");
 if (scheduledDimmingEnabled != settings.enableScheduledDimming) {
 settings.enableScheduledDimming = scheduledDimmingEnabled;
 brightnessSettingsChanged = true;
 } else {
 settings.enableScheduledDimming = scheduledDimmingEnabled;
 }
 if (server.hasArg("dimStartTime")) {
 uint8_t h, m;
 if (parseHHMM(server.arg("dimStartTime"), h, m) &&
     (h != settings.dimStartHour || m != settings.dimStartMinute)) {
 settings.dimStartHour = h;
 settings.dimStartMinute = m;
 brightnessSettingsChanged = true;
 }
 }
 if (server.hasArg("dimEndTime")) {
 uint8_t h, m;
 if (parseHHMM(server.arg("dimEndTime"), h, m) &&
     (h != settings.dimEndHour || m != settings.dimEndMinute)) {
 settings.dimEndHour = h;
 settings.dimEndMinute = m;
 brightnessSettingsChanged = true;
 }
 }
 if (server.hasArg("dimBrightness")) {
 uint8_t newDimBrightness = sanitizeBrightnessValue(server.arg("dimBrightness").toInt());
 if (newDimBrightness != settings.dimBrightness) {
 settings.dimBrightness = newDimBrightness;
 brightnessSettingsChanged = true;
 }
 }

 // Save scheduled power-off window
 bool scheduledOffEnabled = server.hasArg("enableScheduledOff");
 if (scheduledOffEnabled != settings.enableScheduledOff) {
 settings.enableScheduledOff = scheduledOffEnabled;
 brightnessSettingsChanged = true;
 }
 if (server.hasArg("offStartTime")) {
 uint8_t h, m;
 if (parseHHMM(server.arg("offStartTime"), h, m) &&
     (h != settings.offStartHour || m != settings.offStartMinute)) {
 settings.offStartHour = h;
 settings.offStartMinute = m;
 brightnessSettingsChanged = true;
 }
 }
 if (server.hasArg("offEndTime")) {
 uint8_t h, m;
 if (parseHHMM(server.arg("offEndTime"), h, m) &&
     (h != settings.offEndHour || m != settings.offEndMinute)) {
 settings.offEndHour = h;
 settings.offEndMinute = m;
 brightnessSettingsChanged = true;
 }
 }

 if (brightnessSettingsChanged) {
 refreshDisplayBrightnessNow();
 }

 // Save notification banner settings
 settings.notifyEnabled = server.hasArg("notifyEnabled");
 if (server.hasArg("notifyPosition")) {
 settings.notifyPosition = server.arg("notifyPosition").toInt() == 1 ? 1 : 0;
 }

 // Save weather settings (checkbox posts only when its subcard is visible, so
 // only touch the enable flag when the location fields came with the form)
 if (server.hasArg("weatherLat") && server.hasArg("weatherLon")) {
 settings.weatherEnabled = server.hasArg("weatherEnabled");
 float lat = server.arg("weatherLat").toFloat();
 float lon = server.arg("weatherLon").toFloat();
 if (lat >= -90.0f && lat <= 90.0f && lon >= -180.0f && lon <= 180.0f) {
 settings.weatherLat = lat;
 settings.weatherLon = lon;
 }
 settings.weatherUseFahrenheit = server.hasArg("weatherFahrenheit");
 if (server.hasArg("weatherApiKey")) {
 String key = server.arg("weatherApiKey");
 if (key.length() <= 32) {
 strncpy(settings.weatherApiKey, key.c_str(), 32);
 settings.weatherApiKey[32] = '\0';
 }
 }
 weatherSettingsChanged(); // wake the fetch task for the new location
 }

 // Save indoor sensor settings. Its card is dropped from builds without
 // CLIMATE_ENABLED, so nothing is touched unless its fields came with the form.
 if (server.hasArg("climateIntervalS")) {
 settings.climateEnabled = server.hasArg("climateEnabled");
 settings.climateIntervalS = climate::clampInterval(server.arg("climateIntervalS").toInt());
 settings.climateTempOffset = climate::clampOffset(lroundf(server.arg("climateTempOffset").toFloat() * 10.0f));
 settings.climateHumOffset = climate::clampOffset(lroundf(server.arg("climateHumOffset").toFloat() * 10.0f));
 settings.climateRhFollowsT = server.hasArg("climateRhFollowsT");
 if (server.hasArg("climateShow")) settings.climateShow = climate::clampShow(server.arg("climateShow").toInt());
#if defined(CLIMATE_ENABLED) && defined(MQTT_BUS_ENABLED)
 settings.climateHa = server.hasArg("climateHa");   // the switch is on the page only in these builds
#endif
#if defined(CLIMATE_ENABLED)
 climateSettingsChanged();
#endif
 }

 // Save the remote's setting. A checkbox posts nothing when it is off, so the
 // card carries a hidden marker: without it a form that never had the card
 // would read as "the owner just turned the remote off".
 if (server.hasArg("irCard")) {
   settings.irEnabled = server.hasArg("irEnabled");
#if defined(IR_ENABLED)
   irSettingsChanged();
#endif
 }

 // Save the presence radar's settings. Its card is dropped from builds without
 // PRESENCE_ENABLED, so nothing is touched unless its fields came with the form.
 if (server.hasArg("presenceScaleM")) {
 settings.presenceScaleM = presence::clampScaleM(server.arg("presenceScaleM").toInt());
 settings.presenceMirrorX = server.hasArg("presenceMirrorX");
 if (server.hasArg("presenceSource"))
 settings.presenceSource = presence::clampSource(server.arg("presenceSource").toInt());
#if defined(PRESENCE_ENABLED)
 presenceSettingsChanged();
#endif
 }

 // Save ambient screensaver settings (guard on a field that always posts so
 // a partial form can't silently disable them)
 if (server.hasArg("ambientStyle")) {
 settings.ambientEnabled = server.hasArg("ambientEnabled");
 // normalizeAmbientStyle maps the retired slots (2 lava, 4 Aquarium, 5 Burning room) and any out-of-range
 // value to 0 (Space Invaders); parse as int first so it can't wrap.
 settings.ambientStyle = normalizeAmbientStyle(server.arg("ambientStyle").toInt());
 if (settings.ambientStyle == 6 && !animFsUsable()) settings.ambientStyle = 0;
 if (server.hasArg("ambientCustomFile")) {
 String animName = server.arg("ambientCustomFile");
 if (animName.length() == 0) {
 settings.ambientCustomFile[0] = '\0';
 ambientCustomInvalidate();
 } else if (animValidName(animName.c_str())) {
 strncpy(settings.ambientCustomFile, animName.c_str(), 27);
 settings.ambientCustomFile[27] = '\0';
 ambientCustomInvalidate();
 }
 }
 if (server.hasArg("ambientStartHour")) {
 settings.ambientStartHour = server.arg("ambientStartHour").toInt() % 24;
 }
 if (server.hasArg("ambientEndHour")) {
 settings.ambientEndHour = server.arg("ambientEndHour").toInt() % 24;
 }
 settings.ambientShowClock = server.hasArg("ambientShowClock");
 settings.vizShowClock = server.hasArg("vizShowClock");
 if (server.hasArg("vizStyle")) {
   int style = server.arg("vizStyle").toInt();
   settings.vizStyle = normalizeVizStyle(style);
 }
 if (server.arg("resetScope") == "1") {
   applyScopeDefaults();
 } else {
   settings.scopeGrid = server.hasArg("scopeGrid");
   settings.scopeFill = server.hasArg("scopeFill");
   settings.scopeFlat = server.hasArg("scopeFlat");
   if (server.hasArg("scopeTrail")) settings.scopeTrail = server.arg("scopeTrail").toInt();
   if (server.hasArg("scopeGain")) settings.scopeGain = server.arg("scopeGain").toInt();
   clampScopeSettings();
 }
 }

#if defined(AUDIO_MIC_ENABLED)
 // The Sound source card. Gain and gate always post with it, so the AGC box
 // (absent when unchecked) is only read when they came.
 if (server.hasArg("micGainDb") && server.hasArg("micGateDb")) {
   if (server.hasArg("audioSource")) settings.audioSource = (uint8_t)constrain(server.arg("audioSource").toInt(), 0, 2);
   settings.micGainDb = (uint8_t)constrain(server.arg("micGainDb").toInt(), 0, AUDIO_MIC_GAIN_MAX);
   settings.micGateDb = (int8_t)constrain(server.arg("micGateDb").toInt(), AUDIO_MIC_GATE_MIN, AUDIO_MIC_GATE_MAX);
   settings.micAgc = server.hasArg("micAgc");
   audioApplySettings();
 }
#endif

#if defined(VIZ_WOW_ENABLED)
 if (server.hasArg("vizBeatFx")) settings.vizBeatFx = (uint8_t)constrain(server.arg("vizBeatFx").toInt(), 0, 100);
#endif

 // Save Mario bounce settings
 if (server.hasArg("marioBounceHeight")) {
 settings.marioBounceHeight = server.arg("marioBounceHeight").toInt();
 }
 if (server.hasArg("marioBounceSpeed")) {
 settings.marioBounceSpeed = server.arg("marioBounceSpeed").toInt();
 }
 // Save Mario smooth animation checkbox
 settings.marioSmoothAnimation = server.hasArg("marioSmoothAnimation");
 // Save Mario walk speed
 if (server.hasArg("marioWalkSpeed")) {
 settings.marioWalkSpeed = server.arg("marioWalkSpeed").toInt();
 }
 // Save Mario idle encounters
 settings.marioIdleEncounters = server.hasArg("marioIdleEncounters");
 if (server.hasArg("marioEncounterFreq")) {
 settings.marioEncounterFreq = constrain(server.arg("marioEncounterFreq").toInt(), 0, 3);
 }
 if (server.hasArg("marioEncounterSpeed")) {
 settings.marioEncounterSpeed = constrain(server.arg("marioEncounterSpeed").toInt(), 0, 2);
 }

 // Save Pong settings
 if (server.hasArg("pongBallSpeed")) {
 settings.pongBallSpeed = server.arg("pongBallSpeed").toInt();
 }
 if (server.hasArg("pongBounceStrength")) {
 settings.pongBounceStrength = server.arg("pongBounceStrength").toInt();
 }
 if (server.hasArg("pongBounceDamping")) {
 settings.pongBounceDamping = server.arg("pongBounceDamping").toInt();
 }
 if (server.hasArg("pongPaddleWidth")) {
 settings.pongPaddleWidth = server.arg("pongPaddleWidth").toInt();
 }
 settings.pongHorizontalBounce = server.hasArg("pongHorizontalBounce");
 settings.pongDigitShatter = server.hasArg("pongDigitShatter");

 // Save Pac-Man settings
 if (server.hasArg("pacmanSpeed")) {
 settings.pacmanSpeed = server.arg("pacmanSpeed").toInt();
 }
 if (server.hasArg("pacmanEatingSpeed")) {
 settings.pacmanEatingSpeed = server.arg("pacmanEatingSpeed").toInt();
 }
 if (server.hasArg("pacmanMouthSpeed")) {
 settings.pacmanMouthSpeed = server.arg("pacmanMouthSpeed").toInt();
 }
 if (server.hasArg("pacmanPelletCount")) {
 settings.pacmanPelletCount = server.arg("pacmanPelletCount").toInt();
 }
 settings.pacmanPelletRandomSpacing = server.hasArg("pacmanPelletRandomSpacing");
 settings.pacmanBounceEnabled = server.hasArg("pacmanBounceEnabled");

 // Save Space Clock settings
 if (server.hasArg("spaceCharacterType")) {
 settings.spaceCharacterType = server.arg("spaceCharacterType").toInt();
 }
 if (server.hasArg("spacePatrolSpeed")) {
 settings.spacePatrolSpeed = server.arg("spacePatrolSpeed").toInt();
 }
 if (server.hasArg("spaceAttackSpeed")) {
 settings.spaceAttackSpeed = server.arg("spaceAttackSpeed").toInt();
 }
 if (server.hasArg("spaceLaserSpeed")) {
 settings.spaceLaserSpeed = server.arg("spaceLaserSpeed").toInt();
 }
 if (server.hasArg("spaceExplosionGravity")) {
 settings.spaceExplosionGravity = server.arg("spaceExplosionGravity").toInt();
 }

 // Save TRON settings
 if (server.hasArg("tronBikeStyle")) {
   settings.tronBikeStyle = server.arg("tronBikeStyle") == "1" ? 1 : 0;
 }

 // Save Snake settings
 if (server.hasArg("snakeSpeed")) {
 settings.snakeSpeed = server.arg("snakeSpeed").toInt();
 }
 if (server.hasArg("snakeLength")) {
 settings.snakeLength = server.arg("snakeLength").toInt();
 }
 settings.snakeWallBorder = server.hasArg("snakeWallBorder");
 settings.snakeShowDate = server.hasArg("snakeShowDate");

 // Save Tetris settings
 if (server.hasArg("tetrisFallSpeed")) {
 settings.tetrisFallSpeed = server.arg("tetrisFallSpeed").toInt();
 }
 if (server.hasArg("tetrisBlockStyle")) {
 settings.tetrisBlockStyle = server.arg("tetrisBlockStyle").toInt();
 }
 settings.tetrisIdleTumble = server.hasArg("tetrisIdleTumble");
 settings.tetrisDigitBounce = server.hasArg("tetrisDigitBounce");
 settings.tetrisSmoothGame = server.hasArg("tetrisSmoothGame");
 settings.tetrisSmallClock = server.hasArg("tetrisSmallClock");
 if (server.hasArg("tetrisSmallClockPos")) {
 settings.tetrisSmallClockPos = server.arg("tetrisSmallClockPos").toInt();
 }
 if (server.hasArg("tetrisAnimStyle")) {
 settings.tetrisAnimStyle = server.arg("tetrisAnimStyle").toInt();
 }
 settings.tetrisShowDate = server.hasArg("tetrisShowDate");
 if (server.hasArg("tetrisDatePosition")) {
 settings.tetrisDatePosition = server.arg("tetrisDatePosition").toInt();
 }
 if (server.hasArg("tetrisDotSpeed")) {
 settings.tetrisDotSpeed = server.arg("tetrisDotSpeed").toInt();
 }
 if (server.hasArg("tetrisDotOrder")) {
 settings.tetrisDotOrder = server.arg("tetrisDotOrder").toInt();
 }

 // Save Asteroids settings
 if (server.hasArg("asteroidsShipSpeed")) {
 settings.asteroidsShipSpeed = server.arg("asteroidsShipSpeed").toInt();
 }
 if (server.hasArg("asteroidsRockCount")) {
 settings.asteroidsRockCount = server.arg("asteroidsRockCount").toInt();
 }
 if (server.hasArg("asteroidsRockSpeed")) {
 settings.asteroidsRockSpeed = server.arg("asteroidsRockSpeed").toInt();
 }
 settings.asteroidsShowDate = server.hasArg("asteroidsShowDate");
 settings.asteroidsTransparent = server.hasArg("asteroidsTransparent");

 // Save Dino Runner settings
 if (server.hasArg("dinoSpeed")) {
 settings.dinoSpeed = server.arg("dinoSpeed").toInt();
 }
 if (server.hasArg("dinoCactusFreq")) {
 settings.dinoCactusFreq = server.arg("dinoCactusFreq").toInt();
 }
 settings.dinoShowClouds = server.hasArg("dinoShowClouds");
 settings.dinoShowDate = server.hasArg("dinoShowDate");

 // Matrix Rain settings
 if (server.hasArg("matrixRainSpeed")) {
 settings.matrixRainSpeed = server.arg("matrixRainSpeed").toInt();
 }
 if (server.hasArg("matrixRainDensity")) {
 settings.matrixRainDensity = server.arg("matrixRainDensity").toInt();
 }
 settings.matrixShowDate = server.hasArg("matrixShowDate");
 settings.matrixTransparent = server.hasArg("matrixTransparent");

 // Save network configuration
 if (server.hasArg("deviceName")) {
   String name = server.arg("deviceName");
   name.trim();
   if (name.length() > 0 && name.length() <= 31) {
     // Sanitize: only allow letters, numbers, hyphens
     bool valid = true;
     for (unsigned int i = 0; i < name.length(); i++) {
       char c = name.charAt(i);
       if (!isalnum(c) && c != '-') { valid = false; break; }
     }
     if (valid && isalpha(name.charAt(0))) {
       bool nameChanged = (strcmp(settings.deviceName, name.c_str()) != 0);
       safeCopyString(settings.deviceName, name.c_str(), sizeof(settings.deviceName));
       if (nameChanged) {
         initMDNS();  // Re-register mDNS with new name
         netApplyHostname();
       }
     }
   }
 }
 settings.showIPAtBoot = server.hasArg("showIPAtBoot");
 bool previousStaticIPSetting = settings.useStaticIP;
 if (server.hasArg("useStaticIP")) {
 settings.useStaticIP = server.arg("useStaticIP").toInt() == 1;
 }
 if (server.hasArg("staticIP")) {
 String ipStr = server.arg("staticIP");
 if (ipStr.length() > 0 && validateIP(ipStr.c_str())) {
 safeCopyString(settings.staticIP, ipStr.c_str(), sizeof(settings.staticIP));
 } else if (ipStr.length() > 0) {
 Serial.println("WARNING: Invalid static IP format, ignoring");
 }
 }
 if (server.hasArg("gateway")) {
 String ipStr = server.arg("gateway");
 if (ipStr.length() > 0 && validateIP(ipStr.c_str())) {
 safeCopyString(settings.gateway, ipStr.c_str(), sizeof(settings.gateway));
 } else if (ipStr.length() > 0) {
 Serial.println("WARNING: Invalid gateway format, ignoring");
 }
 }
 if (server.hasArg("subnet")) {
 String ipStr = server.arg("subnet");
 if (ipStr.length() > 0 && validateIP(ipStr.c_str())) {
 safeCopyString(settings.subnet, ipStr.c_str(), sizeof(settings.subnet));
 } else if (ipStr.length() > 0) {
 Serial.println("WARNING: Invalid subnet format, ignoring");
 }
 }
 if (server.hasArg("dns1")) {
 String ipStr = server.arg("dns1");
 if (ipStr.length() > 0 && validateIP(ipStr.c_str())) {
 safeCopyString(settings.dns1, ipStr.c_str(), sizeof(settings.dns1));
 } else if (ipStr.length() > 0) {
 Serial.println("WARNING: Invalid DNS1 format, ignoring");
 }
 }
 if (server.hasArg("dns2")) {
 String ipStr = server.arg("dns2");
 if (ipStr.length() > 0 && validateIP(ipStr.c_str())) {
 safeCopyString(settings.dns2, ipStr.c_str(), sizeof(settings.dns2));
 } else if (ipStr.length() > 0) {
 Serial.println("WARNING: Invalid DNS2 format, ignoring");
 }
 }
 // NTP servers accept hostname or IP; empty falls back to the default.
 if (server.hasArg("ntpServer1")) {
 String s = server.arg("ntpServer1");
 s.trim();
 safeCopyString(settings.ntpServer1, s.c_str(), sizeof(settings.ntpServer1));
 }
 if (server.hasArg("ntpServer2")) {
 String s = server.arg("ntpServer2");
 s.trim();
 safeCopyString(settings.ntpServer2, s.c_str(), sizeof(settings.ntpServer2));
 }

 // Save custom labels
 for (int i = 0; i < MAX_METRICS; i++) {
 String labelArg = "label_" + String(i + 1);
 if (server.hasArg(labelArg)) {
 String label = server.arg(labelArg);
 label.trim();
 if (label.length() > 0) {
 strncpy(settings.metricLabels[i], label.c_str(), METRIC_NAME_LEN - 1);
 settings.metricLabels[i][METRIC_NAME_LEN - 1] = '\0';
 } else {
 settings.metricLabels[i][0] = '\0'; // Empty = use Python name
 }
 }
 }

 // Save metric display order
 for (int i = 0; i < MAX_METRICS; i++) {
 String orderArg = "order_" + String(i + 1);
 if (server.hasArg(orderArg)) {
 settings.metricOrder[i] = server.arg(orderArg).toInt();
 }
 }

 // Save metric companions
 for (int i = 0; i < MAX_METRICS; i++) {
 String companionArg = "companion_" + String(i + 1);
 if (server.hasArg(companionArg)) {
 settings.metricCompanions[i] = server.arg(companionArg).toInt();
 } else {
 settings.metricCompanions[i] = 0; // No companion
 }
 }

 // Save metric positions
 for (int i = 0; i < MAX_METRICS; i++) {
 String positionArg = "position_" + String(i + 1);
 if (server.hasArg(positionArg)) {
 settings.metricPositions[i] = server.arg(positionArg).toInt();
 } else {
 settings.metricPositions[i] = 255; // Default: None/Hidden
 }
 }

 // Save progress bar settings
 for (int i = 0; i < MAX_METRICS; i++) {
 String barPosArg = "barPosition_" + String(i + 1);
 String minArg = "barMin_" + String(i + 1);
 String maxArg = "barMax_" + String(i + 1);
 String widthArg = "barWidth_" + String(i + 1);
 String offsetArg = "barOffset_" + String(i + 1);

 if (server.hasArg(barPosArg)) {
 settings.metricBarPositions[i] = server.arg(barPosArg).toInt();
 } else {
 settings.metricBarPositions[i] = 255; // Default: No bar
 }

 if (server.hasArg(minArg)) {
 settings.metricBarMin[i] = server.arg(minArg).toInt();
 }
 if (server.hasArg(maxArg)) {
 settings.metricBarMax[i] = server.arg(maxArg).toInt();
 }
 if (server.hasArg(widthArg)) {
 settings.metricBarWidths[i] = server.arg(widthArg).toInt();
 } else {
 settings.metricBarWidths[i] = 60; // Default width
 }
 if (server.hasArg(offsetArg)) {
 settings.metricBarOffsets[i] = server.arg(offsetArg).toInt();
 } else {
 settings.metricBarOffsets[i] = 0; // Default: no offset
 }
 }

 // Hide out-of-range positions based on display mode
 int maxPositions;
 if (settings.displayRowMode == 0) maxPositions = 10;       // 5 rows x 2 cols
 else if (settings.displayRowMode == 1) maxPositions = 12;   // 6 rows x 2 cols
 else if (settings.displayRowMode == 2) maxPositions = 2;    // Large 2-row
 else maxPositions = 3;                                       // Large 3-row

 for (int i = 0; i < MAX_METRICS; i++) {
   if (settings.metricPositions[i] != 255 && settings.metricPositions[i] >= maxPositions) {
     settings.metricPositions[i] = 255; // Hide
   }
   if (settings.metricBarPositions[i] != 255 && settings.metricBarPositions[i] >= maxPositions) {
     settings.metricBarPositions[i] = 255; // Hide bars
   }
 }

 // Apply labels, order, companions, positions, and progress bars to current metrics in memory
 for (int i = 0; i < metricData.count; i++) {
 Metric& m = metricData.metrics[i];
 if (m.id > 0 && m.id <= MAX_METRICS) {
 // Apply custom label if set
 if (settings.metricLabels[m.id - 1][0] != '\0') {
 strncpy(m.label, settings.metricLabels[m.id - 1], METRIC_NAME_LEN - 1);
 m.label[METRIC_NAME_LEN - 1] = '\0';
 } else {
 strncpy(m.label, m.name, METRIC_NAME_LEN - 1);
 m.label[METRIC_NAME_LEN - 1] = '\0';
 }

 // Apply display order
 m.displayOrder = settings.metricOrder[m.id - 1];

 // Apply companion metric
 m.companionId = settings.metricCompanions[m.id - 1];

 // Apply position assignment
 m.position = settings.metricPositions[m.id - 1];

 // Apply progress bar settings
 m.barPosition = settings.metricBarPositions[m.id - 1];
 m.barMin = settings.metricBarMin[m.id - 1];
 m.barMax = settings.metricBarMax[m.id - 1];
 m.barWidth = settings.metricBarWidths[m.id - 1];
 m.barOffsetX = settings.metricBarOffsets[m.id - 1];

 // Store/update the metric name for future validation
 strncpy(settings.metricNames[m.id - 1], m.name, METRIC_NAME_LEN - 1);
 settings.metricNames[m.id - 1][METRIC_NAME_LEN - 1] = '\0';
 }
 }

 // Validate settings bounds before saving
 assertBounds(settings.clockStyle, 0, 16, "clockStyle");
 assertBounds(settings.gmtOffset, -720, 840, "gmtOffset"); // -12h to +14h in minutes
 assertBounds(settings.clockPosition, 0, 2, "clockPosition");
 assertBounds(settings.displayRowMode, 0, 3, "displayRowMode");
 assertBounds(settings.colonBlinkMode, 0, 2, "colonBlinkMode");
 assertBounds(settings.colonBlinkRate, 5, 50, "colonBlinkRate");
 assertBounds(settings.refreshRateMode, 0, 1, "refreshRateMode");
 assertBounds(settings.refreshRateHz, 1, 60, "refreshRateHz");
 assertBounds(settings.marioBounceHeight, 10, 80, "marioBounceHeight");
 assertBounds(settings.marioBounceSpeed, 2, 15, "marioBounceSpeed");
 assertBounds(settings.marioWalkSpeed, 15, 35, "marioWalkSpeed");
 assertBounds(settings.pongBallSpeed, 16, 30, "pongBallSpeed");
 assertBounds(settings.pongBounceStrength, 1, 8, "pongBounceStrength");
 assertBounds(settings.pongBounceDamping, 50, 95, "pongBounceDamping");
 assertBounds(settings.pongPaddleWidth, 10, 40, "pongPaddleWidth");
 assertBounds(settings.pacmanSpeed, 5, 30, "pacmanSpeed");
 assertBounds(settings.pacmanEatingSpeed, 10, 50, "pacmanEatingSpeed");
 assertBounds(settings.pacmanMouthSpeed, 5, 20, "pacmanMouthSpeed");
 assertBounds(settings.pacmanPelletCount, 0, 20, "pacmanPelletCount");
 assertBounds(settings.spaceCharacterType, 0, 1, "spaceCharacterType");
 assertBounds(settings.spacePatrolSpeed, 2, 15, "spacePatrolSpeed");
 assertBounds(settings.spaceAttackSpeed, 10, 40, "spaceAttackSpeed");
 assertBounds(settings.spaceLaserSpeed, 20, 80, "spaceLaserSpeed");
 assertBounds(settings.spaceExplosionGravity, 3, 10, "spaceExplosionGravity");
 assertBounds(settings.snakeSpeed, 5, 30, "snakeSpeed");
 assertBounds(settings.snakeLength, 4, 12, "snakeLength");
 assertBounds(settings.tetrisFallSpeed, 5, 30, "tetrisFallSpeed");
 assertBounds(settings.tetrisBlockStyle, 0, 1, "tetrisBlockStyle");
 assertBounds(settings.tetrisAnimStyle, 0, 1, "tetrisAnimStyle");
 assertBounds(settings.tetrisDatePosition, 0, 1, "tetrisDatePosition");
 assertBounds(settings.tetrisDotSpeed, 5, 30, "tetrisDotSpeed");
 assertBounds(settings.tetrisDotOrder, 0, 1, "tetrisDotOrder");
 assertBounds(settings.tetrisSmallClockPos, 0, 1, "tetrisSmallClockPos");
 assertBounds(settings.asteroidsShipSpeed, 5, 25, "asteroidsShipSpeed");
 assertBounds(settings.asteroidsRockCount, 1, 4, "asteroidsRockCount");
 assertBounds(settings.asteroidsRockSpeed, 3, 20, "asteroidsRockSpeed");
 assertBounds(settings.dinoSpeed, 5, 30, "dinoSpeed");
 assertBounds(settings.dinoCactusFreq, 0, 2, "dinoCactusFreq");
 assertBounds(settings.matrixRainSpeed, 5, 30, "matrixRainSpeed");
 assertBounds(settings.matrixRainDensity, 0, 2, "matrixRainDensity");

 // Sprite colors. Written straight into settings.spriteColors[] (read every
 // frame by SPRITE_COLOR), so the change is live; saveSettings() persists it.
 // No reboot (colors are not a network change).
 if (server.arg("resetSpriteColors") == "1") {
   for (int i = 0; i < COL_COUNT; i++) settings.spriteColors[i] = SPRITE_COLOR_DEFAULTS[i];
 } else {
   for (int slot = 0; slot < COL_COUNT; slot++) {
     String key = "color_" + String(slot);
     if (!server.hasArg(key)) continue;
     String v = server.arg(key);
     if (v.length() != 7 || v[0] != '#') continue;   // require exactly #RRGGBB
     bool ok = true;
     for (int k = 1; k < 7; k++) { if (!isxdigit((int)v[k])) { ok = false; break; } }
     if (!ok) continue;
     long rgb = strtol(v.c_str() + 1, nullptr, 16);
     uint8_t r8 = (rgb >> 16) & 0xFF, g8 = (rgb >> 8) & 0xFF, b8 = rgb & 0xFF;
     settings.spriteColors[slot] = ((r8 >> 3) << 11) | ((g8 >> 2) << 5) | (b8 >> 3);
   }
 }

 // Apply the scope reset after posted color fields so they cannot undo it.
 if (server.hasArg("ambientStyle") && server.arg("resetScope") == "1") {
   settings.spriteColors[COL_SCOPE_GRID] = SPRITE_COLOR_DEFAULTS[COL_SCOPE_GRID];
   settings.spriteColors[COL_SCOPE_TRACE] = SPRITE_COLOR_DEFAULTS[COL_SCOPE_TRACE];
   settings.spriteColors[COL_SCOPE_PEAK] = SPRITE_COLOR_DEFAULTS[COL_SCOPE_PEAK];
 }

 saveSettings();
 applyTimezone();
 ntpSynced = false; // Force NTP resync after timezone change

 // Reset every clock's animation state (one source of truth in
 // clock_globals.cpp; also clears time_overridden and Pac-Man eat-queue
 // residue).
 resetClockAnimationState();

 // Check if network settings changed - if so, restart is required
 bool networkChanged = (previousStaticIPSetting != settings.useStaticIP);

 // Return JSON response for AJAX
 String json = "{\"success\":true,\"networkChanged\":" + String(networkChanged ? "true" : "false") + "}";
 sendJsonGuarded(200, json);

 // If network settings changed, restart after a delay
 if (networkChanged) {
 delay(1000); // Give time for response to be sent
 Serial.println("Network settings changed, restarting...");
 ESP.restart();
 }
}

static bool hostIsPanels(const String &hostPort) {
  const int colon = hostPort.lastIndexOf(':');
  const String h = colon > 0 ? hostPort.substring(0, colon) : hostPort;
  if (!h.length()) return false;
  if (h.endsWith(".local") || h == "localhost") return true;   // the browser resolves localhost itself: no rebinding
  for (size_t i = 0; i < h.length(); i++)
    if (!(isdigit((unsigned char)h[i]) || h[i] == '.')) return false;
  return true;                          // an IPv4 literal
}

bool webHostForeign() {
  const String host = server.hostHeader();
  return host.length() && !hostIsPanels(host);
}

bool webOriginForeign() {
  if (!server.hasHeader("Origin")) return false;   // not a browser: curl, tools/agent, the twin app
  const String o = server.header("Origin");
  // A browser that hides where a request came from sends "null": the Fetch
  // standard does for a non-cors request under no-referrer, or from https to
  // http, and a sandboxed iframe's origin is opaque. The portal never does - it
  // is served over http and asks its own address - so null is a stranger
  // (the 2026-09-30 delta audit). A local .html file (file://) cannot write.
  if (!o.length() || o == "null") return true;
  const String host = server.hostHeader();
  return !(host.length() && hostIsPanels(host) && o == String("http://") + host);
}

// POST /reset {"confirm":"factory-reset"}. Three doors, each closing a way a
// stranger's page could reach it: POST only (an <img> or a link is a GET);
// Content-Type application/json (a cross-site JSON POST needs a CORS preflight,
// and no route here answers OPTIONS); the Origin, when a browser sends one,
// naming this panel (webOriginForeign). The confirmation in the body keeps an
// accidental POST from any tool from wiping the board.
void handleReset() {
 if (webOriginForeign()) {
   sendJsonGuarded(403, "{\"success\":false,\"error\":\"refused: this request came from another origin\"}");
   return;
 }
 if (!server.header("Content-Type").startsWith("application/json") || !server.hasArg("plain")) {
   sendJsonGuarded(415, "{\"success\":false,\"error\":\"send application/json {\\\"confirm\\\":\\\"factory-reset\\\"}\"}");
   return;
 }
 {
   JsonDocument in(webJsonAllocator());
   if (server.arg("plain").length() > 256 || deserializeJson(in, server.arg("plain")) ||
       strcmp(in["confirm"] | "", "factory-reset") != 0) {
     sendJsonGuarded(400, "{\"success\":false,\"error\":\"the body must be {\\\"confirm\\\":\\\"factory-reset\\\"}\"}");
     return;
   }
 }
 String html = R"rawliteral(
<!DOCTYPE html><html><head><title>Factory Reset</title><style> body{font-family:Arial;background:#1a1a2e;color:#e94560;display:flex;justify-content:center;align-items:center;height:100vh;margin:0}.msg{text-align:center}</style></head><body><div class="msg"><h1>&#128260;</h1><p>Factory reset in progress...<br>All settings erased.<br>Connect to "PixelClock-Setup" to reconfigure.</p></div></body></html>
)rawliteral";

 // Send HTML (small page)
 server.send(200, "text/html", html);
 delay(1000);

 // Erase all application settings from NVS
 preferences.begin("pcmonitor", false);
 preferences.clear();
 preferences.end();

#if defined(AGENT_ENABLED)
 agentForget();
#endif

 // Erase WiFi credentials
 wifiManager.resetSettings();

 ESP.restart();
}

// Export configuration as JSON
// Every setting of the portal. keys: the services' keys too, for the owner's own copy; without them for the SD card.
String exportConfigJson(bool keys) {
 String json = "{";

 // Clock settings
 json += "\"cycleConfig\":\"" + String(settings.cycleConfig) + "\",";
 json += "\"clockStyle\":" + String(settings.clockStyle) + ",";
 json += "\"tronBikeStyle\":" + String(settings.tronBikeStyle) + ",";
 json += "\"timezoneString\":\"" + String(settings.timezoneString) + "\",";
 json += "\"gmtOffset\":" + String(settings.gmtOffset) + ",";
 json += "\"daylightSaving\":" + String(settings.daylightSaving ? "true" : "false") + ",";
 json += "\"use24Hour\":" + String(settings.use24Hour ? "true" : "false") + ",";
 json += "\"dateFormat\":" + String(settings.dateFormat) + ",";
 json += "\"clockPosition\":" + String(settings.clockPosition) + ",";
 json += "\"clockOffset\":" + String(settings.clockOffset) + ",";
 json += "\"showClock\":" + String(settings.showClock ? "true" : "false") + ",";
 json += "\"displayRowMode\":" + String(settings.displayRowMode) + ",";
 json += "\"useRpmKFormat\":" + String(settings.useRpmKFormat ? "true" : "false") + ",";
 json += "\"useNetworkMBFormat\":" + String(settings.useNetworkMBFormat ? "true" : "false") + ",";
 json += "\"deviceName\":\"" + String(settings.deviceName) + "\",";
 json += "\"showIPAtBoot\":" + String(settings.showIPAtBoot ? "true" : "false") + ",";
 json += "\"ntpServer1\":\"" + String(settings.ntpServer1) + "\",";
 json += "\"ntpServer2\":\"" + String(settings.ntpServer2) + "\",";
 json += "\"notifyEnabled\":" + String(settings.notifyEnabled ? "true" : "false") + ",";
 json += "\"notifyPosition\":" + String(settings.notifyPosition) + ",";
 json += "\"weatherEnabled\":" + String(settings.weatherEnabled ? "true" : "false") + ",";
 json += "\"weatherLat\":" + String(settings.weatherLat, 4) + ",";
 json += "\"weatherLon\":" + String(settings.weatherLon, 4) + ",";
 json += "\"weatherUseFahrenheit\":" + String(settings.weatherUseFahrenheit ? "true" : "false") + ",";
 json += "\"weatherApiKey\":\"" + String(keys ? settings.weatherApiKey : "") + "\",";
 json += "\"climateEnabled\":" + String(settings.climateEnabled ? "true" : "false") + ",";
 json += "\"climateIntervalS\":" + String(settings.climateIntervalS) + ",";
 json += "\"climateTempOffset\":" + String(settings.climateTempOffset) + ",";   // tenths of a degree C
 json += "\"climateHumOffset\":" + String(settings.climateHumOffset) + ",";     // tenths of a %RH
 json += "\"climateRhFollowsT\":" + String(settings.climateRhFollowsT ? "true" : "false") + ",";
 json += "\"climateShow\":" + String(settings.climateShow) + ",";
 json += "\"climateHa\":" + String(settings.climateHa ? "true" : "false") + ",";
 json += "\"fbAskHa\":" + String(settings.fbAskHa ? "true" : "false") + ",";
 json += "\"ambientEnabled\":" + String(settings.ambientEnabled ? "true" : "false") + ",";
 json += "\"ambientStyle\":" + String(settings.ambientStyle) + ",";
 json += "\"ambientStartHour\":" + String(settings.ambientStartHour) + ",";
 json += "\"ambientEndHour\":" + String(settings.ambientEndHour) + ",";
 json += "\"ambientShowClock\":" + String(settings.ambientShowClock ? "true" : "false") + ",";
 json += "\"ambientCustomFile\":\"" + String(settings.ambientCustomFile) + "\",";
 json += "\"vizShowClock\":" + String(settings.vizShowClock ? "true" : "false") + ",";
 json += "\"vizStyle\":" + String(settings.vizStyle) + ",";
 json += "\"scopeGrid\":" + String(settings.scopeGrid ? "true" : "false") + ",";
 json += "\"scopeFill\":" + String(settings.scopeFill ? "true" : "false") + ",";
 json += "\"scopeFlat\":" + String(settings.scopeFlat ? "true" : "false") + ",";
 json += "\"scopeTrail\":" + String(settings.scopeTrail) + ",";
 json += "\"scopeGain\":" + String(settings.scopeGain) + ",";
 json += "\"audioSource\":" + String(settings.audioSource) + ",";
 json += "\"micGainDb\":" + String(settings.micGainDb) + ",";
 json += "\"micGateDb\":" + String(settings.micGateDb) + ",";
 json += "\"micAgc\":" + String(settings.micAgc ? "true" : "false") + ",";
 json += "\"vizBeatFx\":" + String(settings.vizBeatFx) + ",";

 // Metric labels
 json += "\"metricLabels\":[";
 for (int i = 0; i < MAX_METRICS; i++) {
 if (i > 0) json += ",";
 json += "\"" + String(settings.metricLabels[i]) + "\"";
 }
 json += "],";

 // Metric names
 json += "\"metricNames\":[";
 for (int i = 0; i < MAX_METRICS; i++) {
 if (i > 0) json += ",";
 json += "\"" + String(settings.metricNames[i]) + "\"";
 }
 json += "],";

 // Metric order
 json += "\"metricOrder\":[";
 for (int i = 0; i < MAX_METRICS; i++) {
 if (i > 0) json += ",";
 json += String(settings.metricOrder[i]);
 }
 json += "],";

 // Metric companions
 json += "\"metricCompanions\":[";
 for (int i = 0; i < MAX_METRICS; i++) {
 if (i > 0) json += ",";
 json += String(settings.metricCompanions[i]);
 }
 json += "],";

 // Metric positions
 json += "\"metricPositions\":[";
 for (int i = 0; i < MAX_METRICS; i++) {
 if (i > 0) json += ",";
 json += String(settings.metricPositions[i]);
 }
 json += "],";

 // Progress bar settings
 json += "\"metricBarPositions\":[";
 for (int i = 0; i < MAX_METRICS; i++) {
 if (i > 0) json += ",";
 json += String(settings.metricBarPositions[i]);
 }
 json += "],";

 json += "\"metricBarMin\":[";
 for (int i = 0; i < MAX_METRICS; i++) {
 if (i > 0) json += ",";
 json += String(settings.metricBarMin[i]);
 }
 json += "],";

 json += "\"metricBarMax\":[";
 for (int i = 0; i < MAX_METRICS; i++) {
 if (i > 0) json += ",";
 json += String(settings.metricBarMax[i]);
 }
 json += "],";

 json += "\"metricBarWidths\":[";
 for (int i = 0; i < MAX_METRICS; i++) {
 if (i > 0) json += ",";
 json += String(settings.metricBarWidths[i]);
 }
 json += "],";

 json += "\"metricBarOffsets\":[";
 for (int i = 0; i < MAX_METRICS; i++) {
 if (i > 0) json += ",";
 json += String(settings.metricBarOffsets[i]);
 }
 json += "]";

 json += ",\"spriteColors\":[";
 for (int i = 0; i < COL_COUNT; i++) {
 if (i > 0) json += ",";
 json += "\"" + rgb565ToHex(settings.spriteColors[i]) + "\"";
 }
 json += "]";

 json += "}";
 return json;
}

void handleExportConfig() {
 netMarkHttp();
 if (webHostForeign()) { sendBytesGuarded(403, "text/plain", "wrong host\n", 11); return; }
 const String json = exportConfigJson(true);

 // No Access-Control-Allow-Origin: the export carries the weather API key,
 // and with "*" any page open in a browser on the network could read it. The
 // portal asks from its own origin and the twin app is not a browser; neither
 // needs it (the 2026-09-30 review of the upstream code).
 server.setContentLength(json.length());
 server.send(200, "application/json", "");
 WiFiClient client = server.client();
 int sock = client.fd();
 if (sock < 0 ||
     !writeAllGuarded(sock, json.c_str(), json.length(), millis() + STREAM_TOTAL_LIMIT_MS)) {
  client.stop();
 }
}

// Import configuration from JSON
// Probe an NTP server with a raw SNTP query from a throwaway socket, without
// disturbing the running clock.
void handleNtpTest() {
 String srv = server.arg("server");
 srv.trim();
 if (srv.length() == 0) srv = NTP_SERVER_PRIMARY;

 IPAddress ip;
 if (!WiFi.hostByName(srv.c_str(), ip)) {
 server.send(200, "application/json", "{\"success\":false,\"error\":\"resolve\"}");
 return;
 }

 WiFiUDP ntpUdp;
 if (!ntpUdp.begin(2390)) {
 server.send(200, "application/json", "{\"success\":false,\"error\":\"socket\"}");
 return;
 }

 uint8_t pkt[48];
 memset(pkt, 0, sizeof(pkt));
 pkt[0] = 0x1B;  // LI=0, VN=3, Mode=3 (client)
 ntpUdp.beginPacket(ip, 123);
 ntpUdp.write(pkt, sizeof(pkt));
 ntpUdp.endPacket();

 bool got = false;
 unsigned long start = millis();
 while (millis() - start < 3000) {
 if (ntpUdp.parsePacket() >= 48) { got = true; break; }
 delay(10);
 esp_task_wdt_reset();
 }

 if (!got) {
 ntpUdp.stop();
 server.send(200, "application/json", "{\"success\":false,\"error\":\"timeout\"}");
 return;
 }

 ntpUdp.read(pkt, sizeof(pkt));
 ntpUdp.stop();

 // Transmit timestamp seconds, NTP epoch 1900 -> Unix epoch 1970.
 uint32_t secs1900 = ((uint32_t)pkt[40] << 24) | ((uint32_t)pkt[41] << 16) |
                     ((uint32_t)pkt[42] << 8) | (uint32_t)pkt[43];
 if (secs1900 < 2208988800UL) {
 server.send(200, "application/json", "{\"success\":false,\"error\":\"badreply\"}");
 return;
 }
 time_t t = (time_t)(secs1900 - 2208988800UL);
 struct tm g;
 gmtime_r(&t, &g);
 char buf[16];
 snprintf(buf, sizeof(buf), "%02d:%02d:%02d", g.tm_hour, g.tm_min, g.tm_sec);
 server.send(200, "application/json",
             String("{\"success\":true,\"time\":\"") + buf + "\"}");
}

void handleImportConfig() {
 if (webOriginForeign()) {    // a text/plain POST needs no preflight: another site's page could overwrite every setting
   server.send(403, "application/json", "{\"success\":false,\"message\":\"refused: this request came from another origin\"}");
   return;
 }
 if (server.hasArg("plain")) {
 String body = server.arg("plain");

 JsonDocument doc(webJsonAllocator());
 DeserializationError error = deserializeJson(doc, body);

 if (error) {
 server.send(400, "application/json", "{\"success\":false,\"message\":\"Invalid JSON\"}");
 return;
 }

 if (!doc["cycleConfig"].isNull()) {
   const char* cycle = doc["cycleConfig"]; CycleEntry checked[CYCLE_COUNT];
   if (!cycle || strlen(cycle) >= sizeof(settings.cycleConfig) || !parseCycleConfig(cycle, checked)) {
     server.send(400, "application/json", "{\"success\":false,\"message\":\"Invalid rotation\"}"); return;
   }
   strcpy(settings.cycleConfig, cycle);
 }
 // Import clock settings
 if (!doc["tronBikeStyle"].isNull()) {
   settings.tronBikeStyle = doc["tronBikeStyle"].is<int>() && doc["tronBikeStyle"].as<int>() == 1 ? 1 : 0;
 }
 if (!doc["clockStyle"].isNull()) settings.clockStyle = doc["clockStyle"];
 if (!doc["timezoneString"].isNull()) {
 const char* tz = doc["timezoneString"];
 if (tz && strlen(tz) < 64) {
 strncpy(settings.timezoneString, tz, 63);
 settings.timezoneString[63] = '\0';
 // Imported string has no database index. Mark as custom (255) so the
 // boot-time auto-heal in settings.cpp does not overwrite it from a
 // stale timezoneIndex left over from a previous dropdown selection.
 settings.timezoneIndex = 255;
 }
 }
 // Legacy: import old gmtOffset/dst if timezoneString is not provided
 if (!doc["gmtOffset"].isNull()) settings.gmtOffset = doc["gmtOffset"];
 if (!doc["daylightSaving"].isNull()) settings.daylightSaving = doc["daylightSaving"];
 if (!doc["use24Hour"].isNull()) settings.use24Hour = doc["use24Hour"];
 if (!doc["dateFormat"].isNull()) settings.dateFormat = doc["dateFormat"];
 if (!doc["clockPosition"].isNull()) settings.clockPosition = doc["clockPosition"];
 if (!doc["clockOffset"].isNull()) settings.clockOffset = doc["clockOffset"];
 if (!doc["showClock"].isNull()) settings.showClock = doc["showClock"];
 if (!doc["displayRowMode"].isNull()) settings.displayRowMode = doc["displayRowMode"];
 if (!doc["useRpmKFormat"].isNull()) settings.useRpmKFormat = doc["useRpmKFormat"];
 if (!doc["useNetworkMBFormat"].isNull()) settings.useNetworkMBFormat = doc["useNetworkMBFormat"];
 if (!doc["showIPAtBoot"].isNull()) settings.showIPAtBoot = doc["showIPAtBoot"];
 if (!doc["notifyEnabled"].isNull()) settings.notifyEnabled = doc["notifyEnabled"];
 if (!doc["notifyPosition"].isNull()) settings.notifyPosition = doc["notifyPosition"];
 if (!doc["weatherEnabled"].isNull()) settings.weatherEnabled = doc["weatherEnabled"];
 if (!doc["weatherLat"].isNull()) settings.weatherLat = doc["weatherLat"];
 if (!doc["weatherLon"].isNull()) settings.weatherLon = doc["weatherLon"];
 if (!doc["weatherUseFahrenheit"].isNull()) settings.weatherUseFahrenheit = doc["weatherUseFahrenheit"];
 if (!doc["weatherApiKey"].isNull()) {
   const char* key = doc["weatherApiKey"];
   if (key && strlen(key) <= 32) {
     strncpy(settings.weatherApiKey, key, 32);
     settings.weatherApiKey[32] = '\0';
   }
 }
 if (!doc["irEnabled"].isNull()) {
   settings.irEnabled = doc["irEnabled"];
#if defined(IR_ENABLED)
   irSettingsChanged();   // the receiver follows the setting now, not after a reboot
#endif
 }
 if (!doc["climateEnabled"].isNull()) settings.climateEnabled = doc["climateEnabled"];
 if (!doc["climateIntervalS"].isNull()) settings.climateIntervalS = climate::clampInterval(doc["climateIntervalS"].as<long>());
 if (!doc["climateTempOffset"].isNull()) settings.climateTempOffset = climate::clampOffset(doc["climateTempOffset"].as<long>());
 if (!doc["climateHumOffset"].isNull()) settings.climateHumOffset = climate::clampOffset(doc["climateHumOffset"].as<long>());
 if (!doc["climateRhFollowsT"].isNull()) settings.climateRhFollowsT = doc["climateRhFollowsT"];
 if (!doc["climateShow"].isNull()) settings.climateShow = climate::clampShow(doc["climateShow"].as<long>());
 if (!doc["climateHa"].isNull()) settings.climateHa = doc["climateHa"];
 // Only through export and import, not the portal's form: a form that lacks the
 // box would switch it off. The twin's sync sets it (tools/twin).
 if (doc["fbAskHa"].is<bool>()) settings.fbAskHa = doc["fbAskHa"];
 if (!doc["ambientEnabled"].isNull()) settings.ambientEnabled = doc["ambientEnabled"];
 // Read as int and normalize so a retired slot (2, 4, 5) or a bad value maps
 // to 0 (Space Invaders) rather than wrapping into the uint8_t field.
 if (!doc["ambientStyle"].isNull()) settings.ambientStyle = normalizeAmbientStyle(doc["ambientStyle"].as<int>());
 if (!doc["ambientStartHour"].isNull()) settings.ambientStartHour = doc["ambientStartHour"];
 if (!doc["ambientEndHour"].isNull()) settings.ambientEndHour = doc["ambientEndHour"];
 if (!doc["ambientShowClock"].isNull()) settings.ambientShowClock = doc["ambientShowClock"];
 if (!doc["ambientCustomFile"].isNull()) {
 const char* animName = doc["ambientCustomFile"];
 if (animName && (animName[0] == '\0' || animValidName(animName))) {
 strncpy(settings.ambientCustomFile, animName, 27);
 settings.ambientCustomFile[27] = '\0';
 ambientCustomInvalidate();
 }
 }
 if (!doc["vizShowClock"].isNull()) settings.vizShowClock = doc["vizShowClock"];
 if (!doc["scopeGrid"].isNull()) settings.scopeGrid = doc["scopeGrid"].as<bool>();
 if (!doc["scopeFill"].isNull()) settings.scopeFill = doc["scopeFill"].as<bool>();
 if (!doc["scopeFlat"].isNull()) settings.scopeFlat = doc["scopeFlat"].as<bool>();
 if (!doc["scopeTrail"].isNull()) settings.scopeTrail = doc["scopeTrail"].as<int>();
 if (!doc["scopeGain"].isNull()) settings.scopeGain = doc["scopeGain"].as<int>();
 if (!doc["audioSource"].isNull()) settings.audioSource = (uint8_t)constrain(doc["audioSource"].as<int>(), 0, 2);
 if (!doc["micGainDb"].isNull()) settings.micGainDb = (uint8_t)constrain(doc["micGainDb"].as<int>(), 0, AUDIO_MIC_GAIN_MAX);
 if (!doc["micGateDb"].isNull()) settings.micGateDb = (int8_t)constrain(doc["micGateDb"].as<int>(), AUDIO_MIC_GATE_MIN, AUDIO_MIC_GATE_MAX);
 if (!doc["micAgc"].isNull()) settings.micAgc = doc["micAgc"].as<bool>();
 if (!doc["vizBeatFx"].isNull()) settings.vizBeatFx = (uint8_t)constrain(doc["vizBeatFx"].as<int>(), 0, 100);
 clampAudioSettings();
#if defined(AUDIO_MIC_ENABLED)
 audioApplySettings();
#endif
 clampScopeSettings();
 if (!doc["vizStyle"].isNull()) {
   int style = doc["vizStyle"].as<int>();
   settings.vizStyle = normalizeVizStyle(style);
 }
 if (!doc["deviceName"].isNull()) {
   const char* name = doc["deviceName"];
   if (name && strlen(name) > 0 && strlen(name) <= 31) {
     strncpy(settings.deviceName, name, 31);
     settings.deviceName[31] = '\0';
   }
 }
 if (!doc["ntpServer1"].isNull()) {
   const char* srv = doc["ntpServer1"];
   if (srv) { strncpy(settings.ntpServer1, srv, 63); settings.ntpServer1[63] = '\0'; }
 }
 if (!doc["ntpServer2"].isNull()) {
   const char* srv = doc["ntpServer2"];
   if (srv) { strncpy(settings.ntpServer2, srv, 63); settings.ntpServer2[63] = '\0'; }
 }

 // Import metric labels
 if (!doc["metricLabels"].isNull()) {
 JsonArray labels = doc["metricLabels"];
 for (int i = 0; i < MAX_METRICS && i < labels.size(); i++) {
 const char* label = labels[i];
 if (label) {
 strncpy(settings.metricLabels[i], label, METRIC_NAME_LEN - 1);
 settings.metricLabels[i][METRIC_NAME_LEN - 1] = '\0';
 }
 }
 }

 // Import metric names
 if (!doc["metricNames"].isNull()) {
 JsonArray names = doc["metricNames"];
 for (int i = 0; i < MAX_METRICS && i < names.size(); i++) {
 const char* name = names[i];
 if (name) {
 strncpy(settings.metricNames[i], name, METRIC_NAME_LEN - 1);
 settings.metricNames[i][METRIC_NAME_LEN - 1] = '\0';
 }
 }
 }

 // Import metric order
 if (!doc["metricOrder"].isNull()) {
 JsonArray order = doc["metricOrder"];
 for (int i = 0; i < MAX_METRICS && i < order.size(); i++) {
 settings.metricOrder[i] = order[i];
 }
 }

 // Import metric companions
 if (!doc["metricCompanions"].isNull()) {
 JsonArray companions = doc["metricCompanions"];
 for (int i = 0; i < MAX_METRICS && i < companions.size(); i++) {
 settings.metricCompanions[i] = companions[i];
 }
 }

 // Import metric positions
 if (!doc["metricPositions"].isNull()) {
 JsonArray positions = doc["metricPositions"];
 for (int i = 0; i < MAX_METRICS && i < positions.size(); i++) {
 settings.metricPositions[i] = positions[i];
 }
 }

 // Import progress bar settings
 if (!doc["metricBarPositions"].isNull()) {
 JsonArray barPositions = doc["metricBarPositions"];
 for (int i = 0; i < MAX_METRICS && i < barPositions.size(); i++) {
 settings.metricBarPositions[i] = barPositions[i];
 }
 }

 if (!doc["metricBarMin"].isNull()) {
 JsonArray barMin = doc["metricBarMin"];
 for (int i = 0; i < MAX_METRICS && i < barMin.size(); i++) {
 settings.metricBarMin[i] = barMin[i];
 }
 }

 if (!doc["metricBarMax"].isNull()) {
 JsonArray barMax = doc["metricBarMax"];
 for (int i = 0; i < MAX_METRICS && i < barMax.size(); i++) {
 settings.metricBarMax[i] = barMax[i];
 }
 }

 if (!doc["metricBarWidths"].isNull()) {
 JsonArray barWidths = doc["metricBarWidths"];
 for (int i = 0; i < MAX_METRICS && i < barWidths.size(); i++) {
 settings.metricBarWidths[i] = barWidths[i];
 }
 }

 if (!doc["metricBarOffsets"].isNull()) {
 JsonArray barOffsets = doc["metricBarOffsets"];
 for (int i = 0; i < MAX_METRICS && i < barOffsets.size(); i++) {
 settings.metricBarOffsets[i] = barOffsets[i];
 }
 }

 // Sprite colors (array of "#rrggbb" strings). Validated; bad entries skipped.
 if (!doc["spriteColors"].isNull()) {
 JsonArray cols = doc["spriteColors"];
 for (int i = 0; i < COL_COUNT && i < (int)cols.size(); i++) {
 const char* cs = cols[i];
 if (!cs) continue;
 String v(cs);
 if (v.length() != 7 || v[0] != '#') continue;
 bool ok = true;
 for (int k = 1; k < 7; k++) { if (!isxdigit((int)v[k])) { ok = false; break; } }
 if (!ok) continue;
 long rgb = strtol(v.c_str() + 1, nullptr, 16);
 uint8_t r8 = (rgb >> 16) & 0xFF, g8 = (rgb >> 8) & 0xFF, b8 = rgb & 0xFF;
 settings.spriteColors[i] = ((r8 >> 3) << 11) | ((g8 >> 2) << 5) | (b8 >> 3);
 }
 }

 // Hide out-of-range positions based on imported display mode
 {
   int maxPos;
   if (settings.displayRowMode == 0) maxPos = 10;
   else if (settings.displayRowMode == 1) maxPos = 12;
   else if (settings.displayRowMode == 2) maxPos = 2;
   else maxPos = 3;
   for (int i = 0; i < MAX_METRICS; i++) {
     if (settings.metricPositions[i] != 255 && settings.metricPositions[i] >= maxPos) {
       settings.metricPositions[i] = 255;
     }
     if (settings.metricBarPositions[i] != 255 && settings.metricBarPositions[i] >= maxPos) {
       settings.metricBarPositions[i] = 255;
     }
   }
 }

 // Save imported settings
 saveSettings();
 applyTimezone();
 ntpSynced = false; // Force NTP resync after config import
 weatherSettingsChanged(); // imported location may differ - refetch now
#if defined(CLIMATE_ENABLED)
 climateSettingsChanged();
#endif

 // Imported config can change clockStyle. Reset every clock's animation
 // state so a previous in-flight animation doesn't carry stale time
 // override + queue residue into the new style.
 resetClockAnimationState();

 server.sendHeader("Access-Control-Allow-Origin", "*");
 server.send(200, "application/json", "{\"success\":true,\"message\":\"Configuration imported successfully\"}");
 } else {
 server.sendHeader("Access-Control-Allow-Origin", "*");
 server.send(400, "application/json", "{\"success\":false,\"message\":\"No data received\"}");
 }
}
