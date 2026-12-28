/*
 * AnimatedPixelClock - Settings Module
 *
 * Load and save settings to ESP32 Preferences (flash storage).
 */

#include "settings.h"
#include "../config/config.h"
#include "../timezones.h"
#include "../climate/climate_model.h"
#include "../presence/presence_model.h"   // the presence settings' bounds, in every build
#include <Preferences.h>


Preferences preferences;

// Default sprite-color palette (RGB565), indexed by ColorSlot (color_slots.h).
// Real definition for the header's extern. APPEND-ONLY: keep in sync with the enum.
const uint16_t SPRITE_COLOR_DEFAULTS[] = {
    /* COL_DIGITS         */ 0xFFFF,  // white
    /* COL_MARIO_HAT      */ 0xF800,  // red
    /* COL_MARIO_OVERALLS */ 0x001F,  // blue
    /* COL_MARIO_SKIN     */ 0xFDB8,  // tan
    /* COL_MARIO_SHOES    */ 0xA145,  // brown
    /* COL_PACMAN         */ 0xFFE0,  // yellow
    /* COL_PELLET         */ 0xFFE0,  // yellow
    /* COL_SNAKE          */ 0x07E0,  // green
    /* COL_INVADER        */ 0x07E0,  // green
    /* COL_LASER          */ 0xF800,  // red
    /* COL_SNAKE_FOOD     */ 0xF800,  // red
    /* COL_TET_I          */ 0x07FF,  // cyan
    /* COL_TET_O          */ 0xFFE0,  // yellow
    /* COL_TET_T          */ 0x8010,  // purple
    /* COL_TET_S          */ 0x07E0,  // green
    /* COL_TET_Z          */ 0xF800,  // red
    /* COL_TET_J          */ 0x001F,  // blue
    /* COL_TET_L          */ 0xFC00,  // orange
    /* COL_DINO           */ 0xFFFF,  // white
    /* COL_DINO_CACTUS    */ 0x07E0,  // green
    /* COL_DINO_PTERO     */ 0xFFFF,  // white
    /* COL_DINO_GROUND    */ 0xFFFF,  // white
    /* COL_DINO_CLOUD     */ 0xFFFF,  // white
    /* COL_AST_SHIP       */ 0x07FF,  // cyan
    /* COL_AST_ROCK       */ 0xA145,  // tan
    /* COL_PONG_BALL      */ 0xFFFF,  // white
    /* COL_PONG_PADDLE    */ 0x07FF,  // cyan
    /* COL_GOOMBA         */ 0xA145,  // brown
    /* COL_SPINY          */ 0xFC00,  // orange
    /* COL_KOOPA          */ 0x07E0,  // green
    /* COL_COIN           */ 0xFFE0,  // yellow
    /* COL_STAR           */ 0xFFE0,  // yellow
    /* COL_MUSHROOM       */ 0xF800,  // red
    /* COL_FIREBALL       */ 0xFC00,  // orange
    /* COL_STAT_TEXT      */ 0xFFFF,  // white
    /* COL_STAT_BAR       */ 0xFFFF,  // white
    /* COL_STAT_BAR_BG    */ 0xFFFF,  // white
    /* COL_MATRIX_RAIN    */ 0x07E8,  // matrix green (#00ff41)
    /* COL_MATRIX_HEAD    */ 0xDFFB,  // white-green head (#d8ffd8)
    /* COL_MC_MISSILE     */ 0xF800,  // red
    /* COL_MC_COUNTER     */ 0x07FF,  // cyan
    /* COL_MC_EXPLOSION   */ 0xFFE0,  // yellow
    /* COL_MC_CITY        */ 0x34DF,  // blue (#3399ff)
    /* COL_MC_GROUND      */ 0xBC40,  // ochre (#bf8800)
    /* COL_DIGITS_S0..S14 */ 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF,
                             0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF,
                             0xFFFF,  // per-style digits, white
    /* COL_WEATHER_ICON   */ 0xFFE0,  // yellow (sun / cloud body)
    /* COL_WEATHER_ACCENT */ 0x551F,  // light blue (rain / snow / effects)
    /* COL_WEATHER_TEMP   */ 0xFFFF,  // white
    /* COL_VIZ_LOW        */ 0x07E0,  // green
    /* COL_VIZ_MID        */ 0xFFE0,  // yellow
    /* COL_VIZ_PEAK       */ 0xF800,  // red
    /* COL_DIGITS_S15     */ 0xFCCC,  // warm brick
    /* COL_DIGITS_S16     */ 0x07FF,  // neon cyan
    /* COL_TRON_BLUE      */ 0x05FF,  // blue light cycle
    /* COL_TRON_ORANGE    */ 0xFC60,  // orange light cycle
    /* COL_SCOPE_GRID     */ 0x07E0,  // green
    /* COL_SCOPE_TRACE    */ 0xFFE0,  // yellow
    /* COL_SCOPE_PEAK     */ 0xF800,  // red
};
void applyScopeDefaults() {
  settings.scopeGrid = true;
  settings.scopeFill = false;
  settings.scopeFlat = false;
  settings.scopeTrail = SCOPE_TRAIL_DEFAULT;
  settings.scopeGain = SCOPE_GAIN_DEFAULT;
}

void clampAudioSettings() {
  if (settings.audioSource > 2) settings.audioSource = 0;
  if (settings.micGainDb > AUDIO_MIC_GAIN_MAX) settings.micGainDb = AUDIO_MIC_GAIN_DEFAULT;
  if (settings.micGateDb < AUDIO_MIC_GATE_MIN || settings.micGateDb > AUDIO_MIC_GATE_MAX)
    settings.micGateDb = AUDIO_MIC_GATE_DEFAULT;
  if (settings.vizBeatFx > 100) settings.vizBeatFx = 100;
}

void clampScopeSettings() {
  if (settings.scopeTrail > SCOPE_TRAIL_MAX) settings.scopeTrail = SCOPE_TRAIL_DEFAULT;
  if (settings.scopeGain < SCOPE_GAIN_MIN || settings.scopeGain > SCOPE_GAIN_MAX)
    settings.scopeGain = SCOPE_GAIN_DEFAULT;
}

// Every ColorSlot must have a default here, else it silently defaults to black.
static_assert(sizeof(SPRITE_COLOR_DEFAULTS) / sizeof(SPRITE_COLOR_DEFAULTS[0]) == COL_COUNT,
              "every ColorSlot needs a default in SPRITE_COLOR_DEFAULTS");
// digitColor() relies on the 15 per-style digit slots being contiguous, in order.
static_assert(COL_DIGITS_S14 - COL_DIGITS_S0 == 14,
              "COL_DIGITS_S0..S14 must be 15 contiguous slots in ascending order");

// Zero saved brightness would leave the panel permanently dark with no local
// control to recover it (runtime off goes through /api/display, not settings),
// so persisted brightness values are clamped to a minimum of 1.
uint8_t sanitizeBrightnessValue(uint8_t value) {
  return value == 0 ? 1 : value;
}

bool isZeroBrightnessAllowed() {
  return false;
}

void sanitizeBrightnessSettings() {
  settings.displayBrightness = sanitizeBrightnessValue(settings.displayBrightness);
  settings.dimBrightness = sanitizeBrightnessValue(settings.dimBrightness);
}


// What the owner took out on 2026-12-28 leaves the settings partition too, once: the PC's metrics, the looks of the clocks, the custom
// rotation, the screensavers, the weather's key and scale. "metricOrd" goes last: while it is there, the work is not finished.
static void forgetRemoved() {
  if (!preferences.isKey("metricOrd")) return;
  static const char *const kGone[] = {
    "metricComp", "metricPos", "metricBarPos", "barMin", "barMax", "barWidths", "barOffsets", "cycleConfig", "clockPos", "clockOffset",
    "showClock", "rowMode", "rpmKFormat", "netMBFormat", "weatherF", "weatherKey", "ambStyle", "marioBnceH", "marioBnceS", "marioSmooth", "marioWalkSpd",
    "marioEnctr", "marioEncFrq", "marioEncSpd", "pongBallSpd", "pongBncStr", "pongBncDmp", "pongPadWid", "pongHorizBnc", "pongShatter", "pacmanSpeed",
    "pacmanEatSpeed", "pacmanMouthSpd", "pacmanPellCount", "pacmanPellRand", "pacmanBounce", "spaceChar", "spacePatrol", "spaceAttack", "spaceLaser",
    "spaceExpGrv", "snakeSpeed", "snakeLen", "snakeBorder", "snakeDate", "tetFallSpd", "tetBlockSty", "tronBikeStyle", "tetIdleTmbl", "tetAnimSty",
    "tetShowDate", "tetDatePos", "tetDotSpd", "tetDotOrd", "tetBounce", "tetSmooth", "tetSmallClk", "tetSmallPos", "astShipSpd", "astRocks", "astRockSpd",
    "astDate", "astTransp", "dinoSpeed", "dinoCactus", "dinoClouds", "dinoDate", "mxSpeed", "mxDensity", "mxDate", "mxTransp", "mcSpeed", "mcFreq",
    "mcDate",
  };
  char key[10];
  for (int i = 0; i < 20; i++)
    for (const char *k : {"label", "name"}) { snprintf(key, sizeof key, "%s%d", k, i); if (preferences.isKey(key)) preferences.remove(key); }
  for (const char *k : kGone) if (preferences.isKey(k)) preferences.remove(k);
  preferences.remove("metricOrd");
  Serial.println("Settings of removed functions cleared");
}

void loadSettings() {
  // Try to open preferences namespace (create if doesn't exist)
  if (!preferences.begin("pcmonitor",
                         false)) { // Read-write mode to create if needed
    Serial.println("WARNING: Failed to open preferences, using defaults");
    // Initialize with defaults
    settings.clockStyle = 0;
    settings.gmtOffset = 60;  // GMT+1 (Central European)
    settings.daylightSaving = true;
    strcpy(settings.timezoneString, "CET-1CEST,M3.5.0/02:00,M10.5.0/03:00"); // Default: Central European
    settings.use24Hour = true;
    settings.dateFormat = 0;
    strcpy(settings.deviceName, "pixelclock");
    settings.colonBlinkMode = 1;         // Default: Blink
    settings.colonBlinkRate = 10; // Default: 1.0 Hz (10 = 1.0Hz in tenths)
    settings.refreshRateMode = 0; // Default: Auto
    settings.refreshRateHz = 10;  // Default manual rate: 10 Hz
    settings.boostAnimationRefresh =
        true;                        // Default: Enable smooth animation boost
    settings.displayBrightness = sanitizeBrightnessValue(255);
    settings.enableScheduledDimming = false;
    settings.dimStartHour = 22;
    settings.dimStartMinute = 0;
    settings.dimEndHour = 7;
    settings.dimEndMinute = 0;
    settings.dimBrightness = sanitizeBrightnessValue(50);
    settings.enableScheduledOff = false;
    settings.offStartHour = 0;
    settings.offStartMinute = 0;
    settings.offEndHour = 7;
    settings.offEndMinute = 0;
    settings.notifyEnabled = true;
    settings.notifyPosition = 0;
    settings.weatherEnabled = false;
    settings.weatherLat = 0;
    settings.weatherLon = 0;
    settings.climateEnabled = true;
    settings.climateIntervalS = climate::kIntervalDefaultS;
    settings.climateTempOffset = 0;
    settings.climateHumOffset = 0;
    settings.climateRhFollowsT = true;
    settings.climateShow = climate::kShowSplit;
    settings.climateHa = false;
    settings.fbAskHa = true;
    settings.irEnabled = true;
    settings.presenceScaleM = presence::kScaleDefaultM;
    settings.presenceMirrorX = presence::kMirrorDefault;
    settings.presenceSource = presence::kSourceLive;
    settings.ambientEnabled = false;
    settings.ambientStartHour = 20;
    settings.ambientEndHour = 23;
    settings.ambientShowClock = true;
    settings.ambientCustomFile[0] = '\0';
    settings.vizShowClock = true;
    settings.vizStyle = 0;
    applyScopeDefaults();
    settings.audioSource = 0;
    settings.micGainDb = AUDIO_MIC_GAIN_DEFAULT;
    settings.micGateDb = AUDIO_MIC_GATE_DEFAULT;
    settings.micAgc = true;
    settings.vizBeatFx = 100;
    Serial.println("Settings initialized with defaults");
    return;
  }

  // Check if this is a fresh namespace (no settings saved yet)
  if (!preferences.isKey("clockStyle")) {
    Serial.println(
        "Fresh preferences namespace detected, initializing with defaults...");
    // Write defaults to NVS
    preferences.putInt("clockStyle", 0);
    preferences.putInt("gmtOffset", 60); // GMT+1 (Central European)
    preferences.putBool("dst", true);
    preferences.putString("tz", "CET-1CEST,M3.5.0/02:00,M10.5.0/03:00"); // Default: Central European
    preferences.putBool("use24Hour", true);
    preferences.putInt("dateFormat", 0);
    preferences.putUChar("colonBlink", 1);    // Default: Blink
    preferences.putUChar("colonRate", 10);    // Default: 1.0 Hz
    preferences.putUChar("refreshMode", 0);   // Default: Auto
    preferences.putUChar("refreshHz", 10);    // Default: 10 Hz
    preferences.putBool("boostAnim", true);   // Default: Enable animation boost
    preferences.putUChar("brightness", sanitizeBrightnessValue(255));
    preferences.putBool("schedDim", false);
    preferences.putUChar("dimStart", 22);
    preferences.putUChar("dimEnd", 7);
    preferences.putUChar("dimBright", sanitizeBrightnessValue(50));

    Serial.println("Default settings written to NVS");
  }

  settings.clockStyle = normalizeClockStyle(preferences.getInt("clockStyle", 0)); // Default: Mario

  // gmtOffset migration: convert old hours to new minutes format
  int loadedOffset = preferences.getInt("gmtOffset", 60);
  if (loadedOffset >= -12 && loadedOffset <= 14 && loadedOffset != 0) {
    // Old format (hours): convert to minutes
    settings.gmtOffset = loadedOffset * 60;
    preferences.putInt("gmtOffset", settings.gmtOffset); // Save new format
  } else {
    settings.gmtOffset = loadedOffset; // Already in minutes
  }

  settings.daylightSaving = preferences.getBool("dst", true);  // Default: true

  // Timezone migration: migrate from old gmtOffset + dst to new timezoneString
  if (preferences.isKey("tz")) {
    // New format exists, load it
    String loadedTz = preferences.getString("tz", "");
    if (loadedTz.length() > 0) {
      strncpy(settings.timezoneString, loadedTz.c_str(), 63);
      settings.timezoneString[63] = '\0';
      settings.timezoneIndex = preferences.getUChar("tzIdx", 255);

      // Auto-heal: if the user picked a region from the dropdown (a valid
      // index was stored), re-derive the POSIX string from the current
      // database. This lets corrected DST/offset rules (e.g. Turkey now
      // UTC+3) take effect after a firmware update without the user having
      // to re-select. Migrated or imported configs use index 255 and keep
      // their stored string untouched.
      if (settings.timezoneIndex < 255) {
        size_t tzCount = 0;
        const TimezoneRegion* regions = getSupportedTimezones(&tzCount);
        if (settings.timezoneIndex < tzCount) {
          strncpy(settings.timezoneString, regions[settings.timezoneIndex].posixString, 63);
          settings.timezoneString[63] = '\0';
          settings.gmtOffset = regions[settings.timezoneIndex].gmtOffsetMinutes;
        }
      }

      Serial.printf("Loaded timezone string: %s (index: %d)\n", settings.timezoneString, settings.timezoneIndex);
    } else {
      // Key exists but empty, set default
      strcpy(settings.timezoneString, "CET-1CEST,M3.5.0/02:00,M10.5.0/03:00");
    }
  } else {
    // Old format: migrate to default timezone based on gmtOffset
    const char* defaultTz = getDefaultTimezoneForOffset(settings.gmtOffset);
    if (defaultTz != nullptr) {
      strncpy(settings.timezoneString, defaultTz, 63);
      settings.timezoneString[63] = '\0';
      // Save new format
      preferences.putString("tz", settings.timezoneString);
      Serial.printf("Migrated gmtOffset %d + DST %d to timezone: %s\n",
                    settings.gmtOffset, settings.daylightSaving, settings.timezoneString);
    } else {
      // No automatic mapping available, default to UTC
      strcpy(settings.timezoneString, "UTC0");
      Serial.printf("Warning: No automatic timezone for gmtOffset %d, defaulting to UTC\n",
                    settings.gmtOffset);
    }
  }

  settings.use24Hour = preferences.getBool("use24Hour", true); // Default: 24h
  settings.dateFormat =
      preferences.getInt("dateFormat", 0); // Default: DD/MM/YYYY
  settings.colonBlinkMode =
      preferences.getUChar("colonBlink", 1); // Default: Blink
  settings.colonBlinkRate =
      preferences.getUChar("colonRate", 10); // Default: 1.0 Hz
  settings.refreshRateMode =
      preferences.getUChar("refreshMode", 0); // Default: Auto
  settings.refreshRateHz =
      preferences.getUChar("refreshHz", 10); // Default: 10 Hz
  settings.boostAnimationRefresh =
      preferences.getBool("boostAnim", true); // Default: Enable
  settings.displayBrightness =
      preferences.getUChar("brightness", 255); // Default: 255 (max)
  settings.enableScheduledDimming =
      preferences.getBool("schedDim", false); // Default: Disabled
  settings.dimStartHour =
      preferences.getUChar("dimStart", 22); // Default: 10 PM
  settings.dimStartMinute =
      preferences.getUChar("dimStartMin", 0);
  settings.dimEndHour =
      preferences.getUChar("dimEnd", 7); // Default: 7 AM
  settings.dimEndMinute =
      preferences.getUChar("dimEndMin", 0);
  settings.dimBrightness =
      preferences.getUChar("dimBright", 50); // Default: ~20% (50/255)
  settings.enableScheduledOff =
      preferences.getBool("schedOff", false); // Default: Disabled
  settings.offStartHour =
      preferences.getUChar("offStart", 0); // Default: midnight
  settings.offStartMinute =
      preferences.getUChar("offStartMin", 0);
  settings.offEndHour =
      preferences.getUChar("offEnd", 7); // Default: 7 AM
  settings.offEndMinute =
      preferences.getUChar("offEndMin", 0);
  settings.notifyEnabled =
      preferences.getBool("notifyEn", true); // Default: Enabled
  settings.notifyPosition =
      preferences.getUChar("notifyPos", 0); // Default: Bottom
  settings.weatherEnabled =
      preferences.getBool("weatherEn", false); // Default: Disabled
  settings.weatherLat = preferences.getFloat("weatherLat", 0);
  settings.weatherLon = preferences.getFloat("weatherLon", 0);
  settings.climateEnabled = preferences.getBool("climEn", true);
  settings.climateIntervalS =
      climate::clampInterval(preferences.getUShort("climIvl", climate::kIntervalDefaultS));
  settings.climateTempOffset = climate::clampOffset(preferences.getShort("climTOff", 0));
  settings.climateHumOffset = climate::clampOffset(preferences.getShort("climHOff", 0));
  settings.climateRhFollowsT = preferences.getBool("climRhT", true);
  settings.climateShow = climate::clampShow(preferences.getUChar("climShow", climate::kShowSplit));
  settings.climateHa = preferences.getBool("climHa", false); // Default: no entities until asked
  settings.fbAskHa = preferences.getBool("fbAskHa", true);   // Default: ask, as before 2.7.13
  settings.irEnabled = preferences.getBool("irEn", true);
  settings.presenceScaleM =
      presence::clampScaleM(preferences.getUChar("presScale", presence::kScaleDefaultM));
  settings.presenceMirrorX = preferences.getBool("presMir", presence::kMirrorDefault);
  settings.presenceSource =
      presence::clampSource(preferences.getUChar("presSrc", presence::kSourceLive));
  settings.ambientEnabled =
      preferences.getBool("ambEn", false); // Default: Disabled
  settings.ambientStartHour =
      preferences.getUChar("ambStart", 20); // Default: 8 PM
  settings.ambientEndHour =
      preferences.getUChar("ambEnd", 23); // Default: 11 PM
  settings.ambientShowClock =
      preferences.getBool("ambClock", true); // Default: Show time
  String loadedAnimFile = preferences.getString("ambCustom", "");
  strncpy(settings.ambientCustomFile, loadedAnimFile.c_str(), 27);
  settings.ambientCustomFile[27] = '\0';
  settings.vizShowClock =
      preferences.getBool("vizClock", true); // Default: Show time
  settings.vizStyle = normalizeVizStyle(preferences.getUChar("vizStyle", 0));
  settings.scopeGrid = preferences.getBool("scopeGrid", true);
  settings.scopeFill = preferences.getBool("scopeFill", false);
  settings.scopeFlat = preferences.getBool("scopeFlat", false);
  settings.scopeTrail = preferences.getUChar("scopeTrail", SCOPE_TRAIL_DEFAULT);
  settings.scopeGain = preferences.getUChar("scopeGain", SCOPE_GAIN_DEFAULT);
  clampScopeSettings();
  settings.audioSource = preferences.getUChar("audioSrc", 0);
  settings.micGainDb = preferences.getUChar("micGainDb", AUDIO_MIC_GAIN_DEFAULT);
  settings.micGateDb = preferences.getChar("micGateDb", AUDIO_MIC_GATE_DEFAULT);
  settings.micAgc = preferences.getBool("micAgc", true);
  settings.vizBeatFx = preferences.getUChar("vizBeatFx", 100);
  clampAudioSettings();

  bool brightnessSettingsSanitized = false;
  uint8_t sanitizedDisplayBrightness =
      sanitizeBrightnessValue(settings.displayBrightness);
  if (sanitizedDisplayBrightness != settings.displayBrightness) {
    settings.displayBrightness = sanitizedDisplayBrightness;
    brightnessSettingsSanitized = true;
  }

  uint8_t sanitizedDimBrightness = sanitizeBrightnessValue(settings.dimBrightness);
  if (sanitizedDimBrightness != settings.dimBrightness) {
    settings.dimBrightness = sanitizedDimBrightness;
    brightnessSettingsSanitized = true;
  }

  // Load network configuration
  String loadedDeviceName = preferences.getString("deviceName", "pixelclock");
  strncpy(settings.deviceName, loadedDeviceName.c_str(), 31);
  settings.deviceName[31] = '\0';
  settings.showIPAtBoot =
      preferences.getBool("showIPBoot", true); // Default: Show IP at startup
  settings.useStaticIP =
      preferences.getBool("useStaticIP", false); // Default: DHCP
  String loadedIP = preferences.getString("staticIP", "192.168.1.100");
  String loadedGW = preferences.getString("gateway", "192.168.1.1");
  String loadedSN = preferences.getString("subnet", "255.255.255.0");
  String loadedDNS1 = preferences.getString("dns1", "8.8.8.8");
  String loadedDNS2 = preferences.getString("dns2", "8.8.4.4");

  strncpy(settings.staticIP, loadedIP.c_str(), 15);
  settings.staticIP[15] = '\0';
  strncpy(settings.gateway, loadedGW.c_str(), 15);
  settings.gateway[15] = '\0';
  strncpy(settings.subnet, loadedSN.c_str(), 15);
  settings.subnet[15] = '\0';
  strncpy(settings.dns1, loadedDNS1.c_str(), 15);
  settings.dns1[15] = '\0';
  strncpy(settings.dns2, loadedDNS2.c_str(), 15);
  settings.dns2[15] = '\0';

  String loadedNtp1 = preferences.getString("ntpServer1", NTP_SERVER_PRIMARY);
  String loadedNtp2 = preferences.getString("ntpServer2", NTP_SERVER_SECONDARY);
  strncpy(settings.ntpServer1, loadedNtp1.c_str(), 63);
  settings.ntpServer1[63] = 0;
  strncpy(settings.ntpServer2, loadedNtp2.c_str(), 63);
  settings.ntpServer2[63] = 0;

  // Sprite colors: fill from defaults, then overlay any stored slots. Length-based
  // + append-only -> a firmware with MORE slots keeps the user's existing colors
  // and gets defaults for the new ones (no garbage from a shorter stored blob).
  for (int i = 0; i < COL_COUNT; i++) {
    settings.spriteColors[i] = SPRITE_COLOR_DEFAULTS[i];
  }
  // getBytes copies min(stored, requested) bytes, leaving extra slots at default.
  size_t storedColorBytes = preferences.getBytesLength("spriteCols");
  preferences.getBytes("spriteCols", settings.spriteColors,
                       COL_COUNT * sizeof(uint16_t));
  // Upgrade path: blobs saved before per-style digit colors existed end before the
  // COL_DIGITS_S* slots. Seed each style's digit color from the old single global
  // COL_DIGITS so existing devices keep whatever digit color the user had.
  if (storedColorBytes <= COL_DIGITS_S0 * sizeof(uint16_t)) {
    for (int s = COL_DIGITS_S0; s <= COL_DIGITS_S13; s++) {
      settings.spriteColors[s] = settings.spriteColors[COL_DIGITS];
    }
  }

  forgetRemoved();
  preferences.end();

  if (brightnessSettingsSanitized) {
    saveSettings();
    Serial.println("Brightness settings sanitized for this hardware build");
  }

  Serial.println("Settings loaded");
}

// A style change used to call saveSettings(), which writes 129 keys. The style
// is one key, so one key is written: 0-3 ms on the panel (2026-09-14). That was
// not the stall it was suspected of: loopMaxMs still read 724 ms after a style
// change with this in place, so that stall comes from somewhere else.
void saveClockStyle() {
  preferences.begin("pcmonitor", false);
  preferences.putInt("clockStyle", settings.clockStyle);
  preferences.end();
}

// The brightness alone, the same one key saveSettings() writes: for the remote's
// brightness buttons, which change nothing else (src/ir/ir_actions.cpp).
static int16_t s_brightSaveResult = -1;   // -1 never; 0 failed; else the value written + 1

bool saveBrightnessSetting() {
  const bool open = preferences.begin("pcmonitor", false);
  const bool ok = open && preferences.putUChar("brightness", settings.displayBrightness) == 1;
  if (open) preferences.end();
  s_brightSaveResult = ok ? (int16_t)settings.displayBrightness + 1 : 0;
  Serial.printf("[settings] brightness %u %s\n", settings.displayBrightness,
                ok ? "saved" : (open ? "NOT saved: write failed" : "NOT saved: namespace busy"));
  return ok;
}

// What NVS holds for the brightness now, read straight from it, and the last
// save's outcome: for /api/info, so "it did not stick" is a reading.
int16_t savedBrightnessNvs() {
  Preferences p;
  if (!p.begin("pcmonitor", true)) return -1;
  const int16_t v = p.isKey("brightness") ? p.getUChar("brightness", 0) : -2;
  p.end();
  return v;
}
int16_t lastBrightnessSave() { return s_brightSaveResult; }

void saveSettings() {
  const unsigned long savedFromMs = millis();
  sanitizeBrightnessSettings();
  preferences.begin("pcmonitor", false); // Read-write
  preferences.putInt("clockStyle", settings.clockStyle);
  preferences.putInt("gmtOffset", settings.gmtOffset); // Keep for backward compatibility
  preferences.putBool("dst", settings.daylightSaving);  // Keep for backward compatibility
  preferences.putString("tz", settings.timezoneString); // New timezone string
  preferences.putUChar("tzIdx", settings.timezoneIndex); // Timezone region index
  preferences.putBool("use24Hour", settings.use24Hour);
  preferences.putInt("dateFormat", settings.dateFormat);
  preferences.putUChar("colonBlink", settings.colonBlinkMode);
  preferences.putUChar("colonRate", settings.colonBlinkRate);
  preferences.putUChar("refreshMode", settings.refreshRateMode);
  preferences.putUChar("refreshHz", settings.refreshRateHz);
  preferences.putBool("boostAnim", settings.boostAnimationRefresh);
  preferences.putUChar("brightness", settings.displayBrightness);
  preferences.putBool("schedDim", settings.enableScheduledDimming);
  preferences.putUChar("dimStart", settings.dimStartHour);
  preferences.putUChar("dimStartMin", settings.dimStartMinute);
  preferences.putUChar("dimEnd", settings.dimEndHour);
  preferences.putUChar("dimEndMin", settings.dimEndMinute);
  preferences.putUChar("dimBright", settings.dimBrightness);
  preferences.putBool("schedOff", settings.enableScheduledOff);
  preferences.putUChar("offStart", settings.offStartHour);
  preferences.putUChar("offStartMin", settings.offStartMinute);
  preferences.putUChar("offEnd", settings.offEndHour);
  preferences.putUChar("offEndMin", settings.offEndMinute);
  preferences.putBool("notifyEn", settings.notifyEnabled);
  preferences.putUChar("notifyPos", settings.notifyPosition);
  preferences.putBool("weatherEn", settings.weatherEnabled);
  preferences.putFloat("weatherLat", settings.weatherLat);
  preferences.putFloat("weatherLon", settings.weatherLon);
  preferences.putBool("climEn", settings.climateEnabled);
  preferences.putUShort("climIvl", settings.climateIntervalS);
  preferences.putShort("climTOff", settings.climateTempOffset);
  preferences.putShort("climHOff", settings.climateHumOffset);
  preferences.putBool("climRhT", settings.climateRhFollowsT);
  preferences.putUChar("climShow", settings.climateShow);
  preferences.putBool("climHa", settings.climateHa);
  preferences.putBool("fbAskHa", settings.fbAskHa);
  preferences.putBool("irEn", settings.irEnabled);
  preferences.putUChar("presScale", settings.presenceScaleM);
  preferences.putBool("presMir", settings.presenceMirrorX);
  preferences.putUChar("presSrc", settings.presenceSource);
  preferences.putBool("ambEn", settings.ambientEnabled);
  preferences.putUChar("ambStart", settings.ambientStartHour);
  preferences.putUChar("ambEnd", settings.ambientEndHour);
  preferences.putBool("ambClock", settings.ambientShowClock);
  preferences.putString("ambCustom", settings.ambientCustomFile);
  preferences.putBool("vizClock", settings.vizShowClock);
  preferences.putUChar("vizStyle", settings.vizStyle);
  preferences.putBool("scopeGrid", settings.scopeGrid);
  preferences.putBool("scopeFill", settings.scopeFill);
  preferences.putBool("scopeFlat", settings.scopeFlat);
  preferences.putUChar("scopeTrail", settings.scopeTrail);
  preferences.putUChar("scopeGain", settings.scopeGain);
  preferences.putUChar("audioSrc", settings.audioSource);
  preferences.putUChar("micGainDb", settings.micGainDb);
  preferences.putChar("micGateDb", settings.micGateDb);
  preferences.putBool("micAgc", settings.micAgc);
  preferences.putUChar("vizBeatFx", settings.vizBeatFx);

  // Save network configuration
  preferences.putString("deviceName", settings.deviceName);
  preferences.putBool("showIPBoot", settings.showIPAtBoot);
  preferences.putBool("useStaticIP", settings.useStaticIP);
  preferences.putString("staticIP", settings.staticIP);
  preferences.putString("gateway", settings.gateway);
  preferences.putString("subnet", settings.subnet);
  preferences.putString("dns1", settings.dns1);
  preferences.putString("dns2", settings.dns2);
  preferences.putString("ntpServer1", settings.ntpServer1);
  preferences.putString("ntpServer2", settings.ntpServer2);

  // Save user-editable sprite colors (RGB565 array, indexed by ColorSlot)
  preferences.putBytes("spriteCols", settings.spriteColors,
                       COL_COUNT * sizeof(uint16_t));

  preferences.end();

  Serial.printf("Settings saved (v2.0) in %lu ms\n", millis() - savedFromMs);
}
