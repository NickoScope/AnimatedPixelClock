// The config portal's page, style, script and icon, as the source that
// tools/web_assets_gen.py gzips into web_assets.h. Nothing here is compiled.
// Redesigned "paper docs" config portal (master-detail layout).
//
// Four blobs:
//   PAGE_HTML   - served from /; no version in its URL, so not cached for a year.
//   PORTAL_CSS  - styles, served from /portal.css (versioned, long cache).
//   PORTAL_JS   - interactions, served from /portal.js (versioned, long cache).
//   FAVICON_SVG - brand mark, served from /favicon.svg and /favicon.ico.
//
// The page is static and the same for every build. PORTAL_JS fills it from
// /api/portal (handlePortalValues in web.cpp) and keeps Save disabled until it
// has, so a control added to the settings form needs its value there too; the
// generator refuses one that /api/portal does not fill. The generator resolves
// three markers, the panel none: %PANEL_NAV% and %PANEL_PAGES% (web_panel_page.h)
// and ?v=%ASSETVER% (a hash of the file the URL names). Any other %TOKEN% is
// refused.
#pragma once
#include <Arduino.h>

// ============================================================================
//  FAVICON_SVG - the topbar brand mark (.brand-mark) as a standalone icon.
// ============================================================================
static const char FAVICON_SVG[] PROGMEM =
    R"ICO(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 28 28"><rect width="28" height="28" rx="7" fill="#1f8a5b"/><g fill="#fff"><rect x="7.5" y="7.5" width="5.5" height="5.5"/><rect x="15" y="15" width="5.5" height="5.5"/><rect x="15" y="7.5" width="5.5" height="5.5" opacity=".55"/><rect x="7.5" y="15" width="5.5" height="5.5" opacity=".55"/></g></svg>)ICO";


// ============================================================================
//  PAGE_HTML - the page. PORTAL_JS fills it in from /api/portal.
// ============================================================================
static const char PAGE_HTML[] PROGMEM = R"PAGE(<!doctype html>
<html lang="en" data-accent="green" data-mode="light">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>AnimatedPixelClock - Config Portal</title>
<meta name="theme-color" content="#f4f0e7">
<script>(function(){try{var a=localStorage.getItem('soled_accent');if(a)document.documentElement.setAttribute('data-accent',a);var m=localStorage.getItem('soled_mode');if(m){document.documentElement.setAttribute('data-mode',m);var mt=document.querySelector('meta[name=theme-color]');if(mt)mt.setAttribute('content',m==='dark'?'#161512':'#f4f0e7');}}catch(e){}})();</script>
<link rel="icon" href="/favicon.svg" type="image/svg+xml">
<link rel="stylesheet" href="/portal.css?v=%ASSETVER%">
<script src="/lang.js"></script>
</head>
<body>
<div class="app">

<header class="topbar">
  <button type="button" class="hamburger" id="navToggle" aria-label="Toggle navigation" aria-expanded="false"><span></span></button>
  <div class="tb-brand">
    <span class="brand-mark" aria-hidden="true"></span>
    <span class="tb-name">PixelClock</span>
    <span class="tb-ver" id="tbVer"></span>
    <button type="button" class="tb-ver tb-upd" id="tbUpd" hidden title="A newer firmware is out - open Maintenance">update</button>
  </div>
  <span class="tb-sep" aria-hidden="true"></span>
  <span class="tb-crumb" id="crumb">Clock</span>
  <div class="tb-right">
    <div class="acc-pick" role="group" aria-label="Accent colour">
      <span class="lab">Accent</span>
      <button type="button" class="acc-sw on" data-acc="green" title="Green" aria-label="Green accent"><i></i></button>
      <button type="button" class="acc-sw" data-acc="amber" title="Amber" aria-label="Amber accent"><i></i></button>
    </div>
    <div class="mode-toggle" role="group" aria-label="Colour mode">
      <button type="button" data-mode="light" class="on"><span class="ic"></span>Light</button>
      <button type="button" data-mode="dark"><span class="ic"></span>Dark</button>
    </div>
  </div>
</header>

<div class="workspace">

  <div class="nav-scrim" id="navScrim" aria-hidden="true"></div>
  <aside class="sidebar">
    <nav aria-label="Sections">
      %PANEL_NAV%
      <div class="nav-group">
        <div class="nav-label">Configuration</div>
        <button type="button" class="nav-item active" data-nav="clock">Clock</button>
        <button type="button" class="nav-item" data-nav="display">Display</button>
        <button type="button" class="nav-item" data-nav="viz">Audio visualizer<span class="nv-tag">Audio</span></button>
      </div>
      <div class="nav-group">
        <div class="nav-label">Network</div>
        <button type="button" class="nav-item" data-nav="network">Network</button>
        <button type="button" class="nav-item" data-nav="timezone">Timezone</button>
      </div>
      <div class="nav-group">
        <div class="nav-label">System</div>
        <button type="button" class="nav-item" data-nav="firmware">Maintenance<span class="nv-tag tb-upd" id="navUpd" hidden>new</span></button>
      </div>
    </nav>

    <div class="sidebar-spacer"></div>

    <div class="status-block">
      <div class="rail-label">Device status</div>
      <details id="deviceDiagnostics" style="margin:12px 0">
        <summary>Diagnostics</summary>
        <pre id="diagnosticsText" style="white-space:pre-wrap;font-size:11px">Loading...</pre>
        <a href="/api/diagnostics" download="pixelclock-diagnostics.json">Download diagnostics</a>
      </details>
      <details id="deviceLog" style="margin:12px 0">
        <summary>Log over the network</summary>
        <label class="check-row standalone" style="margin:8px 0">
          <input type="checkbox" id="logOn"><span class="check-box"></span>
          <span class="check-text"><strong>Keep a log</strong>
            <span class="ct-hint">Off by default and costs nothing while it is off. On, the panel keeps its last 32 KB of log lines in PSRAM - never in the internal memory it runs short of - and this page reads them without a cable. The switch survives a reboot, so an intermittent fault can be caught across the restart it causes.</span></span>
        </label>
        <div style="display:flex;gap:8px;margin:8px 0">
          <button type="button" class="btn" id="logFollow">Follow</button>
          <button type="button" class="btn" id="logClear">Clear</button>
        </div>
        <pre id="logText" style="white-space:pre-wrap;font-size:11px;max-height:320px;overflow:auto">Log is off.</pre>
        <div class="field-hint" id="logMeta"></div>
      </details>
      <div class="status-readout" id="statusReadout">
        <div class="sr-head">
          <span class="sr-led online" id="srLed"></span>
          <span class="sr-title" id="srTitle">connecting...</span>
        </div>
        <dl class="sr-rows">
          <div class="sr-row"><dt>ip</dt><dd id="srIp">--</dd></div>
          <div class="sr-row"><dt>host</dt><dd><span id="srHost"></span>.local</dd></div>
          <div class="sr-row"><dt>uptime</dt><dd id="srUptime">--</dd></div>
          <div class="sr-row"><dt>rssi</dt><dd id="srRssi">--</dd></div>
        </dl>
      </div>
    </div>

    <div class="about">
      <span class="line">NickoScope-Matrix &middot; <b id="aboutVer"></b></span>
      <a href="https://github.com/NickoScope/AnimatedPixelClock" target="_blank" rel="noopener"><span class="gh" aria-hidden="true"></span>github.com/NickoScope</a>
      <span class="line">based on AnimatedPixelClock <a href="https://github.com/Keralots/AnimatedPixelClock" target="_blank" rel="noopener">github.com/Keralots</a></span>
    </div>
  </aside>

  <main class="content">
    <div class="content-inner">
      <form id="cfgForm" class="cfg-wait" action="/save" method="POST">

        <!-- CLOCK -->
        <section class="page active" data-page="clock">
          <div class="page-header">
            <h1 class="page-h1">Clock</h1>
            <p class="page-lede">Pick the clock, and how the time and date are formatted.</p>
          </div>

          <div class="card">
            <h2 class="card-title">Clock face</h2>
            <div class="field">
              <label class="field-label" for="clockStyle">Clock style</label>
              <div class="select-wrap">
                <select name="clockStyle" id="clockStyle">
                  <option value="0">Mario Animation</option>
                  <option value="1">Standard Clock</option>
                  <option value="2">Large Clock</option>
                  <option value="3">Space Invaders</option>
                  <option value="5">Arkanoid</option>
                  <option value="6">Pac-Man Clock</option>
                  <option value="7">Snake</option>
                  <option value="8">Tetris</option>
                  <option value="10">Asteroids</option>
                  <option value="11">Dino Runner</option>
                  <option value="12">Matrix Rain</option>
                  <option value="14">Weather Clock</option>
                  <option value="15">Bomberman</option>
                  <option value="16">TRON</option>
                </select>
              </div>
            </div>

            <!-- Weather Clock (style 14) -->
            <div class="subcard" id="weatherSettings" style="display:none">
              <label class="check-row standalone">
                <input type="checkbox" name="weatherEnabled" id="weatherEnabled">
                <span class="check-box" aria-hidden="true"></span>
                <span class="check-text"><strong>Enable weather updates</strong><span class="ct-hint">Fetches conditions from Open-Meteo every 10 minutes (needs internet).</span></span>
              </label>
              <div class="field" style="margin:16px 0 0">
                <label class="field-label" for="weatherCity">Find your location</label>
                <div style="display:flex;gap:8px;align-items:center">
                  <input type="text" id="weatherCity" placeholder="City name..." style="flex:1">
                  <button type="button" class="btn" id="weatherGeoBtn">Search</button>
                </div>
                <p class="field-hint" id="weatherGeoStatus">Search fills the coordinates below (lookup runs in your browser).</p>
              </div>
              <div class="grid-2" style="margin-top:12px">
                <div class="field" style="margin-bottom:0">
                  <label class="field-label" for="weatherLat">Latitude</label>
                  <input type="number" name="weatherLat" id="weatherLat" step="0.0001" min="-90" max="90">
                </div>
                <div class="field" style="margin-bottom:0">
                  <label class="field-label" for="weatherLon">Longitude</label>
                  <input type="number" name="weatherLon" id="weatherLon" step="0.0001" min="-180" max="180">
                </div>
              </div>
            </div>
          </div>

          <div class="card">
            <h2 class="card-title">Time &amp; date</h2>
            <div class="grid-2">
              <div class="field" style="margin-bottom:0">
                <label class="field-label" for="use24Hour">Time format</label>
                <div class="select-wrap">
                  <select name="use24Hour" id="use24Hour">
                    <option value="1">24-hour &middot; 14:30</option>
                    <option value="0">12-hour &middot; 2:30 PM</option>
                  </select>
                </div>
              </div>
              <div class="field" style="margin-bottom:0">
                <label class="field-label" for="dateFormat">Date format</label>
                <div class="select-wrap">
                  <select name="dateFormat" id="dateFormat">
                    <option value="0">DD/MM/YYYY</option>
                    <option value="1">MM/DD/YYYY</option>
                    <option value="2">YYYY-MM-DD</option>
                    <option value="3">DD.MM.YYYY</option>
                  </select>
                </div>
              </div>
            </div>
          </div>
          <div class="card" data-need="climate">
            <h2 class="card-title">Indoor sensor <span class="tag" id="climateTag">--</span></h2>
            <label class="check-row standalone">
              <input type="checkbox" name="climateEnabled" id="climateEnabled">
              <span class="check-box" aria-hidden="true"></span>
              <span class="check-text"><strong>Read the board's temperature and humidity sensor</strong><span class="ct-hint">The SHTC3 on the controller. It shares the board with the ESP32 and reads warmer than the room: after half an hour of normal use, compare it with a thermometer nearby and set the offset.</span></span>
            </label>
            <p class="field-hint" id="climateNow">--</p>
            <div class="grid-2" style="margin-top:12px">
              <div class="field" style="margin-bottom:0">
                <label class="field-label" for="climateTempOffset">Temperature offset, &deg;C</label>
                <input type="number" name="climateTempOffset" id="climateTempOffset" step="0.1" min="-20" max="20">
              </div>
              <div class="field" style="margin-bottom:0">
                <label class="field-label" for="climateHumOffset">Humidity offset, %RH</label>
                <input type="number" name="climateHumOffset" id="climateHumOffset" step="0.1" min="-20" max="20">
              </div>
            </div>
            <label class="check-row standalone" style="margin-top:16px">
              <input type="checkbox" name="climateRhFollowsT" id="climateRhFollowsT">
              <span class="check-box" aria-hidden="true"></span>
              <span class="check-text"><strong>Correct the humidity with the temperature</strong><span class="ct-hint">Warm air holds the same water at a lower relative humidity, so the humidity is recomputed at the corrected temperature before its own offset is added.</span></span>
            </label>
            <div class="grid-2" style="margin-top:16px">
              <div class="field" style="margin-bottom:0">
                <label class="field-label" for="climateIntervalS">Read every, seconds</label>
                <input type="number" name="climateIntervalS" id="climateIntervalS" step="1" min="5" max="300">
              </div>
              <div class="field" style="margin-bottom:0">
                <label class="field-label" for="climateShow">On the weather screen</label>
                <div class="select-wrap">
                  <select name="climateShow" id="climateShow">
                    <option value="0">Off</option>
                    <option value="1">Outside | inside</option>
                  </select>
                </div>
              </div>
            </div>
            <p class="field-hint">The weather screen puts the indoor reading in a column beside the outside temperature while the sensor answers, dashes when its reading goes stale, and its usual layout when there is no sensor. Degrees follow the weather's unit; the offsets are in &deg;C.</p>
            <label class="check-row standalone" style="margin-top:16px" data-need="climateha">
              <input type="checkbox" name="climateHa" id="climateHa">
              <span class="check-box" aria-hidden="true"></span>
              <span class="check-text"><strong>Publish to Home Assistant</strong><span class="ct-hint">Indoor temperature and humidity as two MQTT sensors that Home Assistant finds by discovery. Switching it off removes them.</span></span>
            </label>
          </div>
          <div class="card" data-need="presence">
            <h2 class="card-title">Presence radar <span class="tag" id="presenceTag">--</span></h2>
            <p class="field-hint" id="presenceNow">--</p>
            <div class="grid-2" style="margin-top:12px">
              <div class="field" style="margin-bottom:0">
                <label class="field-label" for="presenceScaleM">How far the fan reaches</label>
                <div class="select-wrap">
                  <select name="presenceScaleM" id="presenceScaleM">
                    <option value="2">2 metres</option>
                    <option value="4">4 metres</option>
                    <option value="6">6 metres</option>
                  </select>
                </div>
              </div>
              <div class="field" style="margin-bottom:0">
                <label class="field-label" for="presenceSource">What the Room radar page draws</label>
                <div class="select-wrap">
                  <select name="presenceSource" id="presenceSource">
                    <option value="1">The room, from the sensor</option>
                    <option value="0">The scripted demo</option>
                  </select>
                </div>
              </div>
            </div>
            <p class="field-hint">The radar reports three targets at a time and the page draws them on a fan 60 px deep. 4 metres suits a living room; at 6 the people sit in the bottom third of it. Beware 2: anyone further than that is dropped, so a person standing 2.1 m away shows as an empty room. Changing this redraws the page from scratch.</p>
            <label class="check-row standalone" style="margin-top:16px">
              <input type="checkbox" name="presenceMirrorX" id="presenceMirrorX">
              <span class="check-box" aria-hidden="true"></span>
              <span class="check-text"><strong>Mirror left and right</strong><span class="ct-hint">Which way the sensor counts +X is not known until somebody walks in one side of the room and is watched on the panel. If they come up on the wrong side, turn this on.</span></span>
            </label>
          </div>
          <div class="card" data-need="ir">
            <h2 class="card-title">Remote <span class="tag" id="irTag">--</span></h2>
            <p class="field-hint" id="irNow">--</p>
            <input type="hidden" name="irCard" value="1">
            <label class="check-row standalone" style="margin-top:16px">
              <input type="checkbox" name="irEnabled" id="irEnabled">
              <span class="check-box" aria-hidden="true"></span>
              <span class="check-text"><strong>Listen to the remote</strong><span class="ct-hint">The keys of the remote, each doing what you choose below; the knob keeps working alongside. Turn this off and the receiver is switched off with it.</span></span>
            </label>
            <p class="field-hint" style="margin-top:16px">Fifteen keys, named as the remote draws them, and OK held for a second. For each key: <strong>Learn</strong>, then press that button on the remote within 15 seconds; choose what it does; <strong>Test</strong> runs it exactly as the remote would. Codes and choices are kept on the panel and survive a reflash, so a new remote is taught rather than flashed. The knob keeps working alongside.</p>
            <div id="irTable" class="ir-table" style="margin-top:8px"></div>
            <div class="row" style="margin-top:12px;display:flex;gap:8px;flex-wrap:wrap">
              <button type="button" class="btn" id="irCancelBtn">Stop learning</button>
              <button type="button" class="btn btn-danger" id="irForgetBtn">Forget all codes</button>
            </div>
          </div>
          <div class="card" id="tapCard">
            <h2 class="card-title">Knocks <span class="tag" id="tapTag">--</span></h2>
            <p class="field-hint" id="tapNow">--</p>
            <div class="row" style="margin-top:12px;display:flex;gap:8px;flex-wrap:wrap;align-items:center">
              <button type="button" class="btn" id="tapOnBtn">--</button>
              <label for="tapSens" style="font-size:13px">Sensitivity</label>
              <select id="tapSens"><option value="1">1, a hard knock</option><option value="2">2</option><option value="3">3</option><option value="4">4</option><option value="5">5, a light one</option></select>
              <button type="button" class="btn" id="tapCancelBtn">Stop teaching</button>
              <button type="button" class="btn btn-danger" id="tapForgetBtn">Forget all rhythms</button>
            </div>
            <p class="field-hint" style="margin-top:16px">Six commands given by knocking on the case. For each: <strong>Teach</strong>, then knock its rhythm three times, with a pause of two seconds between; choose what it does; <strong>Test</strong> runs it. A rhythm is how many knocks, up to eight, and the pauses between them: two quick ones and two slow ones are two commands. The panel takes its own music out of what the sensor feels.</p>
            <div id="tapTable" style="margin-top:8px"></div>
            <p class="field-hint" style="margin-top:16px"><strong>What the sensor feels now</strong></p>
            <div id="tapLive" style="font-family:var(--mono);font-size:12px;line-height:1.7">--</div>
          </div>
          <div id="colorsClock"></div>
        </section>

        <!-- DISPLAY -->
        <section class="page" data-page="display">
          <div class="page-header">
            <h1 class="page-h1">Display</h1>
            <p class="page-lede">Tune brightness, the clock colon, refresh behaviour and scheduled night dimming.</p>
          </div>

          <div class="card">
            <h2 class="card-title">Clock colon</h2>
            <div class="grid-2">
              <div class="field" style="margin-bottom:0">
                <label class="field-label" for="colonBlinkMode">Clock colon</label>
                <div class="select-wrap">
                  <select name="colonBlinkMode" id="colonBlinkMode">
                    <option value="0">Solid</option>
                    <option value="1">Blinking</option>
                    <option value="2">Off</option>
                  </select>
                </div>
              </div>
              <div class="field" style="margin-bottom:0">
                <label class="field-label" for="colonBlinkRate">Blink rate</label>
                <div class="range-row">
                  <input type="range" name="colonBlinkRate" id="colonBlinkRate" min="5" max="50" step="5" data-div="10" data-fixed="1" data-suffix="Hz">
                  <span class="range-val" data-for="colonBlinkRate"></span>
                </div>
                  <p class="field-hint">Blink speed. 1.0 Hz is once per second.</p>
              </div>
            </div>
            <div class="note">
              <span class="note-k">auto</span>
              <div>The refresh rate is automatic: static clocks run at <strong>2&nbsp;Hz</strong>, idle animations at <strong>20&nbsp;Hz</strong>, and active scenes up to <strong>60&nbsp;Hz</strong>.</div>
            </div>
          </div>

          <div class="card">
            <h2 class="card-title">Brightness</h2>
            <div class="field">
              <label class="field-label" for="displayBrightness">Daytime brightness</label>
              <div class="range-row">
                <input type="range" name="displayBrightness" id="displayBrightness" min="1" max="255" step="5" data-pct="1">
                <span class="range-val" data-for="displayBrightness"></span>
              </div>
              <p class="field-hint">Brightness control (1-100%). The panel can be turned fully off via the runtime API (/api/display/off).</p>
            </div>
          </div>

          <div class="card" data-need="nightclock">
            <h2 class="card-title">Night clock</h2>
            <label class="check-row standalone">
              <input type="checkbox" id="ncOn">
              <span class="check-box" aria-hidden="true"></span>
              <span class="check-text"><strong>A clock to sleep beside</strong><span class="ct-hint">Faint red figures on black: the time, the room, the weather outside. Nothing moves, the case light is off. Turn the knob for its brightness, press it to have the panel back for five minutes.</span></span>
            </label>
            <div class="subcard">
              <div class="grid-2">
                <div class="field" style="margin-bottom:0"><label class="field-label" for="ncFrom">From</label><input type="time" id="ncFrom"></div>
                <div class="field" style="margin-bottom:0"><label class="field-label" for="ncTo">Until</label><input type="time" id="ncTo"></div>
              </div>
              <div class="field" style="margin:18px 0 0">
                <label class="field-label" for="ncLevel">Brightness, 1 to 18</label>
                <input type="range" id="ncLevel" min="1" max="18" step="1">
                <p class="field-hint">Choose it in the dark, from the bed.</p>
              </div>
            </div>
            <label class="check-row standalone" style="margin-top:14px">
              <input type="checkbox" id="ncDark">
              <span class="check-box" aria-hidden="true"></span>
              <span class="check-text"><strong>Dark until touched</strong><span class="ct-hint">The screen stays black; a touch of the knob shows the time for ten seconds.</span></span>
            </label>
            <div class="page-actions"><button type="button" class="btn" id="ncTry">Try it for a minute</button></div>
            <p class="field-hint" id="ncNote" role="status">Changes here are kept at once.</p>
          </div>

          <div class="card">
            <h2 class="card-title">Night mode</h2>
            <label class="check-row standalone">
              <input type="checkbox" name="enableScheduledDimming" id="enableScheduledDimming">
              <span class="check-box" aria-hidden="true"></span>
              <span class="check-text"><strong>Scheduled dimming</strong><span class="ct-hint">Automatically dim the panel during set hours.</span></span>
            </label>
            <div class="subcard" id="nightFields" style="display:none">
              <div class="grid-2">
                <div class="field" style="margin-bottom:0">
                  <label class="field-label" for="dimStartTime">Dim from</label>
                  <input type="time" name="dimStartTime" id="dimStartTime">
                </div>
                <div class="field" style="margin-bottom:0">
                  <label class="field-label" for="dimEndTime">Until</label>
                  <input type="time" name="dimEndTime" id="dimEndTime">
                </div>
              </div>
              <div class="field" style="margin:18px 0 0">
                <label class="field-label" for="dimBrightness">Night brightness</label>
                <div class="range-row">
                  <input type="range" name="dimBrightness" id="dimBrightness" min="1" max="255" step="5" data-pct="1">
                  <span class="range-val" data-for="dimBrightness"></span>
                </div>
                <p class="field-hint">Brightness level during scheduled dim period (minimum 1%).</p>
              </div>
            </div>
            <label class="check-row standalone" style="margin-top:14px">
              <input type="checkbox" name="enableScheduledOff" id="enableScheduledOff">
              <span class="check-box" aria-hidden="true"></span>
              <span class="check-text"><strong>Scheduled power off</strong><span class="ct-hint">Turn the panel fully dark during set hours to spare the LEDs. Home Assistant can also toggle it live via /api/display/on and /api/display/off.</span></span>
            </label>
            <div class="subcard" id="offFields" style="display:none">
              <div class="grid-2">
                <div class="field" style="margin-bottom:0">
                  <label class="field-label" for="offStartTime">Off from</label>
                  <input type="time" name="offStartTime" id="offStartTime">
                </div>
                <div class="field" style="margin-bottom:0">
                  <label class="field-label" for="offEndTime">Until</label>
                  <input type="time" name="offEndTime" id="offEndTime">
                </div>
              </div>
            </div>
          </div>

          <div class="card">
            <h2 class="card-title">Clip instead of the clock</h2>
            <div class="field">
              <label class="field-label" for="ambientCustomFile">Clip</label>
              <div class="select-wrap"><select name="ambientCustomFile" id="ambientCustomFile" data-cur=""></select></div>
              <div style="display:flex;gap:8px;margin-top:10px;flex-wrap:wrap;align-items:center">
                <input type="file" id="animFile" accept=".pca">
                <button type="button" class="btn" id="animUploadBtn">Upload</button>
                <button type="button" class="btn" id="animDeleteBtn">Delete selected</button>
              </div>
              <p class="field-hint" id="animStatus">Takes .pca files; tools/gif2pca.py makes one of a GIF. Films from the SD card are on the Effects &amp; clips page.</p>
            </div>
            <label class="check-row standalone" style="margin-top:16px">
              <input type="checkbox" name="ambientShowClock" id="ambientShowClock">
              <span class="check-box" aria-hidden="true"></span>
              <span class="check-text"><strong>Show small clock</strong><span class="ct-hint">Keeps a small HH:MM in the corner of the clip.</span></span>
            </label>
            <div style="display:flex;gap:8px;margin-top:16px;flex-wrap:wrap">
              <button type="button" class="btn" id="ambStartBtn">Start now</button>
              <button type="button" class="btn" id="ambStopBtn">Stop / back to normal</button>
            </div>
            <p class="field-hint" id="ambRunStatus">Plays the saved clip until you stop it or the panel restarts. Save first if you chose another.</p>
            <label class="check-row standalone" style="margin-top:16px">
              <input type="checkbox" name="ambientEnabled" id="ambientEnabled">
              <span class="check-box" aria-hidden="true"></span>
              <span class="check-text"><strong>By the clock</strong><span class="ct-hint">Play it by itself between set hours.</span></span>
            </label>
            <div class="subcard" id="ambientFields" style="display:none">
              <div class="grid-2">
                <div class="field" style="margin-bottom:0">
                  <label class="field-label" for="ambientStartHour">From</label>
                  <div class="select-wrap"><select name="ambientStartHour" id="ambientStartHour"></select></div>
                </div>
                <div class="field" style="margin-bottom:0">
                  <label class="field-label" for="ambientEndHour">Until</label>
                  <div class="select-wrap"><select name="ambientEndHour" id="ambientEndHour"></select></div>
                </div>
              </div>
            </div>
          </div>

          <div class="card">
            <h2 class="card-title">Notifications</h2>
            <label class="check-row standalone">
              <input type="checkbox" name="notifyEnabled" id="notifyEnabled">
              <span class="check-box" aria-hidden="true"></span>
              <span class="check-text"><strong>Notification banner</strong><span class="ct-hint">Allow POST /api/notify to show a scrolling message over any screen (Home Assistant, scripts).</span></span>
            </label>
            <div class="field" style="margin:14px 0 0">
              <label class="field-label" for="notifyPosition">Banner position</label>
              <div class="select-wrap">
                <select name="notifyPosition" id="notifyPosition">
                  <option value="0">Bottom</option>
                  <option value="1">Top</option>
                </select>
              </div>
              <p class="field-hint">Default edge for the banner. A request can override it per message.</p>
            </div>
          </div>
        </section>

        <!-- AUDIO VISUALIZER -->
        <section class="page" data-page="viz">
          <div class="page-header">
            <h1 class="page-h1">Audio visualizer</h1>
            <p class="page-lede">Retro effects driven by sound: your PC's, through the companion app's <strong>Audio visualizer</strong> option, or the room's, on a board with microphones.</p>
          </div>

          <div class="card">
            <h2 class="card-title">Effect</h2>
            <div class="field">
              <label class="field-label" for="vizStyle">Visualizer style</label>
              <div class="select-wrap"><select name="vizStyle" id="vizStyle"><option value="0">Classic EQ</option><option value="1">Neon Mirror</option><option value="2">Phosphor Waterfall</option><option value="3">Purple LED Stage</option><option value="5">Starfield Overdrive</option><option value="6">Oscilloscope</option><option value="7">Prism EQ</option><option value="8">Neon Mirror+</option><option value="9">Spectrogram</option><option value="10">Radial Bloom</option><option value="11">Beat Particles</option><option value="12">Scope Afterglow</option><option value="13">Twin VU</option><option value="14">Synthwave Grid</option></select></div>
              <p class="field-hint">Classic EQ: original bars. Neon Mirror: cyan and magenta pulses. Phosphor Waterfall: scrolling green and amber trails; on boards with styles 7-14 this slot is Code EQ (Matrix), bars of glyphs rising out of a green Matrix rain, torn by a glitch line on the beat. Purple LED Stage: curved purple and pink LED waves pulsing with the music. Starfield Overdrive: persistent music-pulsing trails, short hyperspace bursts and bright star tips. Oscilloscope: the live waveform on a lab-scope graticule with a phosphor trail; needs the companion app from this release. Prism EQ to Synthwave Grid react to beats as well; fed from the PC stream their beats land later and coarser than from the microphones. Save settings to apply.</p>
            </div>
            <div class="field" id="vizBeatFxField" style="display:none">
              <label class="field-label" for="vizBeatFx">Beat reactivity (%)</label>
              <input type="number" name="vizBeatFx" id="vizBeatFx" min="0" max="100" step="5">
              <p class="field-hint">Prism EQ to Synthwave Grid: how hard a beat flashes, shifts the colours and throws rings and particles. 0 ignores beats. Default 100.</p>
            </div>
            <div style="display:flex;gap:8px;margin-top:12px;flex-wrap:wrap">
              <button type="button" class="btn" id="vizStartBtn">Start visualizer</button>
              <button type="button" class="btn" id="vizStopBtn">Stop / back to normal</button>
            </div>
            <p class="field-hint" id="vizRunStatus">Runs until you stop it; returns to normal mode if the audio stream stops for 10s (and resumes when the stream returns).</p>
            <label class="check-row standalone" style="margin-top:12px">
              <input type="checkbox" name="vizShowClock" id="vizShowClock">
              <span class="check-box" aria-hidden="true"></span>
              <span class="check-text"><strong>Show small clock</strong><span class="ct-hint">Keeps a small HH:MM in the corner over the bars.</span></span>
            </label>
          </div>

          <div class="card" id="vizMicCard" style="display:none">
            <h2 class="card-title">Sound source</h2>
            <div class="field" id="audioSourceField">
              <label class="field-label" for="audioSource">Source</label>
              <div class="select-wrap"><select name="audioSource" id="audioSource"><option value="0">What the panel plays, or the PC stream when it arrives</option><option value="1">PC companion only</option><option value="2">Microphones</option></select></div>
              <p class="field-hint">The visualizer, the pictures and the LED strip follow this sound. The microphones are used only when chosen here.</p>
            </div>
            <div class="grid-2">
              <div class="field">
                <label class="field-label" for="micGainDb">Microphone gain (dB)</label>
                <input type="number" name="micGainDb" id="micGainDb" min="0" max="37" step="1">
                <p class="field-hint">The codec's preamp, 0 to 37. Lower it if the panel reports clipping. Default 30.</p>
              </div>
              <div class="field">
                <label class="field-label" for="micGateDb">Noise gate (dBFS)</label>
                <input type="number" name="micGateDb" id="micGateDb" min="-90" max="-30" step="1">
                <p class="field-hint">Below this level the bars stay dark, so a quiet room is not drawn as music. Default -60.</p>
              </div>
            </div>
            <label class="check-row standalone" style="margin-top:12px">
              <input type="checkbox" name="micAgc" id="micAgc">
              <span class="check-box" aria-hidden="true"></span>
              <span class="check-text"><strong>Automatic gain</strong><span class="ct-hint">Scales the bars to the loudest sound of the last seconds. Off: a fixed scale. Default on.</span></span>
            </label>
          </div>

          <div class="card" id="vizOptionsCard">
            <h2 class="card-title">Colors and options</h2>
            <div id="vizClassicColors" style="display:none">
              <p class="field-hint">Colors below apply to Classic EQ. The other styles use their own palettes.</p>
              <div style="margin-top:8px" id="colorsViz"></div>
            </div>
            <div id="vizScopeOptions" style="display:none">
              <p class="field-hint">Oscilloscope colors. Defaults: green graticule, yellow trace, red at full deflection.</p>
              <div style="margin-top:8px" id="colorsScope"></div>
              <label class="check-row standalone" style="margin-top:12px">
                <input type="checkbox" name="scopeGrid" id="scopeGrid">
                <span class="check-box" aria-hidden="true"></span>
                <span class="check-text"><strong>Show graticule</strong><span class="ct-hint">The grid and centre line behind the trace. Default on.</span></span>
              </label>
              <label class="check-row standalone" style="margin-top:8px">
                <input type="checkbox" name="scopeFill" id="scopeFill">
                <span class="check-box" aria-hidden="true"></span>
                <span class="check-text"><strong>Fill to centre line</strong><span class="ct-hint">Solid silhouette instead of a bare line. Default off.</span></span>
              </label>
              <label class="check-row standalone" style="margin-top:8px">
                <input type="checkbox" name="scopeFlat" id="scopeFlat">
                <span class="check-box" aria-hidden="true"></span>
                <span class="check-text"><strong>Flat trace color</strong><span class="ct-hint">One color everywhere instead of fading to the deflection color. Default off.</span></span>
              </label>
              <div class="field" style="margin-top:12px">
                <label class="field-label" for="scopeTrail">Phosphor trail</label>
                <div class="select-wrap"><select name="scopeTrail" id="scopeTrail"></select></div>
                <p class="field-hint">Ghost traces behind the live one. 0 is a single sharp line, 4 smears the most. Default 3.</p>
              </div>
              <div class="field" style="margin-top:12px">
                <label class="field-label" for="scopeGain">Vertical gain (%)</label>
                <input type="number" name="scopeGain" id="scopeGain" min="50" max="200" step="5">
                <p class="field-hint">Trace height, 50 to 200. Above 100 the loud parts flatten against the edges. Default 100.</p>
              </div>
              <label class="check-row standalone" style="margin-top:12px">
                <input type="checkbox" name="resetScope" value="1">
                <span class="check-box" aria-hidden="true"></span>
                <span class="check-text"><strong>Restore oscilloscope defaults on save</strong><span class="ct-hint">Resets the options above and the three colors.</span></span>
              </label>
            </div>
          </div>
        </section>

        <!-- NETWORK -->
        <section class="page" data-page="network">
          <div class="page-header">
            <h1 class="page-h1">Network</h1>
            <p class="page-lede">Device name, mDNS hostname and how the device gets its IP address.</p>
          </div>

          <div class="card">
            <h2 class="card-title">Identity</h2>
            <div class="field" style="margin-bottom:0">
              <label class="field-label" for="deviceName">Device name</label>
              <input type="text" name="deviceName" id="deviceName" maxlength="31" pattern="^[a-zA-Z][a-zA-Z0-9\-]*$">
              <p class="field-hint">Reachable at <code><span id="hostPreview"></span>.local</code>. Letters, numbers and hyphens only.</p>
            </div>
          </div>

          <div class="card">
            <h2 class="card-title">IP address</h2>
            <div class="field">
              <label class="field-label" for="useStaticIP">Address mode</label>
              <div class="select-wrap">
                <select name="useStaticIP" id="useStaticIP">
                  <option value="0">DHCP &middot; automatic</option>
                  <option value="1">Static IP</option>
                </select>
              </div>
            </div>
            <div class="subcard" id="staticFields" style="display:none">
              <div class="grid-2">
                <div class="field" style="margin-bottom:0"><label class="field-label" for="staticIP">Static IP</label><input type="text" name="staticIP" id="staticIP" placeholder="192.168.1.100" pattern="^(?:[0-9]{1,3}\.){3}[0-9]{1,3}$"></div>
                <div class="field" style="margin-bottom:0"><label class="field-label" for="gateway">Gateway</label><input type="text" name="gateway" id="gateway" placeholder="192.168.1.1" pattern="^(?:[0-9]{1,3}\.){3}[0-9]{1,3}$"></div>
                <div class="field" style="margin-bottom:0"><label class="field-label" for="subnet">Subnet mask</label><input type="text" name="subnet" id="subnet" placeholder="255.255.255.0" pattern="^(?:[0-9]{1,3}\.){3}[0-9]{1,3}$"></div>
                <div class="field" style="margin-bottom:0"><label class="field-label" for="dns1">Primary DNS</label><input type="text" name="dns1" id="dns1" placeholder="8.8.8.8" pattern="^(?:[0-9]{1,3}\.){3}[0-9]{1,3}$"></div>
                <div class="field" style="margin-bottom:0"><label class="field-label" for="dns2">Secondary DNS</label><input type="text" name="dns2" id="dns2" placeholder="8.8.4.4" pattern="^(?:[0-9]{1,3}\.){3}[0-9]{1,3}$"></div>
              </div>
            </div>
            <div class="note warn">
              <span class="note-k">restart</span>
              <div>Switching to a static IP reboots the device. Make sure the address doesn't clash with anything else on your network.</div>
            </div>
            <label class="check-row standalone" style="margin-top:16px">
              <input type="checkbox" name="showIPAtBoot" id="showIPAtBoot" value="1">
              <span class="check-box" aria-hidden="true"></span>
              <span class="check-text"><strong>Show IP at startup</strong><span class="ct-hint">Display the IP address on the screen for 5 seconds after boot.</span></span>
            </label>
          </div>

          <div class="card">
            <h2 class="card-title">Time servers (NTP)</h2>
            <div class="grid-2">
              <div class="field" style="margin-bottom:0"><label class="field-label" for="ntpServer1">Primary NTP</label><input type="text" name="ntpServer1" id="ntpServer1" maxlength="63" placeholder="pool.ntp.org"></div>
              <div class="field" style="margin-bottom:0"><label class="field-label" for="ntpServer2">Secondary NTP</label><input type="text" name="ntpServer2" id="ntpServer2" maxlength="63" placeholder="time.nist.gov"></div>
            </div>
            <div style="margin-top:12px;display:flex;gap:10px;align-items:center;flex-wrap:wrap">
              <button type="button" class="btn" id="ntpTestBtn">Test</button>
              <span id="ntpTestResult" style="font-size:13px"></span>
            </div>
            <p class="field-hint">Hostname or IP of the time source. Leave a field blank to use the default. Secondary is optional. Test checks whether each configured server answers.</p>
          </div>
        </section>

        <!-- TIMEZONE -->
        <section class="page" data-page="timezone">
          <div class="page-header">
            <h1 class="page-h1">Timezone</h1>
            <p class="page-lede">Sets the clock's region. Daylight-saving transitions are handled automatically.</p>
          </div>
          <div class="card">
            <h2 class="card-title">Region</h2>
            <div class="field" style="margin-bottom:0">
              <label class="field-label" for="timezoneRegion">Timezone region</label>
              <div class="select-wrap">
                <select name="timezoneRegion" id="timezoneRegion"></select>
              </div>
              <p class="field-hint">The system automatically switches between standard and daylight saving time for the selected region.</p>
            </div>
          </div>
        </section>

        <!-- FIRMWARE -->
        <section class="page" data-page="firmware">
          <div class="page-header">
            <h1 class="page-h1">Maintenance</h1>
            <p class="page-lede">Update firmware over the air, back up or restore your configuration, and reset the device.</p>
          </div>

          <div class="card" id="fwNewCard" hidden>
            <h2 class="card-title">New firmware <span class="tag" id="fwNewTag">--</span></h2>
            <p class="field-hint" id="fwNewText" style="margin:0 0 14px"></p>
            <div class="page-actions" style="margin-top:0">
              <button type="button" class="btn btn-accent" id="fwNewBtn"><span class="gl"></span> Update now</button>
              <a class="btn" id="fwNewNotes" href="https://github.com/NickoScope/AnimatedPixelClock/releases" target="_blank" rel="noopener">What's new</a>
            </div>
          </div>

          <div class="card">
            <h2 class="card-title">Update over the air</h2>
            <div class="crt oled-preview" style="max-width:360px">
              <div class="oled-pv-head"><span class="ttl">installed</span><span class="meta">ESP32-S3 &middot; HUB75 Matrix</span></div>
              <dl class="sr-rows" style="position:relative;z-index:1">
                <div class="sr-row"><dt>version</dt><dd id="fwVer">--</dd></div>
                <div class="sr-row"><dt>built</dt><dd id="fwBuilt">--</dd></div>
                <div class="sr-row"><dt>free heap</dt><dd id="fwHeap">--</dd></div>
              </dl>
            </div>
            <div class="ota-drop" id="otaDrop">
              <span class="px" style="clip-path:polygon(40% 0,60% 0,60% 45%,85% 45%,50% 85%,15% 45%,40% 45%)"></span>
              <div class="big">Drop a <code>.bin</code> firmware here</div>
              <div class="small">or <button type="button" class="browse" id="otaBrowse">browse for a file</button> - the device reboots automatically when done</div>
              <input type="file" id="otaFile" accept=".bin" hidden>
            </div>
            <div class="ota-progress" id="otaProgress">
              <div class="ota-bar"><i id="otaFill"></i></div>
              <div class="ota-pct" id="otaPct">Uploading... 0%</div>
            </div>
            <div class="note warn">
              <span class="note-k">care</span>
              <div>Don't unplug or close this tab during an update. Flashing the wrong board image can require a USB re-flash to recover.</div>
            </div>
          </div>

          <div class="card">
            <h2 class="card-title">Configuration backup</h2>
            <p class="field-hint" style="margin:0 0 14px">Save all settings to a JSON file, or restore them on this or another device.</p>
            <div class="page-actions" style="margin-top:0">
              <button type="button" class="btn" id="exportBtn"><span class="gl"></span> Export config</button>
              <button type="button" class="btn" id="importBtn"><span class="gl"></span> Import config</button>
              <input type="file" id="importFile" accept=".json" hidden>
            </div>
          </div>

          <div class="card">
            <h2 class="card-title">Factory reset</h2>
            <div class="note warn">
              <span class="note-k">danger</span>
              <div>Erases <strong>all settings and WiFi credentials</strong> and restarts into AP setup mode. This cannot be undone - export a backup first.</div>
            </div>
            <div class="page-actions">
              <button type="button" class="btn btn-danger" id="resetBtn">Factory reset</button>
            </div>
          </div>
        </section>

      </form>
      <div data-need="panel">%PANEL_PAGES%</div>
    </div>
  </main>
</div>
</div>

<div class="save-bar">
  <div class="save-bar-inner">
    <div class="save-meta wait" id="saveMeta"><span class="dot"></span><span class="txt">Loading settings...</span></div>
    <button type="button" class="btn" id="cfgRetry" style="display:none">Retry</button>
    <button type="submit" form="cfgForm" class="btn btn-accent btn-lg" id="saveBtn" disabled>Save &amp; apply</button>
  </div>
</div>

<script src="/portal.js?v=%ASSETVER%"></script>
</body>
</html>
)PAGE";

// ============================================================================
//  PORTAL_CSS - served from /portal.css.
// ============================================================================
static const char PORTAL_CSS[] PROGMEM = R"CSS(:root{--paper:#f4f0e7;--paper-2:#efe9db;--sidebar:#f1ece0;--card:#fcfaf4;--card-2:#f6f1e6;--inset:#eee7d6;--ink:#24221c;--ink-soft:#3a382f;--mute:#6c675b;--dim:#8a8472;--faint:#a39c89;--line:#e4ddcc;--line-soft:#ece6d7;--line-2:#d4cbb5;--accent:#1f8a5b;--accent-d:#176c47;--accent-l:#2ba169;--accent-soft:rgba(31,138,91,0.12);--accent-line:rgba(31,138,91,0.32);--on-accent:#ffffff;--ok:#1f8a5b;--warn:#b8740d;--err:#c0392b;--crt-bg:#131e18;--crt-fg:#84f3ad;--crt-dim:#4d8a67;--crt-line:#0c140f;--crt-glow:rgba(132,243,173,0.35);--sans:ui-sans-serif,system-ui,-apple-system,"Segoe UI",Roboto,"Helvetica Neue",Arial,sans-serif;--mono:ui-monospace,"SF Mono","JetBrains Mono",Menlo,Consolas,"Liberation Mono",monospace;--r-sm:6px;--r-md:9px;--r-lg:14px;--sidebar-w:248px;--topbar-h:58px;--shadow-card:0 1px 2px rgba(80,65,35,0.05);--shadow-pop:0 14px 40px rgba(40,33,18,0.16)}[data-accent="amber"]{--accent:#b97512;--accent-d:#97600d;--accent-l:#cf8a1f;--accent-soft:rgba(185,117,18,0.13);--accent-line:rgba(185,117,18,0.34);--ok:#1f8a5b;--crt-bg:#1a1209;--crt-fg:#ffcf7a;--crt-dim:#9c7636;--crt-line:#0d0903;--crt-glow:rgba(255,207,122,0.38)}[data-mode="dark"]{--paper:#161512;--paper-2:#1e1c17;--sidebar:#131210;--card:#201e18;--card-2:#1a1813;--inset:#14130e;--ink:#ece7d8;--ink-soft:#d8d2c0;--mute:#aaa28c;--dim:#847c66;--faint:#5f5847;--line:#2c2920;--line-soft:#24211a;--line-2:#403b2c;--accent:#36b478;--accent-d:#44c98a;--accent-l:#2ba169;--accent-soft:rgba(54,180,120,0.16);--accent-line:rgba(54,180,120,0.40);--ok:#36b478;--shadow-card:0 1px 2px rgba(0,0,0,0.35)}[data-mode="dark"][data-accent="amber"]{--accent:#e0a23f;--accent-d:#f0b556;--accent-l:#c98c2f;--accent-soft:rgba(224,162,63,0.16);--accent-line:rgba(224,162,63,0.40);--crt-bg:#1a1209;--crt-fg:#ffcf7a;--crt-dim:#9c7636;--crt-line:#0d0903;--crt-glow:rgba(255,207,122,0.38)}*{box-sizing:border-box}html,body{margin:0;padding:0;background:var(--paper);color:var(--ink);font-family:var(--sans);font-size:15px;line-height:1.55;-webkit-font-smoothing:antialiased;-moz-osx-font-smoothing:grayscale;min-height:100vh}body{transition:background 200ms ease,color 200ms ease}a{color:var(--accent-d);text-decoration:none;transition:color 120ms ease}a:hover{color:var(--accent)}::selection{background:var(--accent-soft)}.app{background:var(--paper);min-height:100vh}.topbar{position:sticky;top:0;z-index:50;height:var(--topbar-h);display:flex;align-items:center;gap:14px;padding:0 24px;background:color-mix(in oklab,var(--paper) 90%,transparent);backdrop-filter:blur(10px) saturate(1.05);border-bottom:1px solid var(--line)}.tb-brand{display:flex;align-items:center;gap:10px;min-width:0}.brand-mark{width:28px;height:28px;border-radius:7px;background:var(--accent);display:grid;place-items:center;flex:none;box-shadow:0 0 0 3px var(--accent-soft)}.brand-mark::after{content:"";width:13px;height:13px;background:linear-gradient(#fff 0 0) 0 0 / 5.5px 5.5px no-repeat,linear-gradient(#fff 0 0) 7.5px 7.5px / 5.5px 5.5px no-repeat,linear-gradient(rgba(255,255,255,.55) 0 0) 7.5px 0 / 5.5px 5.5px no-repeat,linear-gradient(rgba(255,255,255,.55) 0 0) 0 7.5px / 5.5px 5.5px no-repeat}.tb-name{font-weight:600;color:var(--ink);letter-spacing:-0.01em;font-size:15px}.tb-ver{font-family:var(--mono);font-size:11px;color:var(--mute);background:var(--paper-2);border:1px solid var(--line);border-radius:999px;padding:2px 8px}.tb-sep{width:1px;height:22px;background:var(--line-2);margin:0 4px}.tb-crumb{font-size:14px;color:var(--mute);font-weight:500}.tb-right{margin-left:auto;display:flex;align-items:center;gap:12px}.hamburger{display:none;width:34px;height:34px;flex:none;padding:0;cursor:pointer;align-items:center;justify-content:center;background:var(--paper-2);border:1px solid var(--line);border-radius:8px;transition:background 120ms ease,border-color 120ms ease}.hamburger:hover{background:var(--card);border-color:var(--line-2)}.hamburger>span,.hamburger>span::before,.hamburger>span::after{content:"";display:block;width:16px;height:1.6px;border-radius:2px;background:var(--ink);transition:transform 180ms ease,opacity 120ms ease}.hamburger>span{position:relative}.hamburger>span::before{position:absolute;left:0;top:-5px}.hamburger>span::after{position:absolute;left:0;top:5px}html.nav-open .hamburger>span{background:transparent}html.nav-open .hamburger>span::before{transform:translateY(5px) rotate(45deg)}html.nav-open .hamburger>span::after{transform:translateY(-5px) rotate(-45deg)}.nav-scrim{display:none}.acc-pick{display:flex;align-items:center;gap:6px}.acc-pick .lab{font-family:var(--mono);font-size:10px;letter-spacing:0.07em;text-transform:uppercase;color:var(--faint);margin-right:2px}.acc-sw{width:22px;height:22px;border-radius:999px;border:2px solid transparent;cursor:pointer;padding:0;background:var(--paper-2);display:grid;place-items:center;transition:border-color 120ms ease,transform 80ms ease}.acc-sw:hover{transform:scale(1.08)}.acc-sw i{width:13px;height:13px;border-radius:999px;display:block}.acc-sw[data-acc="green"] i{background:#1f8a5b}.acc-sw[data-acc="amber"] i{background:#b97512}.acc-sw.on{border-color:var(--accent)}.mode-toggle{display:inline-flex;background:var(--paper-2);border:1px solid var(--line);border-radius:999px;padding:3px;gap:2px}.mode-toggle button{font:inherit;font-family:var(--mono);font-size:11.5px;cursor:pointer;border:0;background:transparent;color:var(--mute);padding:5px 11px;border-radius:999px;display:inline-flex;align-items:center;gap:6px;transition:background 120ms ease,color 120ms ease}.mode-toggle button:hover{color:var(--ink)}.mode-toggle button.on{background:var(--card);color:var(--ink);box-shadow:var(--shadow-card)}.mode-toggle .ic{width:11px;height:11px;border-radius:999px}.mode-toggle button[data-mode="light"] .ic{background:#e0a23f;box-shadow:0 0 0 2px color-mix(in oklab,#e0a23f 30%,transparent)}.mode-toggle button[data-mode="dark"] .ic{background:transparent;box-shadow:inset -3px -1px 0 0 var(--mute)}.workspace{display:grid;grid-template-columns:var(--sidebar-w) minmax(0,1fr);align-items:start;background:var(--paper);min-height:calc(100vh - var(--topbar-h))}.sidebar{position:sticky;top:var(--topbar-h);align-self:start;height:calc(100vh - var(--topbar-h));overflow-y:auto;border-right:1px solid var(--line);background:var(--sidebar);padding:22px 16px 78px;display:flex;flex-direction:column;gap:22px;scrollbar-width:thin;scrollbar-color:var(--line-2) transparent}.sidebar::-webkit-scrollbar{width:6px}.sidebar::-webkit-scrollbar-thumb{background:var(--line-2);border-radius:999px}.nav-group{display:flex;flex-direction:column;gap:2px}.nav-group + .nav-group{margin-top:14px}.nav-label{font-family:var(--mono);font-size:10px;letter-spacing:0.1em;text-transform:uppercase;color:var(--faint);padding:0 10px;margin-bottom:6px}.nav-item{display:flex;align-items:center;gap:9px;width:100%;text-align:left;padding:9px 11px;border-radius:8px;border:0;background:transparent;cursor:pointer;font:inherit;font-size:14px;color:var(--mute);position:relative;transition:background 120ms ease,color 120ms ease}.nav-item:hover{background:var(--paper-2);color:var(--ink)}.nav-item.active{background:var(--card);color:var(--ink);font-weight:600;box-shadow:var(--shadow-card)}.nav-item.active::before{content:"";position:absolute;left:0;top:8px;bottom:8px;width:3px;border-radius:3px;background:var(--accent)}.nav-item .nv-tag{margin-left:auto;font-family:var(--mono);font-size:9.5px;letter-spacing:0.04em;text-transform:uppercase;color:var(--dim);background:var(--paper-2);border:1px solid var(--line);border-radius:999px;padding:1px 6px;font-weight:500}.nav-item.active .nv-tag{background:var(--accent-soft);border-color:var(--accent-line);color:var(--accent-d)}.sidebar-spacer{flex:1 1 auto;min-height:8px}.rail-label{font-family:var(--mono);font-size:10px;letter-spacing:0.09em;text-transform:uppercase;color:var(--faint);margin:0 0 8px 2px}.status-readout{background:var(--crt-bg);border:1px solid var(--crt-line);border-radius:var(--r-md);padding:12px 13px;position:relative;overflow:hidden;box-shadow:inset 0 0 24px rgba(0,0,0,.55),inset 0 0 3px var(--crt-glow);font-family:var(--mono)}.status-readout::after{content:"";position:absolute;inset:0;pointer-events:none;background:repeating-linear-gradient(0deg,rgba(0,0,0,.14) 0 1px,transparent 1px 3px)}.sr-head{display:flex;align-items:center;gap:8px;margin-bottom:10px;position:relative;z-index:1}.sr-led{width:8px;height:8px;border-radius:999px;flex:none;background:var(--crt-fg);box-shadow:0 0 7px var(--crt-glow)}.sr-led.online{animation:led-pulse 2.4s ease-in-out infinite}.sr-led.offline{background:var(--crt-dim);box-shadow:none;animation:none}@keyframes led-pulse{0%,100%{opacity:1}50%{opacity:.45}}@media (prefers-reduced-motion:reduce){.sr-led.online{animation:none}}.sr-title{font-size:10.5px;letter-spacing:0.05em;text-transform:uppercase;color:var(--crt-dim)}.sr-rows{display:flex;flex-direction:column;gap:5px;position:relative;z-index:1;margin:0}.sr-row{display:grid;grid-template-columns:50px 1fr;gap:9px;align-items:baseline;font-size:11.5px}.sr-row dt{color:var(--crt-dim)}.sr-row dd{margin:0;color:var(--crt-fg);text-shadow:0 0 6px var(--crt-glow);word-break:break-word}.about{font-family:var(--mono);font-size:11px;color:var(--faint);display:flex;flex-direction:column;gap:5px;padding:0 2px}.about .line b{color:var(--ink-soft);font-weight:600}.about a{display:inline-flex;align-items:center;gap:6px;color:var(--accent-d)}.about a:hover{color:var(--accent)}.about a .gh{width:11px;height:11px;border-radius:3px;background:var(--accent);flex:none}.content{padding:34px 40px 130px;min-width:0}.content-inner{max-width:860px}.page{display:none}.page.active{display:block}.page-header{margin-bottom:24px}.page-h1{margin:0;font-size:25px;font-weight:600;letter-spacing:-0.02em;color:var(--ink)}.page-lede{margin:7px 0 0;color:var(--mute);font-size:14.5px;max-width:64ch;text-wrap:pretty}.page-actions{display:flex;gap:10px;margin-top:16px;flex-wrap:wrap}.card{background:var(--card);border:1px solid var(--line);border-radius:var(--r-lg);padding:22px 24px;margin-bottom:18px;box-shadow:var(--shadow-card)}.card-title{display:flex;align-items:center;gap:10px;font-size:15px;font-weight:600;color:var(--ink);margin:0 0 18px;letter-spacing:-0.01em}.card-title .tag{font-family:var(--mono);font-size:9.5px;letter-spacing:0.05em;text-transform:uppercase;color:var(--dim);background:var(--paper-2);border:1px solid var(--line);border-radius:999px;padding:2px 8px;font-weight:500}.field{margin-bottom:18px}.field:last-child{margin-bottom:0}.field-label{display:block;font-family:var(--mono);font-size:11px;letter-spacing:0.05em;text-transform:uppercase;color:var(--dim);margin:0 0 8px}.field-hint{color:var(--dim);font-size:12.5px;margin:7px 0 0;max-width:70ch;text-wrap:pretty}.field-hint code,.note code,.field-label code{font-family:var(--mono);font-size:0.9em;background:var(--inset);border:1px solid var(--line);border-radius:5px;padding:1px 6px;color:var(--ink-soft)}.select-wrap{position:relative;max-width:520px}.select-wrap::after{content:"";position:absolute;right:14px;top:50%;width:8px;height:8px;border-right:1.5px solid var(--mute);border-bottom:1.5px solid var(--mute);transform:translateY(-70%) rotate(45deg);pointer-events:none}select,input[type="text"],input[type="number"],input[type="time"]{appearance:none;-webkit-appearance:none;width:100%;max-width:520px;background:var(--card);color:var(--ink);border:1px solid var(--line-2);border-radius:var(--r-md);padding:11px 14px;font:inherit;font-size:14px;box-shadow:var(--shadow-card);transition:border-color 120ms ease,box-shadow 120ms ease}input[type="time"]{cursor:pointer}input[type="time"]::-webkit-calendar-picker-indicator{cursor:pointer;opacity:.6}[data-mode="dark"] input[type="time"]::-webkit-calendar-picker-indicator{filter:invert(1)}select{padding-right:36px;cursor:pointer}select:hover,input[type="text"]:hover,input[type="number"]:hover,input[type="time"]:hover{border-color:var(--line-2)}select:focus,input:focus{outline:none;border-color:var(--accent-line);box-shadow:0 0 0 3px var(--accent-soft)}input::placeholder{color:var(--faint)}.range-row{display:flex;align-items:center;gap:14px;max-width:520px}input[type="range"]{-webkit-appearance:none;appearance:none;flex:1;height:4px;border-radius:999px;background:var(--line-2);cursor:pointer;margin:12px 0}input[type="range"]::-webkit-slider-thumb{-webkit-appearance:none;appearance:none;width:18px;height:18px;border-radius:50%;background:var(--accent);border:3px solid var(--card);box-shadow:0 1px 4px rgba(0,0,0,.25);cursor:pointer;transition:transform 80ms ease}input[type="range"]::-webkit-slider-thumb:hover{transform:scale(1.12)}input[type="range"]::-moz-range-thumb{width:16px;height:16px;border-radius:50%;background:var(--accent);border:3px solid var(--card);cursor:pointer}.range-val{font-family:var(--mono);font-size:13px;color:var(--accent-d);background:var(--accent-soft);border:1px solid var(--accent-line);border-radius:6px;padding:3px 9px;min-width:56px;text-align:center;flex:none}.check-list{display:flex;flex-direction:column}.check-row{display:flex;align-items:flex-start;gap:12px;cursor:pointer;padding:13px 0;border-top:1px solid var(--line-soft)}.check-row:first-child{border-top:0;padding-top:4px}.check-row.standalone{border-top:0;padding:0}.check-row input[type="checkbox"]{position:absolute;opacity:0;width:0;height:0}.check-box{flex:none;width:20px;height:20px;margin-top:0;border-radius:5px;border:1.5px solid var(--line-2);background:var(--card);display:grid;place-items:center;transition:background 120ms ease,border-color 120ms ease}.check-box::after{content:"";width:9px;height:9px;border-radius:2px;background:var(--on-accent);transform:scale(0);transition:transform 130ms cubic-bezier(.3,1.4,.5,1);clip-path:polygon(0 40%,38% 40%,38% 0,62% 0,62% 40%,100% 40%,100% 64%,62% 64%,62% 100%,38% 100%,38% 64%,0 64%)}.check-row input:checked + .check-box{border-color:var(--accent);background:var(--accent)}.check-row input:checked + .check-box::after{transform:scale(1)}.check-row input:focus-visible + .check-box{box-shadow:0 0 0 3px var(--accent-soft)}.check-text{font-size:14px;color:var(--ink-soft)}.check-text strong{color:var(--ink);font-weight:600}.check-text .ct-hint{display:block;color:var(--dim);font-size:12.5px;margin-top:2px}.subcard{margin-top:16px;padding:16px 18px;border-radius:var(--r-md);background:var(--card-2);border:1px solid var(--line)}.grid-2{display:grid;grid-template-columns:1fr 1fr;gap:16px}@media (max-width:560px){.grid-2{grid-template-columns:1fr}}.divider{border:0;border-top:1px solid var(--line);margin:20px 0}.note{display:flex;gap:11px;align-items:flex-start;max-width:72ch;margin:16px 0 0;padding:12px 14px;background:var(--card-2);border:1px solid var(--line);border-left:2px solid var(--accent);border-radius:var(--r-sm);font-size:13.5px;color:var(--mute);text-wrap:pretty}.note.warn{border-left-color:var(--warn)}.note.plain{border-left-color:var(--line-2)}.note .note-k{flex:none;font-family:var(--mono);font-size:10.5px;letter-spacing:0.05em;text-transform:uppercase;color:var(--accent-d);margin-top:3px}.note.warn .note-k{color:var(--warn)}.note.plain .note-k{color:var(--dim)}.note strong{color:var(--ink);font-weight:600}.btn{font:inherit;font-weight:600;font-size:13.5px;display:inline-flex;align-items:center;gap:8px;padding:9px 15px;border-radius:var(--r-md);cursor:pointer;border:1px solid var(--line-2);background:var(--card);color:var(--ink);transition:background 120ms ease,border-color 120ms ease,filter 120ms ease,transform 80ms ease}.btn:hover{background:var(--card-2)}.btn:active{transform:translateY(1px)}.btn:disabled{opacity:.6;cursor:default}.btn .gl{width:12px;height:12px;flex:none;border-radius:2px;background:var(--accent)}.btn-accent{background:var(--accent);border-color:var(--accent-d);color:var(--on-accent)}.btn-accent .gl{background:var(--on-accent)}.btn-accent:hover{filter:brightness(1.05);background:var(--accent)}.btn-danger{color:var(--err);border-color:color-mix(in oklab,var(--err) 36%,var(--line-2))}.btn-danger:hover{background:color-mix(in oklab,var(--err) 8%,var(--card))}.btn-lg{padding:11px 20px;font-size:14px}.crt{background:var(--crt-bg);border:1px solid var(--crt-line);border-radius:var(--r-md);position:relative;overflow:hidden;font-family:var(--mono);box-shadow:inset 0 0 24px rgba(0,0,0,.55),inset 0 0 3px var(--crt-glow)}.crt::after{content:"";position:absolute;inset:0;pointer-events:none;background:repeating-linear-gradient(0deg,rgba(0,0,0,.14) 0 1px,transparent 1px 3px)}.oled-preview{max-width:100%;margin-bottom:18px;padding:14px 15px}.oled-pv-head{display:flex;align-items:center;justify-content:space-between;gap:12px;margin-bottom:12px;position:relative;z-index:1}.oled-pv-head .ttl{color:var(--crt-fg);font-size:12.5px;text-shadow:0 0 6px var(--crt-glow)}.oled-pv-head .meta{color:var(--crt-dim);font-size:11px}.oled-stage{position:relative;z-index:1;width:100%;max-width:384px;margin:0 auto;aspect-ratio:128 / 64}.oled-stage canvas{display:block;width:100%;height:100%;image-rendering:pixelated;image-rendering:crisp-edges;background:#060d09;border:1px solid var(--crt-line);border-radius:4px}[data-accent="amber"] .oled-stage canvas{background:#0c0803}.chip-tray{display:flex;flex-wrap:wrap;gap:7px;margin:2px 0 14px;padding:11px 12px;border:1px solid var(--line);border-radius:var(--r-md);background:var(--card-2);min-height:46px}.chip-empty{font-family:var(--mono);font-size:12px;color:var(--dim)}.chip{display:inline-flex;align-items:center;gap:7px;padding:5px 6px 5px 10px;border:1px solid var(--line-2);border-radius:999px;background:var(--card);cursor:grab;font-size:13px;color:var(--ink-soft);user-select:none;transition:border-color 120ms ease,background 120ms ease,box-shadow 120ms ease}.chip:hover{border-color:var(--accent-line)}.chip.sel{border-color:var(--accent);box-shadow:0 0 0 3px var(--accent-soft);background:var(--accent-soft)}.chip .cn{font-weight:600;color:var(--ink)}.chip .cb{font-family:var(--mono);font-size:10.5px;letter-spacing:0.03em;color:var(--dim);background:var(--paper-2);border:1px solid var(--line);border-radius:999px}.chip .cb{padding:1px 7px}.chip.placed .cb{color:var(--accent-d);background:var(--accent-soft);border-color:var(--accent-line)}.ota-drop{border:1.5px dashed var(--line-2);border-radius:var(--r-md);padding:26px 20px;text-align:center;background:var(--card-2);transition:border-color 120ms ease,background 120ms ease}.ota-drop.drag{border-color:var(--accent);background:var(--accent-soft)}.ota-drop .px{width:22px;height:22px;margin:0 auto 10px;background:var(--accent)}.ota-drop .big{font-weight:600;color:var(--ink);font-size:15px}.ota-drop .small{color:var(--dim);font-size:13px;margin-top:4px}.ota-drop .browse{color:var(--accent-d);text-decoration:underline;text-underline-offset:2px;cursor:pointer;border:0;background:0;font:inherit}.ota-progress{margin-top:16px;display:none}.ota-progress.show{display:block}.ota-bar{height:10px;border-radius:999px;background:var(--inset);border:1px solid var(--line);overflow:hidden}.ota-bar>i{display:block;height:100%;width:0%;background:var(--accent);transition:width 240ms ease}.ota-pct{font-family:var(--mono);font-size:12px;color:var(--mute);margin-top:7px}.save-bar{position:fixed;left:0;right:0;bottom:0;z-index:40;background:color-mix(in oklab,var(--paper) 88%,transparent);backdrop-filter:blur(10px) saturate(1.1);border-top:1px solid var(--line)}.save-bar-inner{padding:12px 40px 12px calc(var(--sidebar-w) + 40px);display:flex;align-items:center;gap:14px;max-width:100%}.save-meta{font-family:var(--mono);font-size:12px;color:var(--dim);margin-right:auto;display:flex;align-items:center;gap:8px}.save-meta .dot{width:7px;height:7px;border-radius:999px;background:var(--warn);box-shadow:0 0 0 3px color-mix(in oklab,var(--warn) 18%,transparent)}.save-meta.clean .dot{background:var(--ok);box-shadow:0 0 0 3px var(--accent-soft)}@media (max-width:880px){.topbar{padding:0 12px;gap:10px}.hamburger{display:inline-flex}.tb-sep,.tb-crumb{display:none}.acc-pick .lab{display:none}.workspace{grid-template-columns:1fr}.sidebar{position:fixed;top:var(--topbar-h);left:0;width:min(280px,84vw);height:calc(100vh - var(--topbar-h));height:calc(100dvh - var(--topbar-h));overflow-y:auto;z-index:46;border-right:1px solid var(--line);border-bottom:0;box-shadow:var(--shadow-pop);transform:translateX(-102%);transition:transform 220ms ease}html.nav-open .sidebar{transform:none}.nav-scrim{display:block;position:fixed;left:0;right:0;top:var(--topbar-h);bottom:0;z-index:45;background:rgba(20,16,8,0.42);opacity:0;visibility:hidden;transition:opacity 200ms ease,visibility 200ms ease}html.nav-open .nav-scrim{opacity:1;visibility:visible}.content{padding:24px 18px 130px}.save-bar-inner{padding:11px 16px}.save-meta .txt{display:none}}@media (max-width:560px){.page-h1{font-size:22px}.card{padding:18px 16px}.page-actions .btn{flex:1;justify-content:center}}@media (max-width:410px){.topbar{gap:8px;padding:0 10px}.tb-brand{gap:7px}.tb-right{gap:8px}.mode-toggle button{padding:5px 9px;font-size:11px}.acc-sw{width:20px;height:20px}}@media (max-width:480px){.tb-name{display:none}.acc-pick{gap:4px}.mode-toggle button{font-size:0;gap:0;padding:6px 8px}}html:not(.cfg-feat) [data-need]{display:none!important}#cfgForm.cfg-wait .page:not([data-page="firmware"]) .card{opacity:.5;pointer-events:none}.save-meta.wait .dot{background:var(--dim);box-shadow:none}.save-meta.err{color:var(--err)}.save-meta.err .dot{background:var(--err);box-shadow:0 0 0 3px color-mix(in oklab,var(--err) 18%,transparent)}.save-meta.err .txt{display:inline}.tb-upd{cursor:pointer;color:var(--on-accent)!important;background:var(--accent)!important;border-color:var(--accent-d)!important;font:inherit;font-family:var(--mono);font-size:11px}.nav-item .tb-upd{font-size:9.5px}.tb-upd[hidden]{display:none!important})CSS";

// ============================================================================
//  PORTAL_JS - served from /portal.js. Fills the page from /api/portal, and
//  loads panel.css and panel.js where the build has a Panel group.
// ============================================================================
static const char PORTAL_JS[] PROGMEM = R"JS(
// One request to the panel at a time. Measured over the cable 2026-09-22:
// one portal visit issued 48 requests, many of them at once, and every one
// waiting its turn in the panel's synchronous server holds Wi-Fi receive
// buffers from the DMA-capable pool (1,626 B each, caps 0x80c) - the pool
// went 11,252 -> 1,588 B largest in a single step and the radio lost the
// link. The browser cannot be told to open fewer connections, so every
// same-origin fetch goes through this queue: one on the wire, the body read
// to the end before the next starts, a GET already waiting shared rather
// than queued twice (the pollers), and a 503 - the panel saying "not now" -
// retried after its Retry-After instead of surfacing as an error.
(function () {
'use strict';
var F = window.fetch.bind(window), q = [], busy = false, waiting = {};
function same(u) { try { return new URL(u, location.href).origin === location.origin; } catch (e) { return true; } }
function copy(b, r) { return new Response(b.byteLength ? b : null, { status: r.status, statusText: r.statusText, headers: r.headers }); }
function next() {
 if (busy || !q.length) return;
 busy = true;
 var j = q.shift();
 if (j.key) delete waiting[j.key];
 var ac = (!j.init.signal && window.AbortController) ? new AbortController() : null;
 var init = ac ? Object.assign({}, j.init, { signal: ac.signal }) : j.init;
 var t = ac && j.key ? setTimeout(function () { ac.abort(); }, 15000) : 0;
 F(j.url, init).then(function (r) {
  return r.arrayBuffer().then(function (b) {
   if (r.status === 503 && j.tries < 3) {
    var s = parseInt(r.headers.get('Retry-After') || '1', 10) || 1;
    j.tries++;
    setTimeout(function () { q.unshift(j); next(); }, s * 1000);
    return;
   }
   j.ok.forEach(function (f) { f(copy(b, r)); });
  });
 }).catch(function (e) { j.bad.forEach(function (f) { f(e); }); })
   .then(function () { if (t) clearTimeout(t); busy = false; next(); });
}
window.fetch = function (url, init) {
 init = init || {};
 var u = (url && url.url) || String(url);
 if (!same(u)) return F(url, init);
 var get = !init.method || String(init.method).toUpperCase() === 'GET';
 var key = get ? u : '';
 return new Promise(function (ok, bad) {
  var w = key && waiting[key];
  if (w) { w.ok.push(ok); w.bad.push(bad); return; }
  var j = { url: url, init: init, key: key, tries: 0, ok: [ok], bad: [bad] };
  if (key) waiting[key] = j;
  q.push(j);
  next();
 });
};
})();
(function () {
'use strict';
var $  = function (s, r) { return (r || document).querySelector(s); };
var $$ = function (s, r) { return Array.prototype.slice.call((r || document).querySelectorAll(s)); };
var navToggle = $('#navToggle'), navScrim = $('#navScrim');
function setNav(open) {
document.documentElement.classList.toggle('nav-open', open);
if (navToggle) navToggle.setAttribute('aria-expanded', open ? 'true' : 'false');
}
function closeNav() { setNav(false); }
if (navToggle) navToggle.addEventListener('click', function () { setNav(!document.documentElement.classList.contains('nav-open')); });
if (navScrim) navScrim.addEventListener('click', closeNav);
document.addEventListener('keydown', function (e) { if (e.key === 'Escape') closeNav(); });
var navItems = $$('.nav-item');
var pages = $$('.page');
var crumb = $('#crumb');
function showPage(key, quiet) {
pages.forEach(function (p) { p.classList.toggle('active', p.dataset.page === key); });
navItems.forEach(function (n) { n.classList.toggle('active', n.dataset.nav === key); });
var active = navItems.filter(function (n) { return n.dataset.nav === key; })[0];
if (active && crumb) crumb.textContent = (active.firstChild ? active.firstChild.textContent : active.textContent).trim();
if (quiet) return;   // a fallback, not the reader's choice: nothing to remember
window.scrollTo(0, 0);
closeNav();
try { localStorage.setItem('soled_section', key); } catch (e) {}
}
navItems.forEach(function (n) { if (n.dataset.nav) n.addEventListener('click', function () {
 if (window.loadPanelAssets) window.loadPanelAssets();   // going anywhere means the first burst is over
 showPage(n.dataset.nav);
}); });
try { var s = localStorage.getItem('soled_section'); if (s && $('[data-page="' + s + '"]')) showPage(s); } catch (e) {}
var accSw = $$('.acc-sw');
function setAccent(acc) {
document.documentElement.setAttribute('data-accent', acc);
accSw.forEach(function (b) { b.classList.toggle('on', b.dataset.acc === acc); });
try { localStorage.setItem('soled_accent', acc); } catch (e) {}
}
accSw.forEach(function (b) { b.addEventListener('click', function () { setAccent(b.dataset.acc); }); });
try { var a = localStorage.getItem('soled_accent'); if (a) setAccent(a); } catch (e) {}
var modeBtns = $$('.mode-toggle button');
function setMode(mode) {
document.documentElement.setAttribute('data-mode', mode);
modeBtns.forEach(function (b) { b.classList.toggle('on', b.dataset.mode === mode); });
var meta = $('meta[name="theme-color"]'); if (meta) meta.setAttribute('content', mode === 'dark' ? '#161512' : '#f4f0e7');
try { localStorage.setItem('soled_mode', mode); } catch (e) {}
}
modeBtns.forEach(function (b) { b.addEventListener('click', function () { setMode(b.dataset.mode); }); });
try { var m = localStorage.getItem('soled_mode'); if (m) setMode(m); } catch (e) {}
var saveMeta = $('#saveMeta');
var loaded = false;   // true once /api/portal has filled the form (loadValues)
function markDirty() { if (loaded && saveMeta) { saveMeta.classList.remove('clean'); $('.txt', saveMeta).textContent = 'Unsaved changes'; } }
function markClean(txt) { if (saveMeta) { saveMeta.className = 'save-meta clean'; $('.txt', saveMeta).textContent = txt || 'All saved'; } }
var form = $('#cfgForm');
form.addEventListener('input', markDirty);
form.addEventListener('change', markDirty);
function fmtRange(inp) {
var span = $('.range-val[data-for="' + inp.id + '"]');
if (!span) return;
var suf = inp.dataset.suffix || '';
if (inp.dataset.pct) { span.textContent = Math.round((inp.value / 255) * 100) + '%'; return; }
var div = parseFloat(inp.dataset.div || '1');
var fixed = parseInt(inp.dataset.fixed || '0', 10);
span.textContent = (inp.value / div).toFixed(fixed) + suf;
}
$$('input[type="range"]').forEach(function (inp) { inp.addEventListener('input', function () { fmtRange(inp); }); });
function toggle(el, on) { if (el) el.style.display = on ? '' : 'none'; }
var syncs = [];   // what shows or hides with a value: run again once the values are in
var ncOn = $('#ncOn');
function ncCall(b) {
return fetch('/api/night', b ? { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(b) } : {}).then(function (r) { return r.json(); }).then(function (d) {
if (!d.success) throw new Error(d.error);
ncOn.checked = d.on; $('#ncFrom').value = d.from; $('#ncTo').value = d.to; $('#ncLevel').value = d.level; $('#ncDark').checked = d.dark;
if (b) $('#ncNote').textContent = d.trying ? 'On the panel for a minute.' : 'Kept.';
}).catch(function (e) { $('#ncNote').textContent = 'Not kept: ' + e.message; });
}
if (ncOn) {
ncOn.addEventListener('change', function () { ncCall({ on: ncOn.checked }); });
$('#ncDark').addEventListener('change', function () { ncCall({ dark: this.checked }); });
$('#ncLevel').addEventListener('change', function () { ncCall({ level: +this.value }); });
['#ncFrom', '#ncTo'].forEach(function (q) { $(q).addEventListener('change', function () { if (this.value) ncCall(q === '#ncFrom' ? { from: this.value } : { to: this.value }); }); });
$('#ncTry').addEventListener('click', function () { ncCall({ 'try': true }); });
ncCall();
}
var nightChk = $('#enableScheduledDimming');
if (nightChk) { var fn = function () { toggle($('#nightFields'), nightChk.checked); }; nightChk.addEventListener('change', fn); syncs.push(fn); }
var offChk = $('#enableScheduledOff');
if (offChk) { var fo = function () { toggle($('#offFields'), offChk.checked); }; offChk.addEventListener('change', fo); syncs.push(fo); }
var ambChk = $('#ambientEnabled');
if (ambChk) { var fa = function () { toggle($('#ambientFields'), ambChk.checked); }; ambChk.addEventListener('change', fa); syncs.push(fa); }
function ambCall(path, okMsg) {
fetch(path).then(function (r) { return r.json(); })
.then(function (d) { var s = $('#ambRunStatus'); if (s) s.textContent = d.success ? okMsg : (d.error || 'unknown'); })
.catch(function () { var s = $('#ambRunStatus'); if (s) s.textContent = 'Request failed - is the device reachable?'; });
}
var ambStart = $('#ambStartBtn');
if (ambStart) ambStart.addEventListener('click', function () { ambCall('/api/mode/ambient', 'The clip is playing. Stop brings the clock back.'); });
var ambStop = $('#ambStopBtn');
if (ambStop) ambStop.addEventListener('click', function () { ambCall('/api/mode/auto', 'The clock is back.'); });
var animSel = $('#ambientCustomFile');
var animUsable = false;
function animStatus(t) { var s = $('#animStatus'); if (s) s.textContent = t; }
function animRefresh() {
if (!animSel) return;
fetch('/api/anim/list').then(function (r) { return r.json(); }).then(function (d) {
animUsable = !!d.usable;
if (!d.usable) { animStatus(d.reason || 'Storage unavailable'); return; }
var cur = animSel.dataset.cur || '';
animSel.innerHTML = '';
var none = document.createElement('option'); none.value = ''; none.textContent = '- none -'; animSel.appendChild(none);
if (/^sd:/.test(cur)) { var fromCard = document.createElement('option'); fromCard.value = cur; fromCard.textContent = cur.slice(3) + ', SD'; fromCard.selected = true; animSel.appendChild(fromCard); }   // a film from the card: kept, not lost on Save
(d.anims || []).forEach(function (a) {
var o = document.createElement('option'); o.value = a.name;
o.textContent = a.name + ' (' + a.frames + ' frames, ' + Math.round(a.bytes / 1024) + ' KiB)';
if (a.name === cur) o.selected = true;
animSel.appendChild(o);
});
animStatus(Math.round(d.free / 1024) + ' KiB free. Upload budget: ' + Math.floor(d.maxUploadBytes / 1024) + ' KiB, up to ' + Math.min(360, d.maxFrames) + ' frames. tools/gif2pca.py makes a .pca of a GIF.');
}).catch(function () { animStatus('Cannot read animation storage. Retry after checking the connection.'); });
}
var vizStyleSel = $('#vizStyle'), vizClassicC = $('#vizClassicColors'), vizScopeO = $('#vizScopeOptions'), vizOptCard = $('#vizOptionsCard');
function syncVizPanels() {
var v = vizStyleSel ? vizStyleSel.value : '0';
if (vizClassicC) vizClassicC.style.display = (v === '0') ? '' : 'none';
if (vizScopeO) vizScopeO.style.display = (v === '6') ? '' : 'none';
if (vizOptCard) vizOptCard.style.display = (v === '0' || v === '6') ? '' : 'none';
}
if (vizStyleSel) vizStyleSel.addEventListener('change', syncVizPanels);
syncs.push(syncVizPanels);
var animUp = $('#animUploadBtn');
if (animUp) animUp.addEventListener('click', function () {
var fi = $('#animFile');
if (!fi || !fi.files.length) { animStatus('Choose a .pca file first (made by tools/gif2pca.py).'); return; }
var fd = new FormData(); fd.append('anim', fi.files[0]);
animStatus('Uploading...');
fetch('/api/anim/upload', { method: 'POST', body: fd }).then(function (r) { return r.json(); }).then(function (d) {
if (d.success) { if (animSel) animSel.dataset.cur = d.name; animStatus('Uploaded ' + d.name + '. Select it and Save.'); animRefresh(); }
else animStatus('Upload failed: ' + (d.error || 'unknown'));
}).catch(function () { animStatus('Upload failed - device unreachable?'); });
});
var animDel = $('#animDeleteBtn');
if (animDel) animDel.addEventListener('click', function () {
if (!animSel || !animSel.value) { animStatus('Select an animation to delete.'); return; }
fetch('/api/anim/delete?name=' + encodeURIComponent(animSel.value), { method: 'POST' }).then(function (r) { return r.json(); })
.then(function () { animStatus('Deleted.'); animRefresh(); }).catch(function () {});
});
function vizCall(path, okMsg) {
fetch(path).then(function (r) { return r.json(); })
.then(function () { var s = $('#vizRunStatus'); if (s) s.textContent = okMsg; })
.catch(function () { var s = $('#vizRunStatus'); if (s) s.textContent = 'Request failed - is the device reachable?'; });
}
var vizStart = $('#vizStartBtn');
if (vizStart) vizStart.addEventListener('click', function () { vizCall('/api/mode/viz', 'Visualizer running. Start the companion audio stream if the panel says no audio data.'); });
var vizStop = $('#vizStopBtn');
if (vizStop) vizStop.addEventListener('click', function () { vizCall('/api/mode/auto', 'Back to normal mode.'); });
var staticSel = $('#useStaticIP');
if (staticSel) { var fs = function () { toggle($('#staticFields'), staticSel.value === '1'); }; staticSel.addEventListener('change', fs); syncs.push(fs); }
var STYLE_PANELS = { '0':'marioSettings','3':'spaceSettings','4':'spaceSettings','5':'pongSettings','6':'pacmanSettings','7':'snakeSettings','8':'tetrisSettings','10':'asteroidsSettings','11':'dinoSettings','12':'matrixSettings','14':'weatherSettings','16':'tronSettings' };
var ALL_PANELS = ['marioSettings','spaceSettings','pongSettings','pacmanSettings','snakeSettings','tetrisSettings','asteroidsSettings','dinoSettings','matrixSettings','weatherSettings','tronSettings'];
var clockStyle = $('#clockStyle');
function syncClockPanels() {
ALL_PANELS.forEach(function (id) {
var el = document.getElementById(id); if (el) el.style.display = 'none';
var c = document.getElementById(id + 'Colors'); if (c) c.style.display = 'none';
});
var dcs = document.querySelectorAll('.digitc');
for (var i = 0; i < dcs.length; i++) dcs[i].style.display = 'none';
var show = STYLE_PANELS[clockStyle.value];
if (show) {
var e = document.getElementById(show); if (e) e.style.display = '';
var c = document.getElementById(show + 'Colors'); if (c) c.style.display = '';
}
var dc = document.querySelector('.digitc[data-ds="' + clockStyle.value + '"]');
if (dc) dc.style.display = '';
}
if (clockStyle) { clockStyle.addEventListener('change', syncClockPanels); syncs.push(syncClockPanels); }
var wgBtn = $('#weatherGeoBtn');
if (wgBtn) wgBtn.addEventListener('click', function () {
var q = $('#weatherCity').value.trim(); if (!q) return;
var st = $('#weatherGeoStatus'); st.textContent = 'Searching...';
fetch('https://geocoding-api.open-meteo.com/v1/search?count=1&name=' + encodeURIComponent(q))
.then(function (r) { return r.json(); })
.then(function (d) {
if (d.results && d.results.length) {
var g = d.results[0];
$('#weatherLat').value = g.latitude.toFixed(4);
$('#weatherLon').value = g.longitude.toFixed(4);
st.textContent = 'Found: ' + g.name + (g.admin1 ? ', ' + g.admin1 : '') + (g.country ? ', ' + g.country : '');
} else { st.textContent = 'No match found. Try a bigger nearby city.'; }
})
.catch(function () { st.textContent = 'Lookup failed (no internet?). Enter coordinates manually.'; });
});
var dn = $('#deviceName');
if (dn) dn.addEventListener('input', function () {
var v = dn.value.toLowerCase() || 'pixelclock';
var hp = $('#hostPreview'); if (hp) hp.textContent = v;
var sh = $('#srHost'); if (sh) sh.textContent = v;
});
function esc(s) { return String(s == null ? '' : s).replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;').replace(/"/g, '&quot;'); }
form.addEventListener('submit', function (e) {
e.preventDefault();
if (!loaded) return;   // never from a half-loaded form; Save stays disabled until then
var btn = $('#saveBtn'); var orig = btn.textContent;
btn.disabled = true; btn.textContent = 'Saving...';
var body = new URLSearchParams(new FormData(form));
fetch('/save', { method: 'POST', headers: { 'Content-Type': 'application/x-www-form-urlencoded' }, body: body })
.then(function (r) { return r.json(); })
.then(function (d) {
btn.disabled = false; btn.textContent = orig;
if (d.success) {
markClean('Saved');
if (d.networkChanged) {
alert('Network settings changed. The device is restarting - you may need to reconnect at the new IP address.');
setTimeout(function () { window.location.href = '/'; }, 3000);
}
} else { alert('Error saving settings.'); }
})
.catch(function (err) { btn.disabled = false; btn.textContent = orig; alert('Error saving settings: ' + err); });
});
$('#resetBtn').addEventListener('click', function () {
if (!confirm('Have you exported a backup of your settings?\n\nUse "Export config" first if not.\n\nOK to continue with factory reset, Cancel to go back.')) return;
if (!confirm('ARE YOU SURE?\n\nThis permanently erases ALL settings:\n- WiFi credentials\n- Display & clock config\n- Network settings\n\nThe device restarts into AP setup mode. This cannot be undone.')) return;
fetch('/reset', { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify({ confirm: 'factory-reset' }) })
.then(function (r) { return r.text().then(function (t) { if (!r.ok) throw new Error(t || ('HTTP ' + r.status)); document.open(); document.write(t); document.close(); }); })
.catch(function (err) { alert('Factory reset refused: ' + err.message); });
});
$('#exportBtn').addEventListener('click', function () {
fetch('/api/export').then(function (r) { return r.json(); }).then(function (data) {
var blob = new Blob([JSON.stringify(data, null, 2)], { type: 'application/json' });
var url = URL.createObjectURL(blob);
var a = document.createElement('a'); a.href = url; a.download = 'animatedpixelclock-config.json';
document.body.appendChild(a); a.click(); document.body.removeChild(a); URL.revokeObjectURL(url);
}).catch(function (err) { alert('Error exporting configuration: ' + err); });
});
var ntpBtn = $('#ntpTestBtn');
if (ntpBtn) ntpBtn.addEventListener('click', function () {
var res = $('#ntpTestResult');
function esc(x) { return String(x).replace(/[&<>"]/g, function (c) { return { '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' }[c]; }); }
var jobs = [{ label: 'Primary', srv: ($('#ntpServer1').value || '').trim() || 'pool.ntp.org' }];
var sec = ($('#ntpServer2').value || '').trim();
if (sec) jobs.push({ label: 'Secondary', srv: sec });
var lines = [];
ntpBtn.disabled = true; res.style.color = ''; res.textContent = 'Testing...';
function run(i) {
if (i >= jobs.length) { res.innerHTML = lines.join('<br>'); ntpBtn.disabled = false; return; }
var j = jobs[i];
fetch('/api/ntptest?server=' + encodeURIComponent(j.srv)).then(function (r) { return r.json(); }).then(function (d) {
if (d.success) lines.push('<span style="color:#3fb950">OK</span> ' + j.label + ' (' + esc(j.srv) + ') &middot; ' + esc(d.time) + ' UTC');
else lines.push('<span style="color:#f85149">no response</span> ' + j.label + ' (' + esc(j.srv) + ')');
}).catch(function () { lines.push('<span style="color:#f85149">test failed</span> ' + j.label + ' (' + esc(j.srv) + ')'); })
.then(function () { run(i + 1); });
}
run(0);
});
$('#importBtn').addEventListener('click', function () { $('#importFile').click(); });
$('#importFile').addEventListener('change', function (ev) {
var file = ev.target.files[0]; if (!file) return;
var reader = new FileReader();
reader.onload = function (e) {
var cfg;
try { cfg = JSON.parse(e.target.result); } catch (err) { alert('Invalid configuration file: ' + err); return; }
fetch('/api/import', { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(cfg) })
.then(function (r) { return r.json(); })
.then(function (d) {
if (d.success) { alert('Configuration imported. Reloading...'); location.reload(); }
else { alert('Error importing configuration: ' + d.message); }
})
.catch(function (err) { alert('Error importing configuration: ' + err); });
};
reader.readAsText(file);
});
var drop = $('#otaDrop'), otaFile = $('#otaFile');
$('#otaBrowse').addEventListener('click', function () { otaFile.click(); });
otaFile.addEventListener('change', function () { if (otaFile.files[0]) doUpload(otaFile.files[0]); });
['dragenter', 'dragover'].forEach(function (ev) { drop.addEventListener(ev, function (e) { e.preventDefault(); drop.classList.add('drag'); }); });
['dragleave', 'drop'].forEach(function (ev) { drop.addEventListener(ev, function (e) { e.preventDefault(); drop.classList.remove('drag'); }); });
drop.addEventListener('drop', function (e) { var f = e.dataTransfer.files[0]; if (f) doUpload(f); });
// A newer release on the web flasher's GitHub Pages site: its VERSION file and
// the OTA image next to it, which Pages serves to any page (CORS *). Checked
// once a load, quietly - a panel without internet just shows nothing. Only for
// the board the releases are built for (/api/portal "board"). No Referer goes
// with it: the panel's LAN address is nobody else's business.
var FW_LATEST = 'https://nickoscope.github.io/AnimatedPixelClock/firmware/latest/';
var fwNew = null;
function verNum(v) { var m = /^v?(\d+)\.(\d+)\.(\d+)/.exec(v || ''); return m ? [+m[1], +m[2], +m[3]] : null; }
function verNewer(a, b) { for (var i = 0; i < 3; i++) if (a[i] !== b[i]) return a[i] > b[i]; return false; }
function checkFirmwareUpdate(d) {
if (fwNew !== null || d.board !== 'waveshare') return;
fwNew = false;
fetch(FW_LATEST + 'VERSION', { cache: 'no-store', referrerPolicy: 'no-referrer' }).then(function (r) { if (!r.ok) throw new Error(); return r.text(); }).then(function (t) {
var latest = t.trim(), have = verNum(d.ver), want = verNum(latest);
if (/-/.test(latest)) return;   // a pre-release is not offered: its file and tag carry the suffix
if (!have || !want || !verNewer(want, have)) return;
fwNew = 'v' + want.join('.');
$('#fwNewTag').textContent = fwNew;
$('#fwNewText').textContent = 'Version ' + fwNew + ' is out; this panel runs v' + d.ver + '. Update now downloads it from GitHub and writes it here, the same way as dropping the file below. The panel restarts when it is done; settings and keys stay.';
$('#fwNewNotes').href = 'https://github.com/NickoScope/AnimatedPixelClock/releases/tag/' + fwNew;
$('#fwNewCard').hidden = false;
$('#tbUpd').hidden = false; $('#tbUpd').textContent = fwNew + ' available';
$('#navUpd').hidden = false;
}).catch(function () {});
}
$('#tbUpd').addEventListener('click', function () { showPage('firmware'); });
$('#fwNewBtn').addEventListener('click', function () {
if (!fwNew) return;
if (!confirm('Update the panel to ' + fwNew + ' now?\n\nIt downloads the firmware from GitHub, writes it and restarts. Settings and keys stay.')) return;
var btn = this, name = 'OTA_ONLY_firmware-' + fwNew + '-waveshare.bin';
btn.disabled = true;
var prog = $('#otaProgress'), pct = $('#otaPct');
prog.classList.add('show'); pct.textContent = 'Downloading ' + fwNew + ' from GitHub...';
fetch(FW_LATEST + name, { cache: 'no-store', referrerPolicy: 'no-referrer' }).then(function (r) { if (!r.ok) throw new Error('HTTP ' + r.status); return r.blob(); })
.then(function (b) { doUpload(new File([b], name)); })
.catch(function (err) { btn.disabled = false; pct.textContent = 'Could not download ' + name + ' (' + err.message + '). Get it from the release page and drop it below.'; });
});
function doUpload(file) {
if (!file.name || file.name.slice(-4) !== '.bin') { alert('Please select a valid .bin firmware file.'); return; }
var prog = $('#otaProgress'), fill = $('#otaFill'), pct = $('#otaPct');
prog.classList.add('show'); fill.style.width = '0%'; pct.textContent = 'Uploading ' + file.name + '... 0%';
var xhr = new XMLHttpRequest();
xhr.upload.addEventListener('progress', function (e) {
if (e.lengthComputable) { var p = Math.round((e.loaded / e.total) * 100); fill.style.width = p + '%'; pct.textContent = 'Uploading ' + file.name + '... ' + p + '%'; }
});
xhr.addEventListener('load', function () {
if (xhr.status === 200) { fill.style.width = '100%'; pct.textContent = '✓ Written - rebooting device...'; setTimeout(function () { window.location.href = '/'; }, 8000); }
else { pct.textContent = (xhr.responseText || 'Upload failed - please try again.'); }
});
xhr.addEventListener('error', function () { pct.textContent = 'Upload error - please try again.'; });
var fd = new FormData(); fd.append('firmware', file);
xhr.open('POST', '/update'); xhr.send(fd);
}
function fmtUptime(sec) {
var d = Math.floor(sec / 86400), h = Math.floor((sec % 86400) / 3600), m = Math.floor((sec % 3600) / 60), s = sec % 60;
function p2(n) { return (n < 10 ? '0' : '') + n; }
return (d > 0 ? d + 'd ' : '') + p2(h) + ':' + p2(m) + ':' + p2(s);
}

function updateDiagnostics(d) {
 var reset={1:'Power on',3:'Software restart',4:'Panic',5:'Interrupt watchdog',6:'Task watchdog',7:'Watchdog',9:'Brownout'};
 var lines=['Firmware: '+d.version+' ('+d.build+')','Chip: '+d.chip,'Flash: '+(d.flashBytes/1048576).toFixed(0)+' MiB','Firmware size: '+Math.round(d.firmwareBytes/1024)+' KiB','Free heap: '+Math.round(d.freeHeap/1024)+' KiB','Lowest heap: '+Math.round(d.minFreeHeap/1024)+' KiB','Largest block: '+Math.round(d.largestHeapBlock/1024)+' KiB','Storage: '+Math.round(d.animationFreeBytes/1024)+' / '+Math.round(d.animationStorageBytes/1024)+' KiB free','Reset: '+(reset[d.resetReason]||d.resetReason),'Time synced: '+(d.ntpSynced?'yes':'no'),'Animation: '+(d.animationPlaying?'playing':'idle')];
 if(d.animationFailureCode)lines.push('Playback error code: '+d.animationFailureCode);
 if(d.lastAnimationError)lines.push('Last upload error: '+d.lastAnimationError);
 if(d.weatherValid)lines.push('Weather age: '+d.weatherAgeSeconds+'s');
 if(d.rtc)lines.push('Clock chip: '+(!d.rtc.there?'not found':(d.rtc.valid?'has the time':'no time yet')+(d.rtc.gaveTime?', gave it at the start':'')+(d.rtc.aheadMs!=null?', '+d.rtc.aheadMs+' ms off the network':'')+', correction '+d.rtc.correction));
 if(d.climate)lines.push('Indoor sensor: '+d.climate.state+(typeof d.climate.tempC==='number'?', '+d.climate.tempC.toFixed(1)+' C, '+Math.round(d.climate.humidity)+' %RH':'')+', CRC errors '+d.climate.crcErrors+', I2C errors '+d.climate.i2cErrors);
 $('#diagnosticsText').textContent=lines.join('\n');
}

// The log over the network (src/debug/dbg_log.h). The cursor is the panel's own
// byte count: we ask for what follows what we last saw, so a quiet panel answers
// a few bytes. X-Log-From tells us where the answer really starts - larger than
// we asked means the panel dropped lines while we were away, and that is shown
// rather than hidden.
var logCursor = 0, logFollowing = false, logTimer = 0;
function logFetch(){
 return fetch('/api/log?since='+logCursor).then(function(r){
  var on = r.headers.get('X-Log-On') === '1';
  var from = parseInt(r.headers.get('X-Log-From')||'0',10);
  var seq = parseInt(r.headers.get('X-Log-Seq')||'0',10);
  var dropped = parseInt(r.headers.get('X-Log-Dropped')||'0',10);
  var bytes = parseInt(r.headers.get('X-Log-Bytes')||'0',10);
  return r.text().then(function(txt){
   var el = $('#logText'), meta = $('#logMeta');
   if(!on){ el.textContent='Log is off.'; meta.textContent=''; logCursor=0; return; }
   if(from > logCursor && logCursor) el.textContent += '\n--- ' + (from-logCursor) + ' bytes missed ---\n';
   if(logCursor === 0) el.textContent = txt; else el.textContent += txt;
   // In bytes, from the panel - txt.length counts UTF-16 units and would drift
   // on the first non-ASCII byte, and a slice can cut a character in two.
   logCursor = from + bytes;
   if(el.textContent.length > 200000) el.textContent = el.textContent.slice(-100000);
   el.scrollTop = el.scrollHeight;
   meta.textContent = seq + ' bytes logged' + (dropped ? ', ' + dropped + ' dropped to make room' : '') + '.';
   // A read is capped, so a burst arrives over several of them. Drain it now
   // rather than a kilobyte every two seconds, which a real burst outruns.
   if (bytes && seq - logCursor > 0) return logFetch();
  });
 }).catch(function(e){
  var meta = $('#logMeta');
  if (meta) meta.textContent = 'The panel did not answer (' + e + ').';
 });
}
function logSetFollow(on){
 logFollowing = on;
 var b = $('#logFollow'); if(b) b.textContent = on ? 'Stop' : 'Follow';
 if(logTimer){ clearInterval(logTimer); logTimer = 0; }
 if(on){ logFetch(); logTimer = setInterval(logFetch, 2000); }
}
function logInit(){
 var sw = $('#logOn'); if(!sw) return;
 sw.addEventListener('change', function(){
  fetch('/api/log?on=' + (sw.checked ? '1' : '0')).then(function(){
   logCursor = 0; $('#logText').textContent = sw.checked ? '' : 'Log is off.';
   if(!sw.checked) logSetFollow(false); else logFetch();
  }).catch(function(e){
   // The panel did not take it: put the switch back rather than lie about it.
   sw.checked = !sw.checked;
   var meta = $('#logMeta'); if (meta) meta.textContent = 'The panel did not answer (' + e + ').';
  });
 });
 var f = $('#logFollow'), c = $('#logClear');
 if (f) f.addEventListener('click', function(){ logSetFollow(!logFollowing); });
 if (c) c.addEventListener('click', function(){
  fetch('/api/log?clear=1').then(function(){ logCursor = 0; $('#logText').textContent = ''; return logFetch(); })
   .catch(function(e){ var m = $('#logMeta'); if (m) m.textContent = 'The panel did not answer (' + e + ').'; });
 });
}

function climateStatus(c) {
var tag = $('#climateTag'), now = $('#climateNow');
if (!c || !tag || !now) return;
tag.textContent = c.idle ? c.state + ', idle' : c.state;
if (typeof c.tempC === 'number') now.textContent = (c.idle ? 'Not reading now: nothing on screen shows it and Home Assistant is off. Last: ' : 'Now ') + c.tempC.toFixed(1) + ' \u00b0C and ' + Math.round(c.humidity) + ' %RH; the sensor itself reads ' + c.sensorTempC.toFixed(1) + ' \u00b0C and ' + Math.round(c.sensorHumidity) + ' %RH (' + c.ageS + ' s ago).';
else now.textContent = c.state === 'absent' ? 'No SHTC3 answered on the I2C bus.' : c.state === 'off' ? 'Not reading.' : c.idle ? 'Not reading now: nothing on screen shows it and Home Assistant is off.' : 'Looking for the sensor.';
}
// The Remote card: sixteen rows from GET /api/ir, which every /api/ir/* route
// also answers with, so each click redraws from the reply it gets.
var irPages = null, irLearnTimer = 0;
function irEsc(s) { return String(s).replace(/[&<>"]/g, function (c) { return {'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;'}[c]; }); }
function irCall(path, post) {
return fetch(path, post ? { method: 'POST' } : { cache: 'no-store' }).then(function (r) { return r.json(); }).then(function (d) {
if (d && d.buttons) irRender(d); else if (d && d.error) { var n = $('#irNow'); if (n) n.textContent = d.error; }
return d;
}).catch(function (e) { var n = $('#irNow'); if (n) n.textContent = 'The panel did not answer (' + e + ').'; });
}
function irLoad() {
var t = $('#irTable'); if (!t) return;       // no Remote card in this build: nothing to ask for
var pages = irPages ? Promise.resolve(irPages) : fetch('/api/panel').then(function (r) { return r.json(); })
.then(function (p) { irPages = (p.pages || []).filter(function (x) { return x.name || x.key !== 'lua'; }).map(function (x) { return { i: x.i, name: x.name || x.key }; }); return irPages; })
.catch(function () { irPages = []; return irPages; });
pages.then(function () { return irCall('/api/ir'); });
}
function irRender(d) {
irKeys = {}; (d.buttons || []).forEach(function (b) { irKeys[b.n] = b.key; });
irStatus(d);
var t = $('#irTable'); if (!t) return;
var groups = {}, order = [];
(d.functions || []).forEach(function (f) { if (!groups[f.group]) { groups[f.group] = []; order.push(f.group); } groups[f.group].push(f); });
var html = '';
(d.buttons || []).forEach(function (b) {
var opts = order.map(function (g) {
return '<optgroup label="' + irEsc(g) + '">' + groups[g].map(function (f) {
return '<option value="' + irEsc(f.name) + '"' + (f.name === b.fn ? ' selected' : '') + '>' + irEsc(f.label) + '</option>';
}).join('') + '</optgroup>';
}).join('');
var pageSel = '';
if (b.fn === 'page') {
pageSel = '<select class="ir-page" data-btn="' + b.n + '">' + (irPages || []).map(function (p) {
return '<option value="' + p.i + '"' + (p.i === b.page ? ' selected' : '') + '>' + p.i + ' ' + irEsc(p.name) + '</option>';
}).join('') + '</select>';
}
var learning = d.learning === b.n;
var code = learning ? 'press it on the remote…' : (b.bound ? irEsc(b.proto + ' ' + b.code) : 'not learned');
html += '<div class="ir-row" style="display:flex;gap:8px;align-items:center;flex-wrap:wrap;padding:6px 0;border-top:1px solid var(--line-soft)">' +
'<strong style="width:7.5em">' + irEsc(b.key || b.n) + '</strong>' +
(b.held ? '<span class="ir-code" style="min-width:11em;font-size:12px;color:var(--dim)">no code of its own</span>' :
'<button type="button" class="btn ir-learn" data-btn="' + b.n + '"' + (learning ? ' disabled' : '') + '>Learn</button>' +
'<span class="ir-code" style="min-width:11em;font-family:var(--mono);font-size:12px;color:var(--dim)">' + code + '</span>') +
'<select class="ir-fn" data-btn="' + b.n + '" style="max-width:15em">' + opts + '</select>' + pageSel +
'<button type="button" class="btn ir-test" data-btn="' + b.n + '">Test</button>' +
'<span style="font-size:12px;color:var(--dim)">' + b.hits + ' presses</span></div>';
});
t.innerHTML = html;
$$('.ir-learn', t).forEach(function (el) { el.addEventListener('click', function () {
irCall('/api/ir/learn?btn=' + el.dataset.btn).then(irWatchLearn); }); });
$$('.ir-test', t).forEach(function (el) { el.addEventListener('click', function () { irCall('/api/ir/press?btn=' + el.dataset.btn); }); });
$$('.ir-fn', t).forEach(function (el) { el.addEventListener('change', function () {
var q = '/api/ir/fn?btn=' + el.dataset.btn + '&fn=' + el.value;
if (el.value === 'page') q += '&page=' + ((irPages && irPages.length) ? irPages[0].i : 0);
irCall(q); }); });
$$('.ir-page', t).forEach(function (el) { el.addEventListener('change', function () {
irCall('/api/ir/fn?btn=' + el.dataset.btn + '&fn=page&page=' + el.value); }); });
}
// While a learn window is open, ask once a second until it closes: learned or timed out.
function irWatchLearn(d) {
if (irLearnTimer) clearTimeout(irLearnTimer);
if (d && d.learning) irLearnTimer = setTimeout(function () { irCall('/api/ir').then(irWatchLearn); }, 1000);
}
// The Knocks card: six commands from GET /api/tap, which every /api/tap/* route answers with. While the card is on
// screen it asks once a second, so teaching and the live levels move by themselves.
var tapTimer = 0, tapShown = false;
function tapCall(path, post) {
return fetch(path, post ? { method: 'POST' } : { cache: 'no-store' }).then(function (r) { return r.json(); }).then(function (d) {
if (d && d.commands) tapRender(d); else if (d && d.error) { var n = $('#tapNow'); if (n) n.textContent = d.error; }
return d; }).catch(function () {});
}
function tapBar(label, v, max, note) {
var w = Math.max(0, Math.min(100, Math.round(100 * v / max)));
return '<div style="display:flex;gap:8px;align-items:center"><span style="width:15em">' + label + '</span>' +
'<span style="flex:1;max-width:260px;height:8px;background:var(--line-soft);border-radius:4px;overflow:hidden"><span style="display:block;height:8px;width:' + w + '%;background:var(--accent)"></span></span>' +
'<span style="width:5em;text-align:right">' + v + '</span><span style="color:var(--dim)">' + (note || '') + '</span></div>';
}
function tapRender(d) {
var tag = $('#tapTag'), now = $('#tapNow'), on = $('#tapOnBtn'), sens = $('#tapSens'), live = $('#tapLive'), t = $('#tapTable');
if (!t) return;
if (tag) tag.textContent = !d.chip ? 'no sensor' : d.learning ? 'teaching' : d.on ? 'listening' : 'off';
if (on) { on.textContent = d.on ? 'Stop listening' : 'Listen to knocks'; on.dataset.on = d.on ? '1' : '0'; }
if (sens && document.activeElement !== sens) sens.value = d.sens;
var s = !d.chip ? 'The sensor does not answer.' : d.learning ? 'Command ' + d.learning + ': knock its rhythm, heard ' + d.heard + ' of ' + d.of + '.' : (d.say || (d.on ? 'Listening.' : 'Not listening: knocks do nothing.'));
if (d.last && d.lastAgeMs < 8000 && !d.learning) s = 'Heard ' + d.last + (d.lastCmd ? ': command ' + d.lastCmd : ': no such command') + '. ' + s;
if (now) now.textContent = s;
if (live) live.innerHTML = !d.listening ? 'The sensor sleeps: turn listening on to see the levels.' :
tapBar('The case trembles', d.shake, 2000, '') + tapBar('Left after the music', d.floor, 2000, '') +
tapBar('Strongest jump, last second', d.peak, 6000, 'a knock needs ' + d.need) +
tapBar('The panel\'s own sound', d.own, 32767, '') +
'<div>' + 'Of that sound reaches the sensor: ' + d.music + ' &nbsp; ' + 'knocks heard: ' + d.knocks + ' &nbsp; ' + 'readings: ' + d.reads + ', ' + 'failed: ' + d.fails + '</div>';
if (document.activeElement && t.contains(document.activeElement)) return;      // a choice is being made: do not redraw under it
var groups = {}, order = [];
(d.functions || []).forEach(function (f) { if (!groups[f.group]) { groups[f.group] = []; order.push(f.group); } groups[f.group].push(f); });
var html = '';
(d.commands || []).forEach(function (b) {
var opts = order.map(function (g) { return '<optgroup label="' + irEsc(g) + '">' + groups[g].map(function (f) {
return '<option value="' + irEsc(f.name) + '"' + (f.name === b.fn ? ' selected' : '') + '>' + irEsc(f.label) + '</option>'; }).join('') + '</optgroup>'; }).join('');
var pageSel = '';
if (b.fn === 'page') pageSel = '<select class="tap-page" data-cmd="' + b.n + '">' + (irPages || []).map(function (p) {
return '<option value="' + p.i + '"' + (p.name === b.pageName || (!b.pageName && p.i === b.page) ? ' selected' : '') + '>' + p.i + ' ' + irEsc(p.name) + '</option>'; }).join('') + '</select>';
var dots = '';
if (b.taught) { dots = '●'; (b.gaps || []).forEach(function (g) { dots += (g < 330 ? ' ' : g < 700 ? ' · ' : ' · · ') + '●'; }); }
var learning = d.learning === b.n;
html += '<div style="display:flex;gap:8px;align-items:center;flex-wrap:wrap;padding:6px 0;border-top:1px solid var(--line-soft)">' +
'<strong style="width:2em">' + b.n + '</strong>' +
'<button type="button" class="btn tap-learn" data-cmd="' + b.n + '"' + (learning ? ' disabled' : '') + '>Teach</button>' +
'<span style="min-width:11em;font-family:var(--mono);font-size:12px;color:var(--dim)">' + (learning ? 'knock it…' : b.taught ? dots + ' (' + irEsc(b.rhythm) + ')' : 'not taught') + '</span>' +
'<select class="tap-fn" data-cmd="' + b.n + '" style="max-width:15em">' + opts + '</select>' + pageSel +
'<button type="button" class="btn tap-test" data-cmd="' + b.n + '">Test</button>' +
'<span style="font-size:12px;color:var(--dim)">' + b.hits + ' times</span></div>';
});
t.innerHTML = html;
$$('.tap-learn', t).forEach(function (el) { el.addEventListener('click', function () { el.blur(); tapCall('/api/tap/learn?cmd=' + el.dataset.cmd); }); });
$$('.tap-test', t).forEach(function (el) { el.addEventListener('click', function () { el.blur(); tapCall('/api/tap/run?cmd=' + el.dataset.cmd); }); });
$$('.tap-fn', t).forEach(function (el) { el.addEventListener('change', function () {
var q = '/api/tap/fn?cmd=' + el.dataset.cmd + '&fn=' + el.value;
if (el.value === 'page') q += '&page=' + ((irPages && irPages.length) ? irPages[0].i : 0);
el.blur(); tapCall(q); }); });
$$('.tap-page', t).forEach(function (el) { el.addEventListener('change', function () { el.blur(); tapCall('/api/tap/fn?cmd=' + el.dataset.cmd + '&fn=page&page=' + el.value); }); });
}
function tapTick() {
if (tapTimer) clearTimeout(tapTimer);
if (!tapShown || document.hidden) { tapTimer = setTimeout(tapTick, 2000); return; }
tapCall('/api/tap').then(function () { tapTimer = setTimeout(tapTick, 1000); });
}
function tapBind() {
var card = $('#tapCard'); if (!card) return;
var on = $('#tapOnBtn'); if (on) on.addEventListener('click', function () { tapCall('/api/tap/set?on=' + (on.dataset.on === '1' ? 0 : 1)); });
var sens = $('#tapSens'); if (sens) sens.addEventListener('change', function () { sens.blur(); tapCall('/api/tap/set?sens=' + sens.value); });
var c = $('#tapCancelBtn'); if (c) c.addEventListener('click', function () { tapCall('/api/tap/cancel'); });
var f = $('#tapForgetBtn'); if (f) f.addEventListener('click', function () { if (confirm('Forget every taught rhythm? What each command does is kept.')) tapCall('/api/tap/clear?cmd=all', true); });
var start = function () { if (!irPages) irLoad(); tapTick(); };
if (!window.IntersectionObserver) { tapShown = true; start(); return; }
new IntersectionObserver(function (es) { tapShown = es.some(function (e) { return e.isIntersecting; }); if (tapShown) start(); }).observe(card);
}
function irBind() {
var c = $('#irCancelBtn'); if (c) c.addEventListener('click', function () { irCall('/api/ir/cancel'); });
var f = $('#irForgetBtn'); if (f) f.addEventListener('click', function () {
if (confirm('Forget every learned code? What each button does is kept.')) irCall('/api/ir/clear?btn=all', true); });
// The table is asked for when the card first comes into view, not on every
// portal load: /api/panel and /api/ir together are a few KB the panel's
// memory would otherwise spend for a card nobody opened.
var t = $('#irTable');
if (!t) return;
if (!window.IntersectionObserver) { irLoad(); return; }
var io = new IntersectionObserver(function (es) {
if (es.some(function (e) { return e.isIntersecting; })) { io.disconnect(); irLoad(); }
});
io.observe(t);
}
var irKeys = {};   // a row's name by its number, as the table gave them
function irStatus(p) {
var tag = $('#irTag'), now = $('#irNow');
if (!p || !tag || !now) return;
tag.textContent = p.receiver;
var learned = p.bound + ' of ' + p.slots + ' buttons learned';
if (p.learning) {
now.textContent = 'Learning button ' + (irKeys[p.learning] || p.learning) + ' - press it on the remote (' + Math.round(p.learnMs / 1000) + ' s left).';
return;
}
var last = p.lastCode ? ' Last code ' + p.lastProto + ' ' + p.lastCode + (p.lastButton ? ' (button ' + (irKeys[p.lastButton] || p.lastButton) + ')' : '') + ', ' + Math.round(p.lastAgeMs / 1000) + ' s ago.' : '';
now.textContent = p.receiver === 'not built'
? 'No receiver in this firmware; Test still drives the panel. ' + learned + '.'
: 'On IO' + p.pin + ', ' + p.receiver + '. ' + learned + ', ' + p.frames + ' frames seen, ' + p.ignored + ' ignored.' + last;
}
irBind();
tapBind();
function presenceStatus(p) {
var tag = $('#presenceTag'), now = $('#presenceNow');
if (!p || !tag || !now) return;
tag.textContent = p.source;
var age = typeof p.lastMessageS === 'number' ? p.lastMessageS + ' s ago' : 'nothing yet';
now.textContent = p.source === 'idle' ? 'Not listening: the room radar is not on screen. The panel subscribes to the feed when the page comes up (' + p.visits + ' times since boot).'
: p.source === 'demo' ? 'Drawing the scripted demo, not the room.'
: p.source === 'lost' ? 'The last message was ' + age + ', so the page says NO FEED rather than an empty room.'
: p.targets + ' in the room; last message ' + age + '. ' + p.messages + ' messages, ' + p.parseFailures + ' refused, JSON peak ' + p.jsonPeak + ' of ' + p.jsonBytes + ' B.';
}
function refreshStatus() {
fetch('/api/info').then(function (r) { return r.json(); }).then(function (d) {
updateDiagnostics(d);
 { var sw = $('#logOn'); if (sw && typeof d.logOn === 'boolean') sw.checked = d.logOn; }
climateStatus(d.climate);
presenceStatus(d.presence);
irStatus(d.ir);
if (d.ip) { var e = $('#srIp'); if (e) e.textContent = d.ip; }
if (d.hostname) { var h = $('#srHost'); if (h) h.textContent = String(d.hostname).replace(/\.local$/, ''); }
if (typeof d.uptime === 'number') { var u = $('#srUptime'); if (u) u.textContent = fmtUptime(d.uptime); }
if (typeof d.rssi === 'number') { var rs = $('#srRssi'); if (rs) rs.textContent = d.rssi + ' dBm'; }
if (typeof d.freeHeap === 'number') { var fh = $('#fwHeap'); if (fh) fh.textContent = (d.freeHeap / 1024).toFixed(1) + ' KB'; }
}).catch(function () {});
fetch('/api/status').then(function (r) { return r.json(); }).then(function (d) {
var led = $('#srLed'), title = $('#srTitle'), on = d.displayOn !== false;
if (led) { led.classList.toggle('online', on); led.classList.toggle('offline', !on); }
if (title) title.textContent = !on ? 'panel off' : { viz: 'Visualizer', ambient: 'Clip' }[d.mode] || 'On the panel';
}).catch(function () { var led = $('#srLed'); if (led) { led.classList.remove('online'); led.classList.add('offline'); } });
}
// ---- Values ----
// The page is one static file for every build, and /api/portal fills it in.
// Until it has, the settings stay dimmed and Save stays disabled, so nothing is
// saved from a half-loaded form. The Panel group's markup is in every copy of
// the page: the parts this build does not carry go here, and panel.css and
// panel.js are loaded only where there is a Panel group.
var saveBtn = $('#saveBtn'), cfgRetry = $('#cfgRetry'), featuresIn = false;
function applyFeatures(list) {
if (featuresIn) return;
featuresIn = true;
var F = {}, root = $('#panelRoot'), html = document.documentElement;
String(list || '').split(' ').forEach(function (k) { if (k) F[k] = 1; });
$$('[data-need]').forEach(function (el) { if (!F[el.getAttribute('data-need')] && el.parentNode) el.parentNode.removeChild(el); });
if (!$('section.page.active')) showPage('clock', true);   // the remembered page is one this build lacks
if (!F.panel || !root) { html.classList.add('cfg-feat'); return; }
root.setAttribute('data-f', list);
// panel.css and panel.js are 41 KB together, and fetching them alongside the
// first burst is what hurts this board: the browser opens five connections at
// once and every one of them holds internal RAM the radio needs (measured
// 2026-09-20 - one portal load cost seventeen failed allocations in the Wi-Fi
// task). So they are fetched after the page has settled, or at once if the
// reader goes somewhere that needs them first. Nothing is lost: until they
// arrive the Panel group is simply not interactive, which it was not during
// the fetch either.
var panelAssetsIn = false;
function loadPanelAssets() {
 if (panelAssetsIn) return;
 panelAssetsIn = true;
 var css = document.createElement('link');
 css.rel = 'stylesheet'; css.href = '/panel.css?v=%ASSETVER%';
 css.onload = css.onerror = function () { html.classList.add('cfg-feat'); };
 document.head.appendChild(css);
 var js = document.createElement('script');
 js.src = '/panel.js?v=%ASSETVER%';
 document.body.appendChild(js);
}
window.loadPanelAssets = loadPanelAssets;   // showPage() calls it on the first move
if (window.requestIdleCallback) requestIdleCallback(loadPanelAssets, { timeout: 2500 });
else setTimeout(loadPanelAssets, 1500);
}
function colorRow(slot, label, hex) {
return '<label style="display:flex;align-items:center;justify-content:space-between;gap:12px;padding:5px 0"><span>' + esc(label) + '</span><input type="color" name="color_' + slot + '" value="' + hex + '"></label>';
}
function colorRows(d, style) {
return d.colorRows.filter(function (r) { return r[1] === style; }).map(function (r) { return colorRow(r[0], r[2], d.spriteColors[r[0]]); }).join('');
}
function place(id, html, outer) { var el = document.getElementById(id); if (el) el[outer ? 'outerHTML' : 'innerHTML'] = html; }
function buildColors(d) {
// The Clock page's card: each style's sprite rows and its time-digit row, shown by syncClockPanels.
var html = '<div class="card"><h2 class="card-title">Colors</h2>';
d.styleCards.forEach(function (c) {
var rows = colorRows(d, c[0]);
if (rows) html += '<div id="' + c[1] + 'Colors" style="display:none">' + rows + '</div>';
});
d.digitRows.forEach(function (r) {
html += '<div class="digitc" data-ds="' + r[0] + '" style="display:none">' + colorRow(r[1], 'Time digits + colon', d.spriteColors[r[1]]) + '</div>';
});
html += '<label style="display:flex;align-items:center;gap:8px;margin-top:12px"><input type="checkbox" name="resetSpriteColors" value="1"> Reset all sprite colors to defaults on save</label></div>';
place('colorsClock', html, true);
place('colorsViz', colorRows(d, -3));
place('colorsScope', colorRows(d, -4));
}
function fillOptions(sel, list) {
sel.innerHTML = '';
list.forEach(function (o) { var e = document.createElement('option'); e.value = o[0]; e.textContent = o[1]; sel.appendChild(e); });
}
function applyValues(d) {
var el = form.elements, v = d.form, i, hours = [], trail = [];
// The minimum first: a range clamps a value below it.
el.namedItem('displayBrightness').min = el.namedItem('dimBrightness').min = d.minBright;
for (i = 0; i < 24; i++) hours.push([i, i + ':00']);
fillOptions(el.namedItem('ambientStartHour'), hours);
fillOptions(el.namedItem('ambientEndHour'), hours);
for (i = 0; i <= d.scopeTrailMax; i++) trail.push([i, i + (i === d.scopeTrailDefault ? ' (default)' : '')]);
fillOptions(el.namedItem('scopeTrail'), trail);
fillOptions(el.namedItem('timezoneRegion'), [['', '-- Select Region --']].concat(d.timezones.map(function (n, k) { return [k, n]; })));
buildColors(d);
var micCard = $('#vizMicCard'), srcField = $('#audioSourceField');
if (micCard) micCard.style.display = d.audioMic ? '' : 'none';   // builds with microphones only
if (srcField) srcField.style.display = d.audioMicOnly ? 'none' : '';
if (!d.vizWow) $$('#vizStyle option').forEach(function (o) { if (+o.value >= 7) o.remove(); });   // styles 7-14: VIZ_WOW_ENABLED builds
if (d.vizWow) { var codeEq = $('#vizStyle option[value="2"]'); if (codeEq) codeEq.textContent = 'Code EQ (Matrix)'; }   // style 2 in those builds
var beatFx = $('#vizBeatFxField');
if (beatFx) beatFx.style.display = d.vizWow ? '' : 'none';
Object.keys(v).forEach(function (n) {
var c = el.namedItem(n);
if (!c) return;
if (n === 'ambientCustomFile') c.dataset.cur = v[n];   // its options come from /api/anim/list
else if (c.type === 'checkbox') c.checked = !!v[n];
else {
c.value = v[n];
// No option matches: the first, as a select with none marked selected showed.
if (c.tagName === 'SELECT' && c.selectedIndex < 0) c.selectedIndex = 0;
}
});
document.title = 'AnimatedPixelClock - Config Portal v' + d.ver;
['tbVer', 'aboutVer', 'fwVer'].forEach(function (id) { $('#' + id).textContent = 'v' + d.ver; });
$('#fwBuilt').textContent = d.built;
$('#fwHeap').textContent = (d.freeHeap / 1024).toFixed(1) + ' KB';
$('#srIp').textContent = d.ip;
$('#srHost').textContent = $('#hostPreview').textContent = v.deviceName;
syncs.forEach(function (fn) { fn(); });
$$('input[type="range"]').forEach(function (inp) { fmtRange(inp); });
}
function cfgState(txt, cls) { saveMeta.className = 'save-meta ' + cls; $('.txt', saveMeta).textContent = txt; }
function loadValues() {
cfgRetry.style.display = 'none';
cfgState('Loading settings...', 'wait');
fetch('/api/portal', { cache: 'no-store' }).then(function (r) {
if (!r.ok) throw new Error('HTTP ' + r.status);
return r.json();
}).then(function (d) {
applyFeatures(d.features);
applyValues(d);
checkFirmwareUpdate(d);
loaded = true;
form.classList.remove('cfg-wait');
saveBtn.disabled = false;
markClean();
animRefresh();
}).catch(function (err) {
cfgState('Settings did not load (' + (err && err.message ? err.message : err) + ')', 'err');
cfgRetry.style.display = '';
});
}
cfgRetry.addEventListener('click', loadValues);
logInit();
loadValues();

refreshStatus();
setInterval(refreshStatus, 5000);
})();
)JS";
