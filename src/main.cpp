/*
 * AnimatedPixelClock - Main Entry Point
 *
 * ESP32-S3 with 128x64 HUB75 RGB matrix (2x 64x64 panels chained)
 * Dual-mode: PC monitoring metrics OR animated clock displays
 */

// ========== User Configuration ==========
// Edit src/config/user_config.h to configure WiFi and device options
#if defined(SYNC_EVENTS_ENABLED)
#include "sync/sync_events.h"
#endif
#include "config/user_config.h"

#include <Adafruit_GFX.h>
#include <Preferences.h>
#include <WebServer.h>
#include <WiFi.h>
#include <WiFiManager.h>

#include "display/matrix_display.h" // HUB75 RGB matrix (ESP32-S3)
#include <ArduinoJson.h>
#include <Update.h>
#include <esp_task_wdt.h>
#include <time.h>


#include <nvs.h>
#include "config/key_file.h"
#include "config/config.h"
#include "utils/utils.h"
#include "utils/crash_report.h"
#include "timezones.h"
#if defined(CLIPS_SD_ENABLED)
#include "clips/clip_sd.h"
#endif
#if defined(CLIMATE_ENABLED)
#include "climate/climate.h"
#endif
#if defined(IR_ENABLED)
#include "ir/ir.h"
#include "tap/tap.h"
#endif
#if defined(SKY_ENABLED)
#include "sky/sky.h"
#endif
#if defined(TRANSIT_ENABLED)
#include "transit/transitions.h"
#include "home/home.h"
#if defined(AGENT_ENABLED)
#include "agent/errands.h"
#endif
#endif
#if defined(PANEL_LUA_ENABLED)
#include "panel_lua/panel_lua.h"
#define SCREEN_HEARS panelLuaHears()      // a screen reads the microphones, as the visualizer does
#else
#define SCREEN_HEARS false
#endif
#if defined(PRESENCE_ENABLED)
#include "presence/presence.h"
#endif
#if defined(FX3D_ENABLED)
#include "fx3d/fx3d.h"
#include "fx3d/fx3d_display.h"   // the type of `display` below
#endif
#if defined(BOARD_WAVESHARE_RGB_MATRIX)
#include "board/board_i2c.h"
#endif

// ========== External Objects ==========
extern WiFiUDP udp;              // Defined in network.cpp
extern WebServer server;         // Defined in web.cpp
extern Preferences preferences;  // Defined in settings.cpp

// ========== Display Object ==========
// HUB75 RGB matrix (128x64). The shim adds the OLED-era clearDisplay()/
// display() frame methods so the animation code runs unchanged.
// DISPLAY_WHITE/DISPLAY_BLACK come from display.h (centralized).
#if defined(FX3D_ENABLED)
Fx3dDisplay display(makeMatrixConfig());     // the same panel with a place for 3D: src/fx3d
#else
MatrixDisplay display(makeMatrixConfig());
#endif

// ========== Global State ==========
Settings settings;
bool displayAvailable = false;
bool ntpSynced = false;
unsigned long lastNtpSyncTime = 0;
unsigned long wifiDisconnectTime = 0;
unsigned long nextDisplayUpdate = 0;
bool wifiConnected = false;  // WiFi connection status for icon display
bool httpForceClock = false;  // HTTP override to force clock mode (via /api/mode/clock)
bool httpForceAmbient = false;  // HTTP override to force the ambient screen (via /api/mode/ambient)
#if defined(FLIGHTBOARD_ENABLED)
bool httpForceFlightboard = false;  // flight board page override
#endif
#if defined(YACHTRADAR_ENABLED)
bool httpForceYachtRadar = false;   // yacht radar page override
#endif
#if defined(LUA_EFFECTS_ENABLED)
#include "lua/lua_effects_page.h"    // LUA_EFFECT_COUNT, which the page enum below needs
#if defined(LUA_STORE_ENABLED)
#include "lua/lua_store.h"           // LUA_USER_MAX, the slots kept for uploaded ones
#endif
#endif
#if defined(MARKET_ENABLED)
#include "market/market.h"           // MARKET_PAGE_COUNT, which the page enum below needs
#endif
#if defined(CONTROL_ENCODER_ENABLED)
// Pages the knob cycles through, in the order a long press walks them. The
// clock is first because it is what the panel should fall back to.
enum CtrlPage : uint8_t {
  PAGE_CLOCK = 0,
#if defined(LUA_EFFECTS_ENABLED)
  // Each Lua effect is a page of its own, straight after the clock styles, so
  // the knob and the carousel walk them one at a time as they walk the styles.
  // LUA_USER_MAX slots are reserved beyond the compiled-in scripts, for the
  // ones uploaded to LittleFS at run time (src/lua/lua_store.h). The enum is
  // fixed at build time and an uploaded effect cannot extend it, so the room is
  // made here and ctrlPageVisitable() hides whatever is still empty.
  PAGE_LUA_FIRST,
#if defined(LUA_STORE_ENABLED)
  PAGE_LUA_LAST = PAGE_LUA_FIRST + LUA_EFFECT_COUNT + LUA_USER_MAX - 1,
#else
  PAGE_LUA_LAST = PAGE_LUA_FIRST + LUA_EFFECT_COUNT - 1,
#endif
#endif
#if defined(WORLDCLOCK_ENABLED)
  PAGE_WORLDCLOCK,               // a clock too, so it sits next to the clock
#endif
#if defined(FLIGHTBOARD_ENABLED)
  PAGE_FLIGHTBOARD,
#endif
#if defined(RAILBOARD_ENABLED)
  PAGE_RAILBOARD,                // the other board, so the two sit together
#endif
#if defined(MARKET_ENABLED)
  // The four market pages, each a page of its own so the knob and the carousel
  // walk them one at a time: MARKETS, TICKER, PORTFOLIO, HOLDINGS (src/market).
  // One portal switch for all four, as the Lua effects have.
  PAGE_MARKET_FIRST,
  PAGE_MARKET_LAST = PAGE_MARKET_FIRST + MARKET_PAGE_COUNT - 1,
#endif
#if defined(YACHTRADAR_ENABLED)
  PAGE_YACHTRADAR,
#endif
#if defined(MEDIAPLAYER_ENABLED)
  PAGE_MEDIA,                    // now playing on a Home Assistant player: src/media
#endif
#if defined(AGENT_ENABLED)
  PAGE_AGENT,                    // a QR code to /agent: src/agent
  PAGE_PHOTO,                    // a photograph under the knob: src/agent/photo_view.h
#endif
#if defined(HOME_ENABLED)
  PAGE_VIZ,                      // the visualizer among the screens: src/home
#endif
#if defined(XIAO_LINK_ENABLED)
  PAGE_CAMERA,                   // what the Sense sees: src/link/sense.h
#endif
#if defined(ITELEX_ENABLED)
  PAGE_TELEX,                    // telegrams between panels: src/itelex
#endif
  PAGE_COUNT
};
static uint8_t ctrlPage = PAGE_CLOCK;
#if defined(HOME_ENABLED)
#define ON_VIZ (ctrlPage == PAGE_VIZ)
#endif
#if defined(LUA_EFFECTS_ENABLED)
// The effect a page shows, or -1 if it is not an effect page.
static inline int16_t ctrlLuaEffect(uint8_t page) {
  return (page >= PAGE_LUA_FIRST && page <= PAGE_LUA_LAST) ? (int16_t)(page - PAGE_LUA_FIRST) : -1;
}
#endif
#if defined(MARKET_ENABLED)
// The market page a page shows (market::Page), or -1 if it is not one.
static inline int16_t ctrlMarketSub(uint8_t page) {
  return (page >= PAGE_MARKET_FIRST && page <= PAGE_MARKET_LAST) ? (int16_t)(page - PAGE_MARKET_FIRST) : -1;
}
#endif

#endif
bool httpForceViz = false;  // HTTP override to force the audio visualizer (via /api/mode/viz)

static void netReserveTake();   // the radio's contiguous reserve (net_reserve.h)

// ========== Forward Declarations ==========
// Redundant forward declarations removed (covered by headers)
int getOptimalRefreshRate();
// ========== Module Includes ==========
#include "ambient/ambient.h"
#include "ambient/anim_store.h"
#include "display/display.h"
#include "display/sys_corners.h"
#include "clocks/clocks.h"
#include "clocks/clock_globals.h"
#include "flightboard/flightboard.h"
#include "flightboard/fb_mqtt.h"
#include "flightboard/aero_direct.h"
#include "mqtt/mqtt_bus.h"
#include "cards/cards.h"
#include "itelex/telex.h"
#include "control/carousel.h"
#include "health/black_box.h"
#include "link/pipe.h"
#include "panel/panel.h"
#include "worldclock/worldclock.h"
#include "lua/nslua_bench.h"
#include "railboard/railboard.h"
#include "media/media.h"
#include "agent/agent.h"
#include "sound/sound.h"
#include "sound/voice_in.h"
#include "agent/photo_view.h"
#include "debug/sd_journal.h"
#include "link/link.h"
#include "boot/boot_screen.h"
#include "link/sense.h"
#include "util/psram_json.h"
#include "network/tls_psram.h"

#if defined(CAROUSEL_ENABLED) && defined(CONTROL_ENCODER_ENABLED)
// How long each page holds the screen when the panel is cycling on its own.
// The clock gets the longest turn because it is the one you glance at; the data
// pages are there to be noticed, not studied.
//
// The slot is a run-time setting (src/panel). Its default is CAROUSEL_SLOT_S
// with CAROUSEL_ALL_STYLES and 0 without, where 0 keeps the times below - so
// both builds behave as they did until someone changes it in the portal.
static uint16_t ctrlPageSeconds(uint8_t page) {
  const uint16_t slot = panelCarousel().slotS;
#if defined(CARDS_ENABLED)
  if (page >= PAGE_COUNT) {
    const uint16_t own = cardsDuration((uint8_t)(page - PAGE_COUNT));
    return own ? own : (slot ? slot : 10);   // a card may still ask for its own time
  }
#endif
  if (slot) return slot;                     // every page, and every clock style, alike
#if defined(WORLDCLOCK_ENABLED)
  if (page == PAGE_WORLDCLOCK) return 20;
#endif
#if defined(RAILBOARD_ENABLED)
  if (page == PAGE_RAILBOARD) return 20;   // one list at a time: both get a turn at the default 10 s
#endif
#if defined(MEDIAPLAYER_ENABLED)
  if (page == PAGE_MEDIA) return 20;       // docs/17-media-player.md 3.5
#endif
#if defined(MARKET_ENABLED)
  if (ctrlMarketSub(page) >= 0) return marketDwellS();   // display.dwell_s, 20 s by default (docs/18)
#endif
  return (page == PAGE_CLOCK) ? 25 : 15;
}
#endif

#if defined(CONTROL_ENCODER_ENABLED)
// Cards are pages too, but they come and go while the panel is running, so they
// live past the fixed ones rather than in the enum: page PAGE_COUNT + n is the
// n-th live card. Defined here rather than beside the enum because it needs
// cardsCount(), and the module includes come after the declarations.
static inline uint8_t ctrlPageCount() {
#if defined(CARDS_ENABLED)
  return (uint8_t)(PAGE_COUNT + cardsCount());
#else
  return PAGE_COUNT;
#endif
}
#endif
#include "yachtradar/yachtradar.h"
#include "control/control.h"
#include "control/clock_style.h"
#include "lua/nslua.h"
#include "lua/nslua_bindings.h"
#include "net/net_broker.h"
#include "network/network.h"
#include "notify/notify.h"
#include "viz/visualizer.h"
#if defined(AUDIO_MIC_ENABLED)
#include "audio/audio_mic.h"
#endif
#include "weather/weather.h"
#include "rtc/board_rtc.h"
#include "night/night_clock.h"
#include "health/boot_health.h"
#include "web/web.h"
void webServe();                       // src/web/paced_server.cpp
#include "web/web_heap_backoff.h"   // ALLOC_FAIL_WIFI_NEVER: the portal backs off while the radio starves
#include "net/net_reserve.h"       // the contiguous block held back for the radio's recovery
#include "debug/dbg_log.h"        // the log readable over the network, off by default
#include "holiday/holiday.h"     // festive screens that take the panel on their day


// ========== Helper Functions ==========

// One non-blocking read of the clock. getLocalTime(info, 0) cannot do this: it
// stamps millis() then loops while elapsed <= budget, so a tick landing in
// between skips every attempt and reports failure with the time available.
bool peekLocalTime(struct tm *info) {
  time_t now;
  time(&now);
  localtime_r(&now, info);
  return info->tm_year > 120;
}

// Helper function to get time with short timeout
bool getTimeWithTimeout(struct tm *timeinfo, unsigned long timeout_ms) {
  if (!ntpSynced) {
    if (getLocalTime(timeinfo, timeout_ms)) {
      // Verify time is reasonable (year > 2020) before accepting
      if (timeinfo->tm_year > 120) { // tm_year is years since 1900
        ntpSynced = true;
        lastNtpSyncTime = millis();
        Serial.println("NTP successfully synchronized");
        return true;
      }
    }
    return false;
  }
  return getLocalTime(timeinfo, timeout_ms);
}

// Returns optimal refresh rate in Hz based on current display mode
#if !defined(ON_VIZ)
#define ON_VIZ false
#endif
// The visualizer is on the panel: asked for while it is fed, or a screen in its own right, which says itself that it hears nothing.
static inline bool vizShown() { return ON_VIZ || (httpForceViz && vizShouldDisplay()); }

int getOptimalRefreshRate() {
#if defined(BOOT_SCREEN_ENABLED)
  if (bootActive()) return 30;
#endif
#if defined(NIGHT_CLOCK_ENABLED)
  if (nightOnScreen()) return nightHz();
#endif
#if defined(YACHTRADAR_ENABLED)
  // Vessels crawl, but the page is a map and a stutter reads as a fault.
  if (httpForceYachtRadar) return 10;
#endif
#if defined(WORLDCLOCK_ENABLED) && defined(CONTROL_ENCODER_ENABLED)
  // The map changes once a minute; only the breathing home dot needs frames.
  if (ctrlPage == PAGE_WORLDCLOCK) return 10;
#endif
#if defined(LUA_EFFECTS_ENABLED)
  // The effect's own frame cap, lowered to what its task actually delivers.
  if (luaEffectOnScreen()) return luaEffectsRefreshHz();
#endif
#if defined(RAILBOARD_ENABLED)
  // The header clock shows seconds; the data itself changes every 20 s.
  if (ctrlPage == PAGE_RAILBOARD) return 5;
#endif
#if defined(ITELEX_ENABLED)
  if (ctrlPage == PAGE_TELEX) return telexHz();
#endif
#if defined(XIAO_LINK_ENABLED)
  if (ctrlPage == PAGE_CAMERA) return 20;
  if (ctrlPage == PAGE_PHOTO) return 30;
#endif
#if defined(MEDIAPLAYER_ENABLED) && defined(CONTROL_ENCODER_ENABLED)
  // 20 Hz while a title scrolls or the knob's countdown runs, else 5 Hz.
  if (ctrlPage == PAGE_MEDIA) return mediaRefreshHz();
#endif
#if defined(MARKET_ENABLED)
  // 20 Hz while the exchange tape scrolls, else 5 Hz: nothing else on the pages moves.
  if (ctrlMarketSub(ctrlPage) >= 0) return marketRefreshHz();
#endif
#if defined(FLIGHTBOARD_ENABLED)
  // A board that changes twice a minute; anything faster is wasted DMA.
  if (httpForceFlightboard) return 5;
#endif
  // Always adaptive. The manual fixed-Hz override (and its web control) was
  // removed - a user-pinned low rate only made animations choppy. The adaptive
  // rates below are what keep motion smooth.

  // A notification banner may scroll over any screen - keep it silky.
  if (notifyActive()) {
    return 60;
  }

  // Audio visualizer: 60 Hz render smooths the ~25 Hz packet stream.
  if (vizShown()) {
    return 60;
  }

  // A clip redraws the full panel every frame. 30 Hz, not 60: the frames look
  // identical, the per-frame pixel load halves, and the buffer-flip rate stops
  // beating against the panel's DMA scan (visible as rolling dim bands).
  if (ambientActive()) return 30;
  // 60 Hz during active motion for silky-smooth animation.
  if (isAnimationActive()) return 60;
  // The standard and the large clock change once a second; the others move.
  return settings.clockStyle == 1 || settings.clockStyle == 2 ? 2 : 20;
}

// ========== setup() ==========

// MEM_TRACE: internal heap after each step of setup(), to find what eats it.
// Build with PLATFORMIO_BUILD_FLAGS=-DMEM_TRACE; never in a release.
#if defined(MEM_TRACE)
#include <esp_heap_caps.h>
#define MEMTRACE(tag) Serial.printf("[mem] %-16s internal %6u largest %6u psram %8u\n", tag, \
    (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), \
    (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL), \
    (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM))
#else
#define MEMTRACE(tag)
#endif

static IRAM_ATTR void onAllocFailed(size_t size, uint32_t caps, const char *function_name);

#ifndef SMALL_STAYS_INSIDE
#define SMALL_STAYS_INSIDE 256   // bytes; platformio.ini may say otherwise
#endif
void setup() {
  blackBoxBegin();
#if defined(BOARD_HAS_PSRAM)
  tlsUsePsram();   // before anything opens TLS - see network/tls_psram.cpp
#endif
  Serial.begin(115200);
#if defined(BOARD_HAS_PSRAM)
  // Every malloc under 4096 B came from the inner memory (the core sets CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL so), and with music
  // through the Sense 792 B of it were left (2026-12-30). From here on only the really small stay inside; a block the outer
  // memory cannot give still comes from the inner one. Drivers that must be inside ask for it by name and are not touched.
  heap_caps_malloc_extmem_enable(SMALL_STAYS_INSIDE);
#endif
  heap_caps_register_failed_alloc_callback(onAllocFailed);   // internal heap diagnostics: see loopMark()
  netReserveTake();
  dbgLogBegin();   // restores the remote log's switch from NVS; off costs nothing   // while the heap is still whole: net_reserve.h says why
  // The one owner of the outbound socket, created here and not later: its task
  // stack is .bss, but the PSRAM request buffers and the TLS client are taken
  // now, while nothing transient has touched the heap. src/net/net_broker.h.
  if (!nbBegin()) {
    // Not fatal and not silent: every consumer asks nbUp() and keeps its own
    // fetch path, so the panel works either way - but this is the line that
    // explains why the [nb] log is empty.
    Serial.println("[nb] broker not available: modules will fetch for themselves");
  }
  delay(1000);
  crashReportBegin();   // the last crash from the core dump in flash: src/utils/crash_report.cpp
  healthBegin();   // confirms an OTA image only once it has run: src/health
#if defined(BOARD_WAVESHARE_RGB_MATRIX)
  boardI2cBegin();  // the board's shared I2C bus, once, before any module on it: src/board/board_i2c.h
#if defined(RTC_CHIP_ENABLED)
  rtcBegin();       // the time, before there is a network: src/rtc
#endif
#endif

  // Load settings from flash
  loadSettings();
  MEMTRACE("settings");
#if defined(BOARD_WAVESHARE_RGB_MATRIX)
  // The NS4150B speaker amp's enable (BSP_POWER_AMP_IO, GPIO11) has no pull at reset
  // and nothing else drives it: hold the amp off.
  pinMode(11, OUTPUT);
  digitalWrite(11, LOW);
#endif

  // Mount the animation filesystem (formats the partition on first use)
  animStoreInit();
  keyFilesMove();              // API keys out of NVS, once: config/key_file.h
  MEMTRACE("animstore");
#if defined(CLIPS_SD_ENABLED)
  // The clip gallery on the TF card; without a card it says so and carries on.
  clipSdInit();
  MEMTRACE("clip sd");
#endif

  // Initialize display
  displayAvailable = initDisplay();
  MEMTRACE("display");
#if defined(MEM_TRACE)
  Serial.printf("[mem] display refresh %d Hz, DMA buffer in %s\n", display.refreshRateHz(),
#if defined(SPIRAM_DMA_BUFFER)
                "PSRAM");
#else
                "internal SRAM");
#endif
#endif

  // Apply saved brightness setting
  if (displayAvailable) {
    applyDisplayBrightness();
  }

  if (!displayAvailable) {
    Serial.println("WARNING: Display not available, continuing without display");
  } else {
#if defined(BOOT_SCREEN_ENABLED)
    bootBegin();
    bootStep("CONNECTING TO WIFI");
#else
    display.clearDisplay();
    display.setTextColor(DISPLAY_WHITE);
    display.setTextSize(1);
    display.setCursor(10, 20);
    display.println("PIXEL CLOCK");
    display.setCursor(10, 35);
    display.println("INSERT COIN");
    display.display();
#endif
  }

  // Check if hardcoded WiFi credentials are provided
  bool useManualWiFi = (strlen(HARDCODED_WIFI_SSID) > 0);

  if (useManualWiFi) {
    Serial.println("\n*** USING HARDCODED WIFI CREDENTIALS ***");
    if (!connectManualWiFi(HARDCODED_WIFI_SSID, HARDCODED_WIFI_PASSWORD)) {
      Serial.println("Manual WiFi connection failed!");
      Serial.println("Falling back to WiFiManager portal...");
      useManualWiFi = false;
    }
  }

  if (!useManualWiFi) {
    initNetwork();
  MEMTRACE("network");
  }

  // Keep the radio awake: WiFi modem sleep delays inbound ACKs to the beacon
  // interval, which stalls large web-page transfers for seconds. Power draw
  // is irrelevant next to the LED matrix.
  WiFi.setSleep(false);

#if defined(BOOT_SCREEN_ENABLED)
  bootStep("SETTING THE TIME");
#endif
  // Initialize NTP
  initNTP();
  MEMTRACE("ntp");

  // Apply the scheduled dim/off level now that the time is (usually) synced, so
  // the panel comes up at the correct night brightness instead of the un-dimmed
  // boot value. The loop's checkScheduledBrightness() covers the case where NTP
  // was not yet ready here.
  if (displayAvailable) {
    refreshDisplayBrightnessNow();
  }

  // Initialize WiFi connection status flag
  wifiConnected = (WiFi.status() == WL_CONNECTED);

#if defined(CONTROL_ENCODER_ENABLED)
  // Run-time panel settings from NVS: the knob's feel, the carousel, the flight
  // board selection, the world clock's home and the rail board's station.
  // Before controlBegin(), fbMqttBegin() and railboardBegin(), which subscribe
  // to whatever airport and station are selected by then.
  panelBegin();
  MEMTRACE("panel");
  controlBegin();
#if defined(XIAO_LINK_ENABLED)
  linkBegin();                 // after controlBegin(): it leaves the knob its pins
#endif
  MEMTRACE("control");
#endif
#if defined(NSLUA_ENABLED)
  // Phase 1: prove the runtime exists on this board and that the PSRAM
  // allocator works, before anything is built on top of it. Stateless by
  // design - a persistent state belongs to the render path and comes later.
  if (nslua_begin()) {
    char err[128];
    const bool ok = nslua_run("local t={} for i=1,10 do t[i]=i*i end "
                              "return #t == 10 and t[10] == 100", err, sizeof(err));
    Serial.printf("[nslua] self-test %s%s%s\n",
                  ok ? "PASSED" : "FAILED", ok ? "" : ": ", ok ? "" : err);
    nslua_bindings_dump();
#if defined(LUA_EFFECTS_ENABLED)
    luaEffectsBegin();           // the effect task on core 0 and its frame buffers
#if defined(AGENT_ENABLED)
    agentBegin();                // its state in PSRAM; the work is on the broker's task
#endif
  MEMTRACE("lua effects");
#endif
#if defined(NSLUA_BENCH)
    nsluaBenchBegin();           // phase 6b bench build only
#endif
  } else {
    Serial.println("[nslua] runtime unavailable (no PSRAM?)");
  }
#endif
#if defined(MQTT_BUS_ENABLED)
  mqttBusBegin();
  MEMTRACE("mqtt");
#endif
#if defined(FLIGHTBOARD_DIRECT_ENABLED)
  // Before fbMqttBegin(): with a key stored, the MQTT transport never subscribes.
  // After panelBegin(), which restored the custom airports and the selection.
  aeroDirectBegin();
  MEMTRACE("aero");
#endif
#if defined(FLIGHTBOARD_ENABLED) && defined(FB_MQTT_ENABLED)
  fbMqttBegin();
  MEMTRACE("fb mqtt");
#endif
#if defined(CARDS_ENABLED)
  cardsBegin();
  MEMTRACE("cards");
#endif
#if defined(RAILBOARD_ENABLED)
  // Subscribes now, whatever page is up: the retained boards arrive within a
  // moment of the broker connecting, so the page is populated after a reboot
  // before anyone turns to it.
  railboardBegin();
  MEMTRACE("railboard");
#if defined(RAILBOARD_BOOT_PAGE)
  ctrlPage = PAGE_RAILBOARD;       // a panel that is a station board first
#endif
#endif
#if defined(MEDIAPLAYER_ENABLED)
  mediaBegin();                    // subscribes now: the retained state is in before the page is
#endif
#if defined(MARKET_ENABLED)
  marketBegin();                   // subscribes now and reads the LittleFS record: populated before anyone turns to it
#endif

#if defined(AUDIO_MIC_ENABLED)
  // The onboard microphones' PSRAM buffers. Capture and I2S start only while the visualizer shows them (src/audio/audio_mic.h).
  audioBegin();
  MEMTRACE("audio");
#endif
#if defined(VIZ_WOW_ENABLED)
  vizWowBegin();   // visualizer styles 7-14: their buffers, in PSRAM
  MEMTRACE("viz wow");
#endif

  // Configure hardware watchdog timer
  esp_task_wdt_init(15, true);
  esp_task_wdt_add(NULL);



  // Setup web server
  setupWebServer();
  MEMTRACE("web");

  // Background weather fetcher (idles cheaply while weather is disabled)
  MEMTRACE("weather");
#if defined(CLIMATE_ENABLED)
#if defined(SOUND_ENABLED)
#if defined(TRANSIT_ENABLED)
  transitBegin();
#endif
#if defined(ITELEX_ENABLED)
  telexBegin();
#endif
#if defined(HOME_ENABLED)
  homeBegin();
#endif
  soundBegin();     // the amplifier off first of all; the codec waits for the first sound: src/sound
#endif
  climateBegin();   // the board's SHTC3 on I2C; found and read from loop(): src/climate
  MEMTRACE("climate");
#endif
#if defined(PRESENCE_ENABLED)
  presenceBegin();  // the MTR-1's feed, heard only while a page reads it: src/presence
  MEMTRACE("presence");
#endif
#if defined(IR_ENABLED)
  irBegin();        // the remote's learned map, and its serial console: src/ir
#if defined(TAP_ENABLED)
  tapBegin();       // commands by knocking on the case: src/tap
#endif
  MEMTRACE("ir");
#endif
#if defined(FX3D_ENABLED)
  fx3dBegin();      // 3D scenes and looks, PSRAM only, and /api/fx3d: src/fx3d
#endif

  // Show IP address for 5 seconds (configurable via web interface)
#if defined(BOOT_SCREEN_ENABLED)
  bootLogStart();             // the address is one of its lines
#else
  if (displayAvailable && settings.showIPAtBoot) {
    displayConnected();
    delay(5000);
  }
#endif
}

#if defined(CONTROL_ENCODER_ENABLED)
// ---------------------------------------------------------------- the knob
// Rotation browses everything in one line - each clock style, then each page,
// then the cards. A click selects: on a page with controls of its own it
// enters, rotation then acts inside, and another click comes back out.
static bool     ctrlEntered = false;
#if defined(HOME_ENABLED) && defined(AGENT_ENABLED)
const char *vizTurn(int by);                 // settings_tool.cpp
static uint32_t s_vizSaveMs = 0;             // the style was turned: written when the knob rests
static uint8_t  s_vizFrom = 255;             // the visualizer was entered from RADIO, its fourth stop: this page, 255 no
#endif
static uint32_t ctrlLastEventMs = 0;
static const uint32_t CTRL_ENTER_TIMEOUT_MS = 30000;   // walk away and it browses again

#if defined(WORLDCLOCK_ENABLED)
// Inside the world clock the knob and the remote step the home city through
// the built-in cities and the custom ones, and keep it (panelSetWorldHome, as
// the portal's "home" does). Until 2026-09-23 the page had no stop at all and
// the city could only be changed from the portal. The city made at the
// panel's location is left out: choosing it stores it as a custom city.
static void wcKnob(int8_t d) {
  uint8_t ids[64];
  uint8_t n = 0;
  for (uint8_t i = 0; i < worldClockDefaultCount() && n < sizeof(ids); i++) ids[n++] = i;
  for (uint8_t i = 0; i < WC_CUSTOM_MAX && n < sizeof(ids); i++)
    if (worldClockSlotUsed(i)) ids[n++] = (uint8_t)(WC_ID_CUSTOM + i);
  if (!n) return;
  const uint8_t home = worldClockHome();
  int at = -1;
  for (uint8_t i = 0; i < n; i++) if (ids[i] == home) at = i;
  const int next = at < 0 ? 0 : ((at + d) % (int)n + (int)n) % (int)n;
  if (panelSetWorldHome(ids[next])) return;   // refused: leave it as it is
  static char toast[WC_NAME_MAX + 1];         // the toast keeps the pointer
  WcCity c;
  if (worldClockCity(ids[next], &c)) { strncpy(toast, c.name, sizeof(toast) - 1); toast[sizeof(toast) - 1] = 0; ctrlToast(toast); }
}
#endif

static bool ctrlPageHasControls(uint8_t page) {
#if defined(AGENT_ENABLED)
  if (page == PAGE_PHOTO) return true;
#endif
#if defined(HOME_ENABLED) && defined(AGENT_ENABLED)
  if (page == PAGE_VIZ) return true;                                      // its style
#endif
#if defined(FLIGHTBOARD_ENABLED)
  if (page == PAGE_FLIGHTBOARD) return true;
#endif
#if defined(YACHTRADAR_ENABLED)
  if (page == PAGE_YACHTRADAR) return true;
#endif
#if defined(RAILBOARD_ENABLED)
  if (page == PAGE_RAILBOARD) return true;
#endif
#if defined(MEDIAPLAYER_ENABLED)
  if (page == PAGE_MEDIA) return true;
#endif
#if defined(WORLDCLOCK_ENABLED)
  if (page == PAGE_WORLDCLOCK) return true;   // the home city (the owner, 2026-09-23)
#endif
#if defined(MARKET_ENABLED)
  if (ctrlMarketSub(page) >= 0) return true;
#endif
  (void)page;
  return false;
}

// How long an entered page stays entered without the knob: the market pages
// ask for less (docs/18: 10 s of quiet leaves).
static uint32_t ctrlEnterTimeoutMs(uint8_t page) {
#if defined(MARKET_ENABLED)
  if (ctrlMarketSub(page) >= 0) return marketEnterTimeoutMs();
#endif
  (void)page;
  return CTRL_ENTER_TIMEOUT_MS;
}

// A page its own module keeps off the walk, beyond the portal's switches: a
// market page switched off with display.pages.
static bool ctrlPageVisitable(uint8_t page) {
#if defined(AGENT_ENABLED)
  if (page == PAGE_PHOTO) return photoViewIsOpen();
#endif
#if defined(HOME_ENABLED)
  if (page == PAGE_VIZ) return homeVizVisited();     // always, or while music plays: /home
#endif
#if defined(ITELEX_ENABLED)
  if (page == PAGE_TELEX) return telexVisited();     // the station has a number
#endif
#if defined(XIAO_LINK_ENABLED)
  if (page == PAGE_CAMERA) return senseScreenOn();   // switched on in /sense, and the camera is there
#endif
#if defined(MARKET_ENABLED)
  if (ctrlMarketSub(page) >= 0) return marketPageEnabled((uint8_t)ctrlMarketSub(page));
#endif
#if defined(LUA_EFFECTS_ENABLED) && defined(LUA_STORE_ENABLED)
  // A reserved upload slot with nothing in it: the knob and the carousel skip
  // it, and it never appears as a black page nobody asked for.
  {
    const int16_t e = ctrlLuaEffect(page);
    if (e >= 0 && e >= (int16_t)luaEffectCount()) return false;
  }
#endif
  (void)page;
  return true;
}

static const char *ctrlPageName(uint8_t page) {
  if (page >= PAGE_COUNT) return "CARD";
#if defined(LUA_EFFECTS_ENABLED)
  if (ctrlLuaEffect(page) >= 0) {
    // Static because the caller keeps the pointer for the banner, and only the
    // loop task ever reaches here.
    static char nm[LUA_EFFECT_NAME_CAP];
    luaEffectName((uint8_t)ctrlLuaEffect(page), nm, sizeof(nm));
    return nm;
  }
#endif
#if defined(WORLDCLOCK_ENABLED)
  if (page == PAGE_WORLDCLOCK) return "WORLD CLOCK";
#endif
#if defined(FLIGHTBOARD_ENABLED)
  if (page == PAGE_FLIGHTBOARD) return "FLIGHTS";
#endif
#if defined(RAILBOARD_ENABLED)
  if (page == PAGE_RAILBOARD) return "TRAINS";
#endif
#if defined(YACHTRADAR_ENABLED)
  if (page == PAGE_YACHTRADAR) return "YACHTS";
#endif
#if defined(MEDIAPLAYER_ENABLED)
  if (page == PAGE_MEDIA) return "MEDIA";
#endif
#if defined(AGENT_ENABLED)
  if (page == PAGE_AGENT) return "AGENT";
  if (page == PAGE_PHOTO) return "PHOTO";
#endif
#if defined(HOME_ENABLED)
  if (page == PAGE_VIZ) return "VISUALIZER";
#endif
#if defined(ITELEX_ENABLED)
  if (page == PAGE_TELEX) return "NICKOTEL";        // the owner's name for it, 30 December 2026
#endif
#if defined(XIAO_LINK_ENABLED)
  if (page == PAGE_CAMERA) return "CAMERA";
#endif
#if defined(MARKET_ENABLED)
  if (ctrlMarketSub(page) >= 0) return marketPageName((uint8_t)ctrlMarketSub(page));
#endif
  return "CLOCK";
}

static const char *ctrlEnterHint(uint8_t page) {
#if defined(AGENT_ENABLED)
  if (page == PAGE_PHOTO) return "TURN: ZOOM";
#endif
#if defined(HOME_ENABLED) && defined(AGENT_ENABLED)
  if (page == PAGE_VIZ) return "TURN: STYLE";
#endif
#if defined(FLIGHTBOARD_ENABLED)
  if (page == PAGE_FLIGHTBOARD) return "TURN: AIRPORT";
#endif
#if defined(YACHTRADAR_ENABLED)
  if (page == PAGE_YACHTRADAR) return "TURN: PORT";
#endif
#if defined(RAILBOARD_ENABLED)
  if (page == PAGE_RAILBOARD) return "TURN: LISTS";
#endif
#if defined(WORLDCLOCK_ENABLED)
  if (page == PAGE_WORLDCLOCK) return "TURN: CITY";
#endif
  (void)page;
  return "";
}

// Stable keys for the portal's per-page switches (src/panel/panel.h). A page
// added to CtrlPage without a case here is PANEL_KEY_NONE: always visited.
uint8_t panelPageKey(uint8_t page) {
  if (page >= PAGE_COUNT) return PANEL_KEY_CARDS;
#if defined(LUA_EFFECTS_ENABLED)
  // The effects are a range of pages, not one case: one switch for all of them.
  // Found when the two helpers' branches met: without it they reported "other"
  // and could not be switched off.
  if (ctrlLuaEffect(page) >= 0) return PANEL_KEY_LUA;
#endif
#if defined(MARKET_ENABLED)
  if (ctrlMarketSub(page) >= 0) return PANEL_KEY_MARKET;   // the four pages, one switch
#endif
  switch (page) {
  case PAGE_CLOCK:       return PANEL_KEY_CLOCK;
#if defined(WORLDCLOCK_ENABLED)
  case PAGE_WORLDCLOCK:  return PANEL_KEY_WORLD;
#endif
#if defined(FLIGHTBOARD_ENABLED)
  case PAGE_FLIGHTBOARD: return PANEL_KEY_FLIGHTS;
#endif
#if defined(RAILBOARD_ENABLED)
  case PAGE_RAILBOARD:   return PANEL_KEY_TRAINS;
#endif
#if defined(YACHTRADAR_ENABLED)
  case PAGE_YACHTRADAR:  return PANEL_KEY_YACHTS;
#endif
#if defined(MEDIAPLAYER_ENABLED)
  case PAGE_MEDIA:       return PANEL_KEY_MEDIA;
#endif
  default:               return PANEL_KEY_NONE;
  }
}

// A Lua effect switched out of the walk on its own (panelEffectOn): the knob
// and the carousel pass it, "Show" still shows it.
static bool ctrlEffectInWalk(uint8_t page) {
#if defined(LUA_EFFECTS_ENABLED)
  const int16_t e = ctrlLuaEffect(page);
  if (e >= 0 && e < (int16_t)luaEffectCount()) {
    char nm[LUA_EFFECT_NAME_CAP];
    luaEffectName((uint8_t)e, nm, sizeof(nm));
    return panelEffectOn(nm);
  }
#endif
  (void)page;
  return true;
}

// The next page the knob and the carousel may land on, skipping the ones
// switched off in the portal. The clock cannot be switched off, so the walk
// always ends within one lap.
static uint8_t ctrlNextVisited(uint8_t from, int8_t d) {
  const int n = ctrlPageCount();
  if (!n) return from;
  int p = from;
  for (int k = 0; k < n; k++) {
    p = (p + (d > 0 ? 1 : -1) + n) % n;
    if (panelPageEnabled(panelPageKey((uint8_t)p)) && ctrlPageVisitable((uint8_t)p) && ctrlEffectInWalk((uint8_t)p)) break;
  }
  return (uint8_t)p;
}

static void ctrlBrowse(int8_t d) {
  // A mode forced from the web - an uploaded clip via /api/anim/play, or
  // /api/mode/ambient|clock|viz - held the screen whatever the knob chose:
  // on the panel, 2026-09-14, a clip could not be left. A turn releases it,
  // and before anything else: on 2027-01-01 a turn on the clock's page walked
  // the clock's styles under a clip that stayed (the name of a style, the
  // change of screens, and the same picture). That first turn only takes the
  // clip away.
  if (httpForceAmbient || httpForceClock || httpForceViz) {
    const bool clip = httpForceAmbient;
    httpForceAmbient = httpForceClock = httpForceViz = false;
    if (clip) return;
  }
  if (ctrlPage == PAGE_CLOCK && clockStyleBrowse(d)) return;   // next style, same page
  if (!ctrlPageCount()) return;
  ctrlPage = ctrlNextVisited(ctrlPage, d);
  if (ctrlPage == PAGE_CLOCK) clockStyleBrowseEnter(d);
  else ctrlToast(ctrlPageName(ctrlPage));
#if defined(SOUND_ENABLED)
  soundScreen(ctrlPageName(ctrlPage));
#endif
}

#if defined(FLIGHTBOARD_ENABLED)
// Inside the flight board the knob walks the airports. Arrivals and departures
// take turns on their own every FB_ALT_SECONDS, so the knob no longer has to.
static char fbToast[32];
static void fbKnob(int8_t d) {
  flightboardStepAirport(d > 0 ? +1 : -1);
#if defined(FB_MQTT_ENABLED)
  fbMqttSelectionChanged();   // resubscribes once the knob settles
#endif
  panelNoteFlightboard();     // and it is still this airport after a reboot
  snprintf(fbToast, sizeof(fbToast), "%s", flightboardAirportLabel(flightboardAirportId()));
  ctrlToast(fbToast);
}
#endif

// ---------------------------------------------------------------- the portal
// What the web portal needs from the page model above (src/panel/panel.h).
// Web handlers run inside loop(), on this task, so they may touch it directly.
uint8_t     panelPageCount()             { return ctrlPageCount(); }
const char *panelPageName(uint8_t page)  { return ctrlPageName(page); }
uint8_t     panelCurrentPage()           { return ctrlPage; }
bool        panelEnteredPage()           { return ctrlEntered; }

uint16_t panelPageSeconds(uint8_t page) {
#if defined(CAROUSEL_ENABLED)
  return ctrlPageSeconds(page);
#else
  (void)page;
  return 0;
#endif
}

bool panelShowPage(uint8_t page) {
  // A reserved-but-empty Lua slot is a real page number and an unreal page:
  // the banner would be blank and the screen would hold the last frame drawn.
  if (!ctrlPageVisitable(page)) return false;
  if (page >= ctrlPageCount()) return false;
#if defined(CAROUSEL_ENABLED)
  carouselNote();             // held for the idle time, as if the knob had put it there
#endif
  ctrlEntered = false;
  httpForceAmbient = httpForceClock = httpForceViz = false;   // as a knob turn does
  ctrlPage = page;
  ctrlToast(page == PAGE_CLOCK ? nullptr : ctrlPageName(page));   // null: the style name
  // loop() sets these before it serves the web, so without this the frame drawn
  // right after the request would still be the previous page.
#if defined(FLIGHTBOARD_ENABLED)
  httpForceFlightboard = (ctrlPage == PAGE_FLIGHTBOARD);
#endif
#if defined(YACHTRADAR_ENABLED)
  httpForceYachtRadar  = (ctrlPage == PAGE_YACHTRADAR);
#endif
  return true;
}

void panelNext() { panelShowPage(ctrlNextVisited(ctrlPage, +1)); }

bool panelShowStyle(uint8_t styleId) {
  if (!clockStyleSelect(styleId)) return false;
  return panelShowPage(PAGE_CLOCK);
}
#endif  // CONTROL_ENCODER_ENABLED

// ========== loop() ==========
// The longest loop() pass in the last 10 s, for /api/info: a slow page change or
// a stuttering effect shows up here before anyone has to guess.
static uint32_t s_loopPrevUs = 0, s_loopMaxUs = 0, s_loopMaxLastUs = 0, s_loopWinMs = 0;
uint32_t loopMaxMs() { return s_loopMaxLastUs / 1000UL; }

// Which part of loop() took longest in the same 10 s window, for /api/info, and a
// serial line for any part over 200 ms. loopMark() closes the part that ends
// where it is called. Added 2026-09-14 to find a 0.7-1 s stall seen after page
// and style changes, which the settings write turned out not to be.
static uint32_t s_markUs = 0, s_partMaxUs = 0, s_partMaxLastUs = 0;
static const char *s_partMaxTag = "", *s_partMaxLastTag = "";
// Internal heap, added 2026-09-15: on the panel the minimum free internal heap fell
// to about 1.3 KB twice with nothing on serial. loopMark() now says during which
// part of loop() that minimum dropped by 1 KB or more, and a failed-allocation hook
// records the last allocation that failed and the task that asked. The hook only
// writes plain fields; the loop prints, into a stack buffer (Print::printf would
// malloc for lines over 64 bytes, exactly when memory is short).
static uint32_t s_heapMinSeen = 0;
static volatile uint32_t s_allocFails = 0, s_allocFailBytes = 0, s_allocFailCaps = 0;
static char s_allocFailTask[16] = "";
static uint32_t s_allocFailsPrinted = 0;
// Which task is inside the reserve's own allocation, or null. A bare flag would
// have swallowed a failure on ANY task while ours was allocating - and the radio
// runs on the other core here (CONFIG_ESP32_WIFI_TASK_PINNED_TO_CORE_0 against
// CONFIG_ARDUINO_RUNNING_CORE 1), so the signal this protects is exactly the one
// it could have eaten. xTaskGetCurrentTaskHandle lives in IRAM, so the hook may
// call it.
static TaskHandle_t volatile s_reserveAllocTask = nullptr;
// When the Wi-Fi task last failed an allocation. The web path reads it and
// stops sending the portal's big blobs while the radio is starving: measured
// 2026-09-20, 1,626 B with caps 0x80c (internal + 8-bit + DMA), 25 failures in
// eleven seconds, after which the panel left the network for minutes with the
// firmware still running (the knowledge base, drafts/28-portal-hang-2026-09-20).
// 0 means never; stamped in loop context, not in the IRAM hook.
static uint32_t s_allocFailWifiMs = 0;
// Counted in the hook itself rather than read back from s_allocFailTask later:
// the hook fires for every task, so one failure on loopTask or tiT arriving last
// in a burst would otherwise overwrite the name and hide the radio's - exactly
// in the case this exists for. A four-byte inline compare, so no library call
// appears in IRAM.
static volatile uint32_t s_allocFailWifi = 0;
static uint32_t s_allocFailWifiSeen = 0;
static IRAM_ATTR void onAllocFailed(size_t size, uint32_t caps, const char *) {   // called from IRAM heap code
  if (s_reserveAllocTask == xTaskGetCurrentTaskHandle()) return;   // our own reserve, on our own task
  s_allocFailBytes = (uint32_t)size;
  s_allocFailCaps = caps;
  const char *name = pcTaskGetName(nullptr);
  if (name && name[0] == 'w' && name[1] == 'i' && name[2] == 'f' && name[3] == 'i' && name[4] == 0) s_allocFailWifi++;
  strncpy(s_allocFailTask, name ? name : "?", sizeof(s_allocFailTask) - 1);
  s_allocFails++;
}
// The reserve (net_reserve.h): taken at boot while the heap is whole, given up
// the moment the radio starts failing, taken back after it has been quiet.
static void *s_netReserve = nullptr;
static uint32_t s_netReserveDrops = 0;
static uint32_t s_netReserveTryMs = 0;   // when the last attempt was made
static bool s_netReserveFailed = false;  // and whether it came back empty
// True only while our own reserve allocation is in flight. The failed-allocation
// hook skips it: otherwise a fragmented heap - the exact case this exists for -
// would have the panel's own 8 KB request overwrite s_allocFailTask with
// "loopTask", and /api/info would report that instead of the radio's failure.
// That signal is what the whole portal fix is built on; it must stay the radio's.
static void netReserveTake() {
  if (!NET_RESERVE_BYTES) return;   // off: see net_reserve.h for what it cost
  if (s_netReserve) return;
  // A failed attempt is not repeated every pass: the malloc walks the heap, the
  // log line costs about ten milliseconds of blocking Serial, and both would
  // repeat thousands of times a minute in the state that caused the failure.
  const uint32_t now = millis();
  if (s_netReserveFailed && now - s_netReserveTryMs < NET_RESERVE_REARM_MS) return;
  s_netReserveTryMs = now;
  s_reserveAllocTask = xTaskGetCurrentTaskHandle();
  void *p = heap_caps_malloc(NET_RESERVE_BYTES, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT | MALLOC_CAP_DMA);
  s_reserveAllocTask = nullptr;
  s_netReserve = p;
  const bool failedNow = (p == nullptr);
  if (failedNow != s_netReserveFailed || p) {   // a success always follows a release, so at most two lines a minute
    dbgLogf("[net] reserve %s: %u B, internal free %u, largest %u\n", p ? "held" : "NOT taken",
            (unsigned)NET_RESERVE_BYTES, (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
            (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
  }
  s_netReserveFailed = failedNow;
}
static void netReserveRelease() {
  if (!s_netReserve) return;
  heap_caps_free(s_netReserve);
  s_netReserve = nullptr;
  s_netReserveDrops++;
  dbgLogf("[net] reserve released for the radio: internal free %u, largest %u\n",
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
}
bool     netReserveHeld()  { return s_netReserve != nullptr; }
uint32_t netReserveDrops() { return s_netReserveDrops; }

uint32_t allocFailCount() { return s_allocFails; }
uint32_t allocFailLastBytes() { return s_allocFailBytes; }
const char *allocFailLastTask() { return s_allocFailTask; }

// Milliseconds since the Wi-Fi task last failed an allocation, or
// ALLOC_FAIL_WIFI_NEVER when it never has. Unsigned elapsed time, so the
// millis() wrap needs no special case.
// The arithmetic lives in web_heap_backoff.h so the host test can drive it
// across the millis() wrap; only the reading of the clock is here. At the clamp
// the stamp is forgotten, so an age that has run past 24.8 days cannot come
// back round and refuse for a window - both this and the web path run on the
// loop task, so the write needs no guard.
uint32_t allocFailWifiAgeMs() {
  if (!s_allocFailWifiMs) return ALLOC_FAIL_WIFI_NEVER;
  const uint32_t age = webHeapFailAgeMs(millis(), s_allocFailWifiMs);
  if (age >= ALLOC_FAIL_WIFI_NEVER - 1) { s_allocFailWifiMs = 0; return ALLOC_FAIL_WIFI_NEVER; }
  return age;
}

static void loopMark(const char *tag) {
  blackBoxLoop(tag);
  const uint32_t nowUs = micros();
  const uint32_t us = s_markUs ? nowUs - s_markUs : 0;
  s_markUs = nowUs;
  if (us > s_partMaxUs) { s_partMaxUs = us; s_partMaxTag = tag; }
  if (us > 200000UL) dbgLogf("[loop] %s took %u ms\n", tag, (unsigned)(us / 1000UL));
  char line[192];
  const uint32_t heapMin = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL);
  if (s_heapMinSeen && heapMin + 1024 <= s_heapMinSeen) {
    const int n = snprintf(line, sizeof(line),
                           "[mem] internal minimum %u -> %u B during %s (free %u, largest %u, dma %u/%u, tasks %u)\n",
                           (unsigned)s_heapMinSeen, (unsigned)heapMin, tag,
                           (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                           (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                           (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA),
                           (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA),
                           (unsigned)uxTaskGetNumberOfTasks());
    if (n > 0) dbgLogWrite(line, (uint32_t)(n < (int)sizeof(line) ? n : (int)sizeof(line) - 1));
  }
  if (!s_heapMinSeen || heapMin < s_heapMinSeen) s_heapMinSeen = heapMin;
  if (s_allocFails != s_allocFailsPrinted) {
    s_allocFailsPrinted = s_allocFails;
    if (s_allocFailWifi != s_allocFailWifiSeen) {
      s_allocFailWifiSeen = s_allocFailWifi;
      s_allocFailWifiMs = millis();
      if (!s_allocFailWifiMs) s_allocFailWifiMs = 1;   // 0 is "never"
    }
    const int n = snprintf(line, sizeof(line), "[mem] allocation failed: %u B, caps 0x%x, task %s, %u so far, before %s\n",
                           (unsigned)s_allocFailBytes, (unsigned)s_allocFailCaps, s_allocFailTask,
                           (unsigned)s_allocFailsPrinted, tag);
    if (n > 0) dbgLogWrite(line, (uint32_t)(n < (int)sizeof(line) ? n : (int)sizeof(line) - 1));
  }
}
const char *loopSlowPart() { return s_partMaxLastTag; }
uint32_t loopSlowPartMs() { return s_partMaxLastUs / 1000UL; }

#if defined(SD_JOURNAL_ENABLED)
// Into the journal on the card: once at the start why the panel started, then
// every minute how it is.
extern uint32_t webRefusedCount();
static void journalState() {
#if defined(AGENT_TEST_HOST)
  sdJournalWrite("/littlefs/card", 1ULL << 40);           // a twin has no card, so no card task: this one, for the tests
#endif
  static uint32_t next = 0;
  static bool first = true;
  if (!first && (int32_t)(millis() - next) < 0) return;
  char line[256];
  if (first) {
    if (time(nullptr) < 1600000000 && millis() < 90000) return;   // for the right time on it
    first = false;
    JsonDocument d(psramJson());
    crashReportToJson(d);
    String crash;
    if (d["lastCrash"]["thisBoot"] | false) serializeJson(d["lastCrash"], crash);
    sdJournalNote((String("[start] firmware ") + FIRMWARE_VERSION + ", built " __DATE__ " " __TIME__ ", reset reason " + (int)esp_reset_reason() +
                   (crash.length() ? ", after a crash: " + crash : String(""))).c_str());
    if (blackBoxSaid()[0]) sdJournalNote((String("[hang] ") + blackBoxSaid()).c_str());
    // Who fills the settings store: entries of 32 bytes by namespace.
    nvs_stats_t st;
    if (nvs_get_stats(nullptr, &st) == ESP_OK) {
      String l = String("[nvs] ") + (unsigned)st.used_entries + " used, " + (unsigned)(st.free_entries > 126 ? st.free_entries - 126 : 0) + " left:", seen = " ";
      for (nvs_iterator_t it = nvs_entry_find("nvs", nullptr, NVS_TYPE_ANY); it; it = nvs_entry_next(it)) {
        nvs_entry_info_t e;
        nvs_entry_info(it, &e);
        if (seen.indexOf(String(" ") + e.namespace_name + " ") >= 0) continue;
        seen += String(e.namespace_name) + " ";
        nvs_handle_t h;
        size_t n = 0;
        if (nvs_open(e.namespace_name, NVS_READONLY, &h)) continue;
        nvs_get_used_entry_count(h, &n);
        nvs_close(h);
        l += String(" ") + e.namespace_name + " " + (unsigned)n;
      }
      sdJournalNote(l.c_str());
    }
  }
  next = millis() + 60000;
  snprintf(line, sizeof line, "[state] up %u s, page %s, internal free %u min %u largest %u, dma min %u, psram free %u, alloc fails %u, rssi %d, web refused %u",
           (unsigned)(millis() / 1000), ctrlPageName(ctrlPage), (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
           (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
           (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA), (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
           (unsigned)s_allocFails, (int)WiFi.RSSI(), (unsigned)webRefusedCount());
  sdJournalNote(line);
}
#endif

void loop() {
  loopMark("between passes");
#if defined(AGENT_ENABLED)
  blackBoxHeap(ctrlPageName(ctrlPage), agentOnScreen() ? "the agent's scene" : pipeCount() ? "the pipe has been used" : "");
#else
  blackBoxHeap(ctrlPageName(ctrlPage), "");
#endif
  {
    const uint32_t nowUs = micros();
    if (s_loopPrevUs && nowUs - s_loopPrevUs > s_loopMaxUs) s_loopMaxUs = nowUs - s_loopPrevUs;
    s_loopPrevUs = nowUs;
    if (millis() - s_loopWinMs >= 10000UL) { s_loopWinMs = millis(); s_loopMaxLastUs = s_loopMaxUs; s_loopMaxUs = 0; s_partMaxLastUs = s_partMaxUs; s_partMaxLastTag = s_partMaxTag; s_partMaxUs = 0; }
  }
  // Feed watchdog
  esp_task_wdt_reset();
#if defined(NSLUA_BENCH)
  nsluaBenchLoop();
#endif

#if defined(CONTROL_ENCODER_ENABLED)
  // One knob: rotation browses, a click selects (see "the knob" above loop()).
  //
  // The httpForce* flags these drive are named after the HTTP routes, but no
  // web route writes these two - they are set here and nowhere else. Two
  // consequences worth knowing: with the encoder compiled out both pages are
  // unreachable, and /api/status does not report them.
#if defined(XIAO_LINK_ENABLED)
  linkLoop();
#endif
  controlLoop();
  if (ctrlEntered && millis() - ctrlLastEventMs > ctrlEnterTimeoutMs(ctrlPage)) ctrlEntered = false;
#if defined(LUA_EFFECTS_ENABLED)
  if (!ctrlEntered) luaEffectsKnobOut();
#endif
  for (CtrlEvent e = controlTake(); e != CTRL_NONE; e = controlTake()) {
#if defined(CAROUSEL_ENABLED)
    carouselNote();            // somebody is here; stop advancing on our own
#endif
#if defined(NIGHT_CLOCK_ENABLED)
    if (!nightOnScreen()) nightTouch();                   // also for a touch that an answer or a photograph takes for itself
#endif
    holidayTouch();
    ctrlLastEventMs = millis();
#if defined(BOOT_SCREEN_ENABLED)
    if (bootActive()) { bootSkip(); continue; }
#endif
#if defined(FX3D_ENABLED)
    if (fx3dOwnsScreen()) { fx3dStop(); continue; }   // the first touch gives the panel back
#endif
#if defined(AGENT_ENABLED)
    if (agentPhotoOnScreen() && (e == CTRL_PRESS || e == CTRL_LONG)) {   // a click on a photograph: turns zoom it
      agentDismiss();
      photoViewOpen(true);
      if (photoViewIsOpen()) { ctrlPage = PAGE_PHOTO; ctrlEntered = true; ctrlToast("TURN: ZOOM"); }
      continue;
    }
    if (agentOnScreen()) {                                // the first touch gives the page back
#if defined(VOICE_IN_ENABLED)
      voiceInStop();
#endif
      agentDismiss();
      continue;
    }
#if defined(VOICE_IN_ENABLED)
    if (ctrlPage == PAGE_AGENT && (e == CTRL_PRESS || e == CTRL_LONG)) {   // a click on the agent's own page: speak
      String why;
      if (!voiceInStart(why)) agentHeard(nullptr, why.c_str());
      continue;
    }
#endif
#endif
#if defined(NIGHT_CLOCK_ENABLED)
    if (nightEvent(e)) continue;                          // by night a turn gives the panel back, a press is the clock's brightness
#endif
    // One meaning for the switch: held a little too long, it is still a click.
    if (e == CTRL_LONG) e = CTRL_PRESS;
#if defined(CARDS_ENABLED)
    // A notification owns the screen, so the first click dismisses it and does
    // nothing else. Anything other than that would act on a page you cannot see.
    if (cardsNotifyActive() && e == CTRL_PRESS) {
      cardsNotifyDismiss();
      continue;
    }
    if (ctrlPage >= ctrlPageCount()) { ctrlPage = PAGE_CLOCK; ctrlEntered = false; }  // card expired
#endif
#if defined(SYNC_EVENTS_ENABLED)
    {
      // Every gesture that reaches a page or an effect, out to the twin's sync
      // before it acts (sync_events.h) - after the two that swallow it (the 3D
      // scene, a notification). One made by /api/ir/do is that request's.
      const uint8_t src = controlTakenSource();
      const SyncBy by = src == CTRL_SRC_KNOB ? SYNC_BY_KNOB : src == CTRL_SRC_IR ? SYNC_BY_IR : syncSimulatedBy();
      syncInput(e == CTRL_CW ? SYNC_IN_CW : e == CTRL_CCW ? SYNC_IN_CCW : SYNC_IN_PRESS, by);
    }
#endif
    if (e == CTRL_PRESS) {
#if defined(LUA_EFFECTS_ENABLED)
      // An effect page has nothing to enter: its click belongs to the effect
      // (px.button) - the knob's, and the remote's OK, which holds this same
      // switch. OCEANARIUM switches its tank lights with it.
      // One that asks for the knob (px.knob) is entered by it, stop by stop.
      if (ctrlLuaEffect(ctrlPage) >= 0) {
#if defined(HOME_ENABLED) && defined(AGENT_ENABLED)
        const bool in = ctrlEntered;
        if (luaEffectsKnobStops()) ctrlEntered = luaEffectsKnobClick(ctrlEntered);
        // RADIO: station, volume, face, and then the visualizers to the music that plays (the owner, 2026-12-29).
        char name[LUA_EFFECT_NAME_CAP];
        luaEffectName((uint8_t)ctrlLuaEffect(ctrlPage), name, sizeof name);
        if (in && !ctrlEntered && !strcmp(name, "RADIO")) {
          s_vizFrom = ctrlPage; ctrlPage = PAGE_VIZ; ctrlEntered = true;
          vizNoteForced(); ctrlToast("TURN: VISUAL");
          continue;
        }
#else
        if (luaEffectsKnobStops()) ctrlEntered = luaEffectsKnobClick(ctrlEntered);
#endif
        luaEffectsClick();
        continue;
      }
#endif
#if defined(HOME_ENABLED) && defined(AGENT_ENABLED)
      if (ctrlPage == PAGE_VIZ && ctrlEntered && s_vizFrom != 255) {      // and back to the radio
        ctrlPage = s_vizFrom; s_vizFrom = 255; ctrlEntered = false; ctrlToast("TURN: PAGES");
        continue;
      }
#endif
#if defined(MEDIAPLAYER_ENABLED)
      // A row of controls: a turn walks it, a click does what is lit (media_page.cpp).
      if (ctrlPage == PAGE_MEDIA) {
        ctrlEntered = mediaKnobClick(ctrlEntered);
#if defined(HOME_ENABLED) && defined(AGENT_ENABLED)
        if (mediaWantsViz()) {                             // to the visualizers and, by a click there, back: as from RADIO
          s_vizFrom = ctrlPage; ctrlPage = PAGE_VIZ; ctrlEntered = true;
          vizNoteForced(); ctrlToast("TURN: VISUAL");
          continue;
        }
#endif
        if (!ctrlEntered) ctrlToast(mediaKnobHint());      // inside, the page says it itself, on the rows a toast would cover
        continue;
      }
#endif
#if defined(MARKET_ENABLED)
      // Two or three stops: WINDOW, then the page's own list, then out.
      if (ctrlMarketSub(ctrlPage) >= 0) {
        ctrlEntered = marketKnobClick((uint8_t)ctrlMarketSub(ctrlPage), ctrlEntered);
        ctrlToast(marketKnobHint());
        continue;
      }
#endif
#if defined(RAILBOARD_ENABLED)
      // LISTS, then STATION when a list of stations has been set, then out.
      // The station stop is skipped entirely when there is none, because a stop
      // where the knob does nothing is worse than one fewer stop.
      if (ctrlPage == PAGE_RAILBOARD) {
        ctrlEntered = railboardKnobClick(ctrlEntered);
        ctrlToast(railboardKnobHint());
        continue;
      }
#endif
#if defined(YACHTRADAR_ENABLED)
      if (ctrlPage == PAGE_YACHTRADAR) {               // PORT, VESSELS, out
        ctrlEntered = yachtRadarKnobClick(ctrlEntered);
        ctrlToast(yachtRadarKnobHint());
        continue;
      }
#endif
#if defined(ITELEX_ENABLED)
      if (ctrlPage == PAGE_TELEX) {                    // the page says itself what a turn does
        ctrlEntered = telexClick(ctrlEntered);
        if (!ctrlEntered) ctrlToast("TURN: PAGES");
        continue;
      }
#endif
      if (ctrlPageHasControls(ctrlPage)) {
        ctrlEntered = !ctrlEntered;
        ctrlToast(ctrlEntered ? ctrlEnterHint(ctrlPage) : "TURN: PAGES");
      }
      continue;                // a page without controls has nothing to select
    }
    const int8_t d = (e == CTRL_CW) ? 1 : -1;
    if (!ctrlEntered) { ctrlBrowse(d); continue; }
#if defined(LUA_EFFECTS_ENABLED)
    if (ctrlLuaEffect(ctrlPage) >= 0) { luaEffectsKnobTurn(d); continue; }
#endif
#if defined(MARKET_ENABLED)
    if (ctrlMarketSub(ctrlPage) >= 0) { marketKnob((uint8_t)ctrlMarketSub(ctrlPage), d); continue; }
#endif
    switch (ctrlPage) {
#if defined(AGENT_ENABLED)
    case PAGE_PHOTO:       photoViewZoom(d); break;
#endif
#if defined(HOME_ENABLED) && defined(AGENT_ENABLED)
    case PAGE_VIZ:         ctrlToast(vizTurn(d)); s_vizSaveMs = millis() | 1; break;
#endif
#if defined(FLIGHTBOARD_ENABLED)
    case PAGE_FLIGHTBOARD: fbKnob(d); break;
#endif
#if defined(YACHTRADAR_ENABLED)
    case PAGE_YACHTRADAR:  yachtRadarKnob(d); break;
#endif
#if defined(RAILBOARD_ENABLED)
    // Inside the rail board the knob steps departures, arrivals, diagnostics;
    // the choice holds the 10 s alternation for RB_HOLD_S (railboard.h).
    case PAGE_RAILBOARD:   railboardKnob(d); break;
#endif
#if defined(MEDIAPLAYER_ENABLED)
    case PAGE_MEDIA:       mediaKnob(d); break;
#endif
#if defined(WORLDCLOCK_ENABLED)
    case PAGE_WORLDCLOCK:  wcKnob(d); break;
#endif
#if defined(ITELEX_ENABLED)
    case PAGE_TELEX:       telexTurn(d); break;
#endif
    default:               ctrlEntered = false; ctrlBrowse(d); break;
    }
  }
#if defined(AGENT_ENABLED)
  journalState();
#if defined(SOUND_ENABLED)
  soundLoop();
  loopMark("sound");
#endif
  agentLoop();               // before the carousel: an answer on the screen holds it
#if defined(HOME_ENABLED) && defined(AGENT_ENABLED)
  if (s_vizSaveMs && millis() - s_vizSaveMs > 3000) { s_vizSaveMs = 0; saveSettings(); }
#endif
#if defined(CAROUSEL_ENABLED)
#if defined(BOOT_SCREEN_ENABLED)
  if (bootActive()) carouselNote();
#endif
  if (agentOnScreen()) carouselNote();
#if defined(ITELEX_ENABLED)
  if (ctrlPage == PAGE_TELEX && telexBusy()) carouselNote();     // not away from a telegram that is being written
  if (telexCalls() && (ctrlPage != PAGE_TELEX || !ctrlEntered)) { ctrlPage = PAGE_TELEX; ctrlEntered = true; carouselNote(); }
  if (telexCalls()) ctrlLastEventMs = millis();      // or the knob's own timeout lets go of the screen, and the first turn pages away instead of refusing
  // also when the screen is shown already but the knob turns pages: a turn must refuse, not leave      // a call brings its screen (never by night: then nothing rings)
#endif
#if defined(HOME_ENABLED)
  {
    // Music brings the visualizer and takes it away again. Not over the night, an answer, an alarm or a page the knob is inside.
    static uint8_t before = PAGE_CLOCK, was = PAGE_CLOCK;
    const bool busy = agentOnScreen() || errandsRinging() || ctrlEntered || httpForceAmbient
#if defined(NIGHT_CLOCK_ENABLED)
                      || nightOnScreen()
#endif
        ;
    const int turn = homeVizTurn(ON_VIZ, busy);
    if (turn > 0) { before = ctrlPage; ctrlPage = PAGE_VIZ; ctrlToast("VISUALIZER"); }
    if (turn < 0 && ON_VIZ) ctrlPage = ctrlPageVisitable(before) ? before : (uint8_t)PAGE_CLOCK;
    if (ON_VIZ && was != PAGE_VIZ) vizNoteForced();      // ten seconds for the first sound to come
    if (!ON_VIZ) s_vizFrom = 255;
    else if (s_vizFrom != 255) { if (soundMusic()) carouselNote(); }      // from the radio: it stays while the station plays
    if (ON_VIZ && homeVizHolds()) carouselNote();
    if (ON_VIZ && s_vizFrom == 255 && !ctrlEntered && !homeVizVisited() && !homeVizHolds()) ctrlPage = ctrlNextVisited(ctrlPage, +1);   // its music is over
    was = ctrlPage;
  }
#endif
#if defined(NIGHT_CLOCK_ENABLED)
  if (nightOnScreen()) carouselNote();     // nothing walks behind the night clock
#endif
  {
    // A festive screen whose day has come (src/holiday): it takes the panel when nobody has it, and nothing walks behind it.
    const bool busy = agentOnScreen() || errandsRinging() || ctrlEntered || httpForceAmbient
#if defined(NIGHT_CLOCK_ENABLED)
                      || nightOnScreen()
#endif
#if defined(BOOT_SCREEN_ENABLED)
                      || bootActive()
#endif
        ;
    const int fx = holidayLoop(busy);
    if (fx >= 0) luaEffectShow((uint8_t)fx);
    if (holidayHolds()) carouselNote();
  }
#endif
  loopMark("agent");
#endif
#if defined(CAROUSEL_ENABLED)
  // Advance only when the knob has been quiet for a while, so the page you
  // chose stays where you left it until you have walked away from it.
  if (carouselDue(ctrlPageSeconds(ctrlPage))) {
#if defined(SYNC_EVENTS_ENABLED)
    syncNoteCause(SYNC_BY_CAROUSEL);
#endif
    // With "walk every clock style" (CAROUSEL_ALL_STYLES by default, switchable
    // in the portal) each style takes a slot of its own on the clock page, and
    // the page moves on once the last style has had its turn.
    const bool stay = (ctrlPage == PAGE_CLOCK) && panelCarousel().allStyles &&
                      clockStyleCarouselNext();
    if (!stay) ctrlPage = ctrlNextVisited(ctrlPage, +1);
#if defined(XIAO_LINK_ENABLED)
    if (!stay && ctrlPage == PAGE_CAMERA) ctrlPage = ctrlNextVisited(ctrlPage, +1);   // a camera is switched on by a person only
#endif
  }
  if (ctrlPage >= ctrlPageCount()) ctrlPage = PAGE_CLOCK;
#endif
#if defined(LUA_EFFECTS_ENABLED)
  // The web UI picks an effect by index: it becomes the page, as a knob turn
  // would make it, and holds the carousel as a knob turn does.
  {
    const int16_t asked = luaEffectsTakeShowRequest();
    if (asked >= 0) {
      ctrlPage = (uint8_t)(PAGE_LUA_FIRST + asked);
      ctrlEntered = false;
#if defined(CAROUSEL_ENABLED)
      carouselNote();
#endif
    }
  }
  loopMark("knob and pages");
  // Opens the effect on its task when its page arrives, closes it when it goes.
#if defined(AGENT_ENABLED)
  {
    // An answer stays until somebody turns to another screen. The knob and the
    // remote say so above; a page or a clock style chosen in the portal, here.
    static uint8_t agentPage = 0xff, agentStyle = 0;
    if ((ctrlPage != agentPage || settings.clockStyle != agentStyle) && agentPage != 0xff && agentOnScreen()) agentDismiss();
    agentPage = ctrlPage; agentStyle = settings.clockStyle;
  }
  if (agentThinking()) holidayTouch();
#if defined(NIGHT_CLOCK_ENABLED)
  if (agentThinking()) nightTouch();             // the agent has the panel; its answer is seen, two minutes from its end
  // The night's clock is up: the agent's page would lie over it, a turn would be the clock's brightness and a press would
  // speak, and there was no way out till the morning (28 Dec 2026).
  if (ctrlPage == PAGE_AGENT && nightOnScreen()) { ctrlPage = PAGE_CLOCK; ctrlEntered = false; }
#endif
  agentHome(ctrlPage == PAGE_AGENT);
  luaEffectsSelect(agentOnScreen() || ctrlPage == PAGE_AGENT ? LUA_FX_RAM : ctrlLuaEffect(ctrlPage));
#else
  luaEffectsSelect(ctrlLuaEffect(ctrlPage));
#endif
  loopMark("lua select");
#endif
#if defined(FLIGHTBOARD_ENABLED)
  httpForceFlightboard = (ctrlPage == PAGE_FLIGHTBOARD);
#endif
  clockStyleTick();          // deferred NVS write, once the knob settles
  panelTick();               // the same for the portal's panel settings
  loopMark("style and panel saves");
#if defined(YACHTRADAR_ENABLED)
  httpForceYachtRadar  = (ctrlPage == PAGE_YACHTRADAR);
#endif
#endif  // CONTROL_ENCODER_ENABLED

#if defined(MQTT_BUS_ENABLED)
  // Runs regardless of which page is up: unlike the AIS websocket this costs
  // almost nothing idle, and a retained payload that arrives while the clock is
  // showing means the page is already populated when you turn to it.
  mqttBusLoop();
  loopMark("mqtt");
#if defined(ITELEX_ENABLED)
  telexLoop();
  loopMark("telex");
#endif
#endif
#if defined(FLIGHTBOARD_ENABLED) && defined(FB_MQTT_ENABLED)
  fbMqttLoop();
  loopMark("flight board mqtt");
#endif
#if defined(FLIGHTBOARD_ENABLED)
  // The AeroAPI fetch, lists and tracked flights alike, only while the page is
  // up; nothing without FLIGHTBOARD_DIRECT_ENABLED.
  flightboardTick(httpForceFlightboard);
  loopMark("flight board");
#endif
#if defined(CARDS_ENABLED)
  cardsLoop();
  loopMark("cards");
#endif
#if defined(RAILBOARD_ENABLED)
  railboardLoop();           // the retained station selection, once connected
  loopMark("rail board");
#endif
  weatherLoop();             // starts a one-shot fetch task when one is due
  loopMark("weather");
#if defined(CLIMATE_ENABLED)
  climateLoop();             // at most one I2C transaction to the board's SHTC3, none while a line is held low
  loopMark("climate");
#if defined(MQTT_BUS_ENABLED)
  climateHaLoop();           // its Home Assistant sensors: MQTT only, so "climate" above means I2C
  loopMark("climate ha");
#endif
#endif
#if defined(TRANSIT_ENABLED)
  transitLoop();             // the sounds of a change of screens
#endif
#if defined(PANEL_LUA_ENABLED)
  panelLuaLoop();            // what a screen asks of the panel
#endif
#if defined(SKY_ENABLED)
  skyLoop();                 // adsb.fi, while a script reads `sky`
#endif
#if defined(PRESENCE_ENABLED)
  presenceLoop();            // the radar's trail ring while a page reads it; subscribes and unsubscribes
  loopMark("presence");
#endif
#if defined(FX3D_ENABLED)
  fx3dLoop();                // the glasses profile's deferred NVS write; the 3D bench's schedule
  loopMark("fx3d");
#endif
#if defined(IR_ENABLED)
  irLoop();                  // decoded frames and the serial console; the detents go to the knob's task
#if defined(TAP_ENABLED)
  tapLoop();
#endif
  loopMark("ir");
#endif
#if defined(MEDIAPLAYER_ENABLED)
  mediaLoop();               // the selection out, coalesced volume, the knob's timers
  loopMark("media");
#endif
#if defined(MARKET_ENABLED)
  marketLoop();              // the config out, deferred NVS and LittleFS writes, the knob's timers
  loopMark("market");
#endif

#if defined(YACHTRADAR_ENABLED)
  // It asks Pelyr about its port only while its page is up.
  {
    static bool yrWasOn = false;
    if (httpForceYachtRadar != yrWasOn) {
      if (httpForceYachtRadar) yachtRadarBegin();
      else                     yachtRadarStop();
      yrWasOn = httpForceYachtRadar;
    }
    yachtRadarLoop();
  }
#endif
  loopMark("yacht radar");

  // Check and apply scheduled brightness (time-based dimming)
  checkScheduledBrightness();
  loopMark("brightness");

  // Handle web server requests
  {
    extern const char *webLastUri();
    const uint32_t httpFromUs = micros();
    if (!netAsking()) webServe();
    // Which request, when one holds the loop: the part profiler names only the part.
    if (micros() - httpFromUs > 200000UL)
      Serial.printf("[loop] web %s took %u ms\n", webLastUri(), (unsigned)((micros() - httpFromUs) / 1000UL));
  }
  loopMark("web server");
#if defined(SYNC_EVENTS_ENABLED)
  syncAfterHttp(webRequestCount());   // a request that changed the screen is its cause
  syncEventsLoop();                    // and a changed screen goes out to the listeners
  loopMark("sync events");
#endif
  // The radio's reserve follows the same signal the portal's back-off does.
  if (netReserveWanted(allocFailWifiAgeMs())) netReserveTake();
  else netReserveRelease();
  loopMark("net reserve");

  // Handle UDP packets - always process to track PC online status accurately
  handleUDP();
#if defined(AUDIO_MIC_ENABLED)
  // The microphones' newest spectrum packet, when they are the visualizer's source.
  // Both halves must agree. The renderer draws the visualiser on
  // httpForceViz && vizShouldDisplay(); telling the microphone only the first
  // half meant that when the microphone failed to come up, vizShouldDisplay()
  // went false after ten seconds, the panel drew the clock - and audio's
  // `wanted` stayed true for ever, so the stop was never requested, the I2S
  // driver was never uninstalled and its task never deleted. 9.2 KB of internal
  // RAM held until a reboot, and the task re-created every 30 s. That is the
  // debt from 2026-09-15, "the audio visualiser hangs the panel".
  //
  // vizShouldDisplay() alone is not enough, and the first version of this fix
  // traded the leak for something worse: that answer is true *because* the
  // microphone is feeding the visualiser, so a first attempt that failed to
  // come up went false after ten seconds and was never asked again - the retry
  // is on a 30 s cadence and needs to still be wanted when it arrives. So the
  // microphone also runs while it is still trying. The leak stays closed:
  // `wanted` goes false the moment httpForceViz does.
#if defined(XIAO_LINK_ENABLED)
  if (ctrlPage != PAGE_PHOTO && photoViewIsOpen()) photoViewOpen(false);      // left: it is no page any more
  senseWants(ctrlPage == PAGE_CAMERA && !agentOnScreen(), httpForceViz || ON_VIZ || SCREEN_HEARS);
#endif
  audioPoll(((httpForceViz || ON_VIZ) && vizShouldDisplay()) || SCREEN_HEARS, httpForceViz || ON_VIZ || SCREEN_HEARS);
#endif

  // Retry NTP sync periodically if not synced
  if (!ntpSynced && millis() - lastNtpSyncTime > 30000) {
    struct tm timeinfo;
    if (getLocalTime(&timeinfo, 100)) {
      if (timeinfo.tm_year > 120) {
        ntpSynced = true;
        lastNtpSyncTime = millis();
        Serial.println("NTP sync successful (retry)");
      }
    } else {
      applyTimezone();  // SNTP client might be dead - restart it
      Serial.println("NTP retry: restarted SNTP client");
    }
    lastNtpSyncTime = millis();
  }

#if defined(NIGHT_CLOCK_ENABLED)
  nightLoop();
#endif
#if defined(RTC_CHIP_ENABLED)
  rtcLoop();
  // The board's clock gave the time and the network has not confirmed it: go on asking.
  if (ntpSynced && !rtcNetworkSeen() && millis() - lastNtpSyncTime > 60000) { applyTimezone(); lastNtpSyncTime = millis(); }
#endif

  // Periodic NTP re-sync even when already synced (safety net). SNTP keeps the
  // system clock valid between refreshes, so refresh the timezone/SNTP client
  // without clearing ntpSynced - dropping it would needlessly re-anchor the
  // clocks (below) every hour and could flash "Syncing time..." for a frame.
  if (ntpSynced && millis() - lastNtpSyncTime > NTP_RESYNC_INTERVAL) {
    applyTimezone();
    lastNtpSyncTime = millis();
    Serial.println("Periodic NTP re-sync triggered");
  }

  // Re-anchor the animated clocks when NTP first becomes valid (or after a
  // reconnect resync). At boot the clocks seed displayed_hour/min with a 00:00
  // fallback; if the first sync lands inside a clock's minute-change window the
  // animation advances from 00:00 instead of jumping to the real time, leaving
  // the clock stuck near 00:00 until a reboot or clock-cycle. Resetting the
  // animation state clears the stale time override, and syncDisplayedTime()
  // forces displayed_hour/min to match reality.
  static bool prevNtpSynced = false;
  if (ntpSynced && !prevNtpSynced) {
    resetClockAnimationState();
    struct tm now_tm;
    if (getLocalTime(&now_tm, 10)) {
      syncDisplayedTime(&now_tm);
    }
  }
  prevNtpSynced = ntpSynced;
  loopMark("udp and ntp");

  // Display update with adaptive refresh rate
  int targetHz = getOptimalRefreshRate();
#if defined(FX3D_ENABLED)
  targetHz = fx3dRefreshHz(targetHz);   // 30 Hz for a 3D scene; under a 3D look, at most 30 Hz
#endif
#if defined(TRANSIT_ENABLED)
  if (transitRunning() && targetHz < 30) targetHz = 30;
#endif
  unsigned long frameInterval = 1000 / targetHz;

  if (millis() >= nextDisplayUpdate && displayAvailable && !isDisplayForcedOff()) {
    // Schedule from the previous deadline, not from "now": scheduling from now
    // adds the loop latency to every frame, so frames drift off the fixed grid
    // and the animation tick gates beat against them (visible micro-stutter).
    nextDisplayUpdate += frameInterval;
    if (millis() >= nextDisplayUpdate) {
      // Fell behind (stall or refresh-rate change) - resync to now.
      nextDisplayUpdate = millis() + frameInterval;
    }
#if defined(AGENT_ENABLED)
    luaEffectsDrawing(true);
#endif
#if defined(NSLUA_BENCH)
    nsluaBenchFrameBegin();
#endif

    // Visualizer wins over everything while forced AND fed; when the packet
    // stream dies for 10s it falls through (and auto-resumes when it's back).
    bool showViz = vizShown();

    // The DMA flip only takes effect at the end of the panel's current scan
    // (the library does not wait for the buffer to be free), so anything we
    // draw in the first ms after flipping can appear on screen. Clearing to
    // black is the worst offender - a visible dark flash on full-screen
    // content. The custom animation player overwrites every pixel of the
    // frame, so skip the redundant clear when it is what renders this tick.
    bool animFullRepaint = !showViz && ambientActive() && ambientCustomPlaying();
#if defined(LUA_EFFECTS_ENABLED)
    // An effect's blit writes all 8192 pixels; a clear first would only flash black.
    if (luaEffectOnScreen()) animFullRepaint = true;
#endif
#if defined(FX3D_ENABLED)
    if (fx3dOwnsScreen()) animFullRepaint = true;   // a 3D scene writes every pixel
#endif
    // Bright starfield details make partial scans visible. Do not clear/reuse
    // the previous front buffer until the queued flip has settled.
    if (showViz && settings.vizStyle == 5) display.waitForScanCompletion();
#if defined(NIGHT_CLOCK_ENABLED)
    const bool night = nightOnScreen();
    if (night) animFullRepaint = false;             // it draws its figures and nothing else
#else
    const bool night = false;
#endif
#if defined(TRANSIT_ENABLED)
    // Which screen this is, in one number; and may a change be played: not at night, not under an alarm, an answer, a message.
    uint32_t screenKey = (uint32_t)ctrlPage << 8 | (ctrlPage == PAGE_CLOCK ? settings.clockStyle : 0) | (uint32_t)showViz << 16 | (uint32_t)ambientActive() << 17 | (uint32_t)httpForceYachtRadar << 19;
    bool mayChange = !night;
#if defined(BOOT_SCREEN_ENABLED)
    if (bootActive()) { mayChange = false; screenKey |= 1u << 20; }
#endif
#if defined(AGENT_ENABLED)
    if (agentOnScreen() || ctrlPage == PAGE_AGENT) { mayChange = false; screenKey |= 1u << 21; }
    if (errandsRinging()) mayChange = false;
#endif
#if defined(XIAO_LINK_ENABLED)
    if (senseFlash() || ctrlPage == PAGE_CAMERA) mayChange = false;
#endif
#if defined(CARDS_ENABLED)
    if (cardsNotifyActive()) mayChange = false;
#endif
    if (night) screenKey = 1u << 31;
    if (transitBefore(screenKey, mayChange, millis() - ctrlLastEventMs < 1500)) {
      // half way between two screens: the new one need not be drawn again yet
    } else {
#endif
#if defined(BOOT_SCREEN_ENABLED)
    if (bootActive()) animFullRepaint = false;      // it draws over nothing
#endif
    if (!animFullRepaint) display.clearDisplay();

#if defined(XIAO_LINK_ENABLED)
    if (senseFlash()) {
      display.fillRect(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, DISPLAY_WHITE);   // the camera's flash, over everything
    } else
#endif
#if defined(BOOT_SCREEN_ENABLED)
#if defined(AGENT_ENABLED)
    if (agentOnScreen()) bootSkip();
#endif
    if (bootActive()) {
      bootRender();
    } else
#endif
#if defined(FX3D_ENABLED)
    if (fx3dOwnsScreen() && !night) {
      fx3dRender();
    } else
#endif
#if defined(AGENT_ENABLED)
    if ((agentOnScreen() || (ctrlPage == PAGE_AGENT && !night)) && luaEffectOnScreen()) {
      luaEffectsRender();          // over whatever page is up
    } else
#endif
#if defined(NIGHT_CLOCK_ENABLED)
    if (night) {
      nightRender();
    } else
#endif
#if defined(ITELEX_ENABLED)
    if (ctrlPage == PAGE_TELEX) {
      telexRender();
    } else
#endif
#if defined(XIAO_LINK_ENABLED)
    if (ctrlPage == PAGE_CAMERA) {
      senseRender();
    } else
    if (ctrlPage == PAGE_PHOTO) {
      photoViewRender();
    } else
#endif
#if defined(CARDS_ENABLED) && defined(CONTROL_ENCODER_ENABLED)
    // Requires the knob: a card is only ever reached by walking the pages, so
    // without an encoder there is no way to select one and nothing to render.
    // A notification still works - it takes the screen by itself.
    if (ctrlPage >= PAGE_COUNT && (ctrlPage - PAGE_COUNT) < cardsCount()) {
      cardsRender((uint8_t)(ctrlPage - PAGE_COUNT));
    } else
#endif
#if defined(WORLDCLOCK_ENABLED) && defined(CONTROL_ENCODER_ENABLED)
    if (ctrlPage == PAGE_WORLDCLOCK) {
      worldClockRender();
    } else
#endif
#if defined(LUA_EFFECTS_ENABLED)
    // The newest frame the effect task finished, blitted from its PSRAM canvas.
    if (luaEffectOnScreen()) {
      luaEffectsRender();
    } else
#endif
#if defined(RAILBOARD_ENABLED)
    // Drawn into the back buffer between the clear above and the flip below,
    // like every page: the panel never shows a half-drawn board.
    if (ctrlPage == PAGE_RAILBOARD) {
      railboardRender();
    } else
#endif
#if defined(MEDIAPLAYER_ENABLED)
    if (ctrlPage == PAGE_MEDIA) {
      mediaRender();
    } else
#endif
#if defined(MARKET_ENABLED)
    if (ctrlMarketSub(ctrlPage) >= 0) {
      marketRender((uint8_t)ctrlMarketSub(ctrlPage));
    } else
#endif
#if defined(YACHTRADAR_ENABLED)
    if (httpForceYachtRadar) {
      yachtRadarRender();
    } else
#endif
#if defined(FLIGHTBOARD_ENABLED)
    if (httpForceFlightboard) {
      flightboardRender();
    } else
#endif
    if (showViz) {
      displayVisualizer();
    } else
    if (ambientActive()) {
      // A clip, by its hours or asked for, instead of the clock.
      displayAmbient();
    } else {
      switch (settings.clockStyle) {
      case 0:
        displayClockWithMario();
        break;
      case 1:
        displayStandardClock();
        break;
      case 2:
        displayLargeClock();
        break;
      case 3:
      case 4:
        displayClockWithSpaceInvader();
        break;
      case 5:
        displayClockWithPong();
        break;
      case 6:
        displayClockWithPacman();
        break;
      case 7:
        displayClockWithSnake();
        break;
      case 8:
        displayClockWithTetris();
        break;
      case 10:
        displayClockWithAsteroids();
        break;
      case 11:
        displayClockWithDino();
        break;
      case 12:
        displayClockWithMatrixRain();
        break;
      case 16:
        displayClockWithTron();
        break;
      case 15:
        displayClockWithBomberman();
        break;
      case 14:
        displayClockWithWeather();
        break;
      default:
        displayStandardClock();
        break;
      }
    }
#if defined(TRANSIT_ENABLED)
    }
    bool pageReady = true;
#if defined(LUA_EFFECTS_ENABLED)
    if (luaEffectOnScreen()) { int16_t id; uint32_t run, clicks; luaEffectsFx(&id, &run, &clicks, &pageReady); }      // its first picture comes when it comes
#endif
    transitAfter(pageReady);
#endif

    loopMark("render");
    // The system corners - A/M and Wi-Fi, or the remote being heard - over every
    // page, under the notification and the toast (src/display/sys_corners.h).
    if (!night) sysCornersDraw();
    // Notification banner draws over whatever screen is active.
    if (notifyActive() && !night) {                 // by night nothing comes over the clock (the owner, 2026-12-26)
      drawNotifyOverlay();
    }

#if defined(CONTROL_ENCODER_ENABLED)
    // After everything else, before the flip: a toast has to sit on top of
    // whatever the page drew. Every page now, since pages announce themselves.
    if (!night) clockStyleOverlay();
    // While a click has entered a page the system corner shows an amber arrow
    // in place of A/M (src/display/sys_corners.cpp): a 3x3 mark here was lost
    // against bright page headers, the owner never saw it.
#endif
#if defined(CARDS_ENABLED)
    // Last of all, because it replaces the page rather than decorating it.
    if (cardsNotifyActive() && !night) cardsNotifyRender();
#endif

    display.display();
#if defined(AGENT_ENABLED)
    luaEffectsDrawing(false);
#endif
#if defined(NSLUA_BENCH)
    nsluaBenchFrameEnd();
#endif
    loopMark("overlays and flip");
    healthNoteFrame();

    // Right after the flip = maximum headroom before the next render tick;
    // the custom animation reads its next frame from flash here so the I/O
    // never delays a flip (delayed flips beat against the DMA scan).
    ambientCustomPrefetch();
  }
  loopMark("ambient prefetch");

  healthTick(!displayAvailable || isDisplayForcedOff());
  crashReportLoop();   // stamps the crash report once the time is synced
  // WiFi reconnection handling
  handleWiFiReconnection();
  loopMark("wifi reconnect");
}
