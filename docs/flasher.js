// AnimatedPixelClock Web Flasher - client logic.
// Builds an ESP Web Tools manifest on the fly for the chosen board and keeps the
// install button, specs and board photo in sync. One board: the Waveshare
// ESP32-S3-RGB-Matrix (32MB), driving the 128x64 HUB75 matrix.

// One board, on purpose. This is the only one that has been installed from
// this page and seen to boot (2026-09-21, Improv included). The other two
// images build, but nobody here has flashed them, and a flasher is not the
// place to offer something untested - the WROOM entry in particular would
// be the nearest wrong button for somebody holding the Waveshare board.
const BOARDS = {
  waveshare: {
    label: 'Waveshare ESP32-S3-RGB-Matrix (32MB)',
    chipFamily: 'ESP32-S3',
    firmware: 'waveshare',              // AnimatedPixelClock-waveshare-<ver>-{bootloader,partitions,otadata,sense}.bin + OTA_ONLY
    board: 'Waveshare ESP32-S3-RGB-Matrix (WROOM-2 N32R16V)',
    note: 'The HUB75 driver board with the controller on it: 32MB octal flash and 16MB octal PSRAM, and a HUB75 socket instead of jumper wires. Flashes over its native USB-C port.',
  },
};

const DEFAULT_BOARD = 'waveshare';
const DISPLAY = 'HUB75 · 128×64 RGB';

let _version = null;
let _currentManifestUrl = null;

async function loadVersion() {
  const r = await fetch('firmware/latest/VERSION', { cache: 'no-cache' });
  if (!r.ok) throw new Error(`firmware/latest/VERSION returned HTTP ${r.status}`);
  const text = (await r.text()).trim();
  if (!text) throw new Error('VERSION file is empty');
  return text;
}

// The image in its parts, each at its own offset, and nothing between them.
// The NVS partition (settings, Wi-Fi, keys) sits at 0x9000-0xE000, in the gap
// between the partition table and the OTA data; the merged Full.bin filled that
// gap with 0xFF, so an install that did NOT erase still wiped the settings.
// Written part by part, "don't erase" keeps them - and the uploaded effects and
// animations in LittleFS, which no part reaches - unless the partition table itself
// has moved it, as 2.13.0 does once: files of 2.12 and before do not come over. release.py writes the files.
function buildManifest(boardId, version) {
  const board = BOARDS[boardId];
  const url = (name) => new URL(`firmware/latest/${name}`, location.href).href;
  const part = (label) => url(`AnimatedPixelClock-${board.firmware}-${version}-${label}.bin`);
  return {
    name: 'AnimatedPixelClock',
    version,
    new_install_prompt_erase: true,
    // After flashing, wait up to 15s for the device to boot, then probe for
    // Improv-Serial. The firmware exposes Improv only on first boot (no stored
    // WiFi credentials), so this kicks in for fresh installs and lets ESP Web
    // Tools show its in-browser "Configure WiFi" dialog (section 02). The
    // WiFiManager AP portal stays up in parallel as a fallback.
    new_install_improv_wait_time: 15,
    builds: [{
      chipFamily: board.chipFamily,
      parts: [
        { path: part('bootloader'), offset: 0x0 },
        { path: part('partitions'), offset: 0x8000 },
        { path: part('otadata'), offset: 0xE000 },   // boots the app written below
        { path: part('sense'), offset: 0xF10000 },   // the XIAO Sense module's firmware, which the panel hands over
        { path: url(`OTA_ONLY_firmware-${version}-${board.firmware}.bin`), offset: 0x10000 },
      ],
    }],
  };
}

function manifestBlobUrl(boardId, version) {
  if (_currentManifestUrl) {
    URL.revokeObjectURL(_currentManifestUrl);
    _currentManifestUrl = null;
  }
  const blob = new Blob([JSON.stringify(buildManifest(boardId, version))], { type: 'application/json' });
  _currentManifestUrl = URL.createObjectURL(blob);
  return _currentManifestUrl;
}

function populateBoardSelect() {
  const sel = document.getElementById('board-select');
  if (!sel) return;
  for (const [id, info] of Object.entries(BOARDS)) {
    const opt = document.createElement('option');
    opt.value = id;
    opt.textContent = info.label;
    sel.appendChild(opt);
  }
  sel.value = DEFAULT_BOARD;
}

function renderSpecs(boardId) {
  const info = BOARDS[boardId];
  document.getElementById('spec-chip').textContent = info.chipFamily;
  const boardEl = document.getElementById('spec-board');
  if (boardEl) boardEl.textContent = info.board;
  document.getElementById('spec-display').textContent = DISPLAY;
  const img = document.getElementById('board-img');
  if (img) { img.src = `img/boards/${boardId}.jpg`; img.alt = info.board; }
  const note = document.getElementById('board-note-text');
  if (note) note.textContent = info.note;
}

function renderInstallButton(boardId, version) {
  // ESP Web Tools caches the manifest on first render - recreate the element on
  // every board switch so the new board's manifest is picked up.
  const slot = document.getElementById('install-slot');
  slot.innerHTML = '';
  const btn = document.createElement('esp-web-install-button');
  btn.setAttribute('manifest', manifestBlobUrl(boardId, version));

  const fallback = document.createElement('span');
  fallback.setAttribute('slot', 'unsupported');
  fallback.className = 'unsupported';
  fallback.textContent = 'Your browser does not support Web Serial. Use Chrome or Edge on desktop.';
  btn.appendChild(fallback);

  const notAllowed = document.createElement('span');
  notAllowed.setAttribute('slot', 'not-allowed');
  notAllowed.className = 'unsupported';
  notAllowed.textContent = 'Web Serial requires a secure context (HTTPS). Open this page from https://.';
  btn.appendChild(notAllowed);

  slot.appendChild(btn);
}

function showStatus(message, kind) {
  const line = document.getElementById('status-line');
  line.textContent = message || '';
  line.className = 'status-line' + (kind ? ' ' + kind : '');
}

function showVersion(version) {
  document.getElementById('spec-version').textContent = version;
  const rail = document.getElementById('rail-version');
  if (rail) rail.textContent = version;
}

function showVersionError(err) {
  document.getElementById('spec-version').textContent = 'unavailable';
  const rail = document.getElementById('rail-version');
  if (rail) rail.textContent = 'unavailable';
  showStatus(
    `Could not load firmware version (${err.message}). The site may be mid-deploy, try again in a minute.`,
    'error',
  );
  document.getElementById('install-slot').innerHTML = '';
}

function checkBrowserSupport() {
  if (!('serial' in navigator)) {
    document.getElementById('browser-callout').classList.add('show');
  }
}

async function init() {
  checkBrowserSupport();
  populateBoardSelect();
  renderSpecs(DEFAULT_BOARD);
  wireMonitor();

  try {
    _version = await loadVersion();
  } catch (err) {
    showVersionError(err);
    return;
  }

  showVersion(_version);
  renderInstallButton(DEFAULT_BOARD, _version);

  const sel = document.getElementById('board-select');
  if (sel) sel.addEventListener('change', (e) => {
    const boardId = e.target.value;
    renderSpecs(boardId);
    renderInstallButton(boardId, _version);
  });
}

// ────────── 04 serial monitor ──────────
// Reads the device's serial stream at 115200 baud and appends decoded text to
// <pre id="monitor-output">. Independent of the install button — only one
// program can hold the port at a time, so don't click Install while connected.

let _monitorPort = null;
let _monitorReader = null;
let _monitorReadLoopRunning = false;

async function monitorConnect() {
  if (_monitorPort) return;
  let port;
  try {
    port = await navigator.serial.requestPort();
  } catch (err) {
    if (err && err.name === 'NotFoundError') return; // user cancelled picker
    setMonitorStatus(`Could not pick a port: ${err.message}`, 'error');
    return;
  }
  try {
    await port.open({ baudRate: 115200 });
  } catch (err) {
    setMonitorStatus(`Could not open the port: ${err.message}. Close other monitors and try again.`, 'error');
    return;
  }
  _monitorPort = port;
  toggleMonitorButtons(true);
  setMonitorStatus('Connected. Reading from device…', 'ok');
  monitorReadLoop().catch((err) => setMonitorStatus(`Read error: ${err.message}`, 'error'));
}

async function monitorDisconnect() {
  if (!_monitorPort) return;
  setMonitorStatus('Disconnecting…');
  try { if (_monitorReader) await _monitorReader.cancel(); } catch (_) {}
  const startedAt = Date.now();
  while (_monitorReadLoopRunning && Date.now() - startedAt < 1000) {
    await new Promise((r) => setTimeout(r, 20));
  }
  try { await _monitorPort.close(); } catch (_) {}
  _monitorPort = null;
  _monitorReader = null;
  toggleMonitorButtons(false);
  setMonitorStatus('Disconnected.');
}

async function monitorReadLoop() {
  _monitorReadLoopRunning = true;
  const decoder = new TextDecoder();
  try {
    if (!_monitorPort || !_monitorPort.readable) return;
    const reader = _monitorPort.readable.getReader();
    _monitorReader = reader;
    try {
      while (true) {
        const { value, done } = await reader.read();
        if (done) break;
        if (value && value.byteLength) appendMonitorOutput(decoder.decode(value, { stream: true }));
      }
    } finally {
      try { reader.releaseLock(); } catch (_) {}
      _monitorReader = null;
    }
  } finally {
    _monitorReadLoopRunning = false;
  }
}

function appendMonitorOutput(text) {
  const out = document.getElementById('monitor-output');
  const wasEmpty = out.textContent.length === 0;
  const atBottom = out.scrollHeight - out.clientHeight - out.scrollTop < 4;
  out.appendChild(document.createTextNode(text));
  if (out.textContent.length > 200000) out.textContent = out.textContent.slice(-150000);
  if (atBottom) out.scrollTop = out.scrollHeight;
  if (wasEmpty) setMonitorBufferButtons(true);
}

function monitorExport() {
  const out = document.getElementById('monitor-output');
  const text = out.textContent;
  if (!text) return;
  const ts = new Date().toISOString().replace(/[:.]/g, '-').replace('Z', '');
  const blob = new Blob([text], { type: 'text/plain;charset=utf-8' });
  const url = URL.createObjectURL(blob);
  const a = document.createElement('a');
  a.href = url;
  a.download = `animatedpixelclock-serial-${ts}.txt`;
  document.body.appendChild(a);
  a.click();
  document.body.removeChild(a);
  setTimeout(() => URL.revokeObjectURL(url), 1000);
}

function monitorClear() {
  document.getElementById('monitor-output').textContent = '';
  setMonitorBufferButtons(false);
}

function setMonitorBufferButtons(hasContent) {
  document.getElementById('monitor-export').disabled = !hasContent;
  document.getElementById('monitor-clear').disabled = !hasContent;
}

function setMonitorStatus(message, kind) {
  const line = document.getElementById('monitor-status');
  line.textContent = message || '';
  line.className = 'status-line' + (kind ? ' ' + kind : '');
}

function toggleMonitorButtons(connected) {
  document.getElementById('monitor-connect').disabled = connected;
  document.getElementById('monitor-disconnect').disabled = !connected;
}

function wireMonitor() {
  const connectBtn = document.getElementById('monitor-connect');
  if (!('serial' in navigator)) {
    connectBtn.disabled = true;
    setMonitorStatus('Web Serial is unavailable in this browser — use desktop Chrome or Edge.', 'warn');
    return;
  }
  connectBtn.addEventListener('click', monitorConnect);
  document.getElementById('monitor-disconnect').addEventListener('click', monitorDisconnect);
  document.getElementById('monitor-export').addEventListener('click', monitorExport);
  document.getElementById('monitor-clear').addEventListener('click', monitorClear);
}

init();
