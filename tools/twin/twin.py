#!/usr/bin/env python3
"""twin.py - the virtual panel: the real firmware image on an emulated ESP32-S3 and HUB75 panel.

The engine is esp32sim (Rust, MIT) with the models this project added: octal flash, LCD_CAM
i8080 + GDMA, an empty SD slot, the HUB75 panel, the IR receiver and the knob
(docs/40-virtual-twin.md in the knowledge base). The twin's flash chip is a file, so what the
firmware stores - Wi-Fi, settings, the remote's learned codes, Lua effects - stays between runs,
as on the panel.

  twin.py run [--web PORT] [--seconds S] [--png FILE] [--fresh | --blank] [-- extra esp32sim flags]
      boot the twin. --web serves the panel page at http://127.0.0.1:PORT/panel.html (real time)
      and the project's web flasher at http://127.0.0.1:PORT/flasher/index.html, a copy of docs/
      that flashes the twin over its USB-Serial/JTAG (tools/twin/flasher/); without --web the run
      is headless and as fast as the Mac allows. --fresh starts from an erased chip written with
      the image, like a new board; --blank from an erased chip with nothing on it, as it comes
      from the factory, for the flasher to write. The flasher offers docs/firmware/latest, in the
      parts the page writes (bootloader, partition table, otadata, app; nothing over NVS or
      LittleFS), or --flasher-image FILE (a merged image, cut into those parts) under
      --flasher-version VER.
  twin.py flash IMAGE [--at OFFSET]
      write an image into the twin's flash, as `pio run -t upload` would: a full image
      (firmware-vX-waveshare.bin) at 0x0; an app image (firmware.bin, OTA_ONLY_...) at 0x10000 with
      otadata set back to app0 (boot_app0.bin), so it boots even after an OTA put the twin on app1.
      Anything else (bootloader.bin, partitions.bin) needs --at, as esptool always does.
  twin.py wifi SSID PASSWORD
      provision Wi-Fi at the next boot the way a person does: an Improv-Serial packet on the USB
      console, which the firmware's own Improv code takes. The virtual AP uses the same pair; an
      empty PASSWORD ("") makes it an open network. Neither may hold a ',' (the engine's --wifi).
  twin.py erase
      forget everything (a new chip): the next run starts from the image again.
  twin.py run --lan ...
      the twin on the home network with its own address from the router (esp32sim --net bridge
      through the socket_vmnet daemon; README "В домашней сети"). Refuses unless the daemon's
      socket answers, the network is the one `lan-setup` recorded, and the name starts with TWIN-.
  twin.py lan-setup
      at home, once: record this network's gateway (IP and MAC) in ~/twin/state/lan.txt, the
      home guard for --lan. The file stays outside every repository.
  twin.py verify [IMAGE]
      compare the twin's flash with a merged image (default: the one the flasher offers,
      docs/firmware/latest) outside the image's data partitions, e.g. after flashing it from the
      web flasher. Differences in data partitions (nvs, otadata, spiffs) are listed, not judged:
      the firmware writes them. Exit status 1 if anything else differs.

Paths (override with the environment): TWIN_HOME (~/twin) holds the engine, the ROM, the flash
file and the builds' ELFs (fw/<build>/firmware.elf); TWIN_IMAGE and TWIN_ELF override the image and
the symbols; TWIN_ENGINE (TWIN_HOME/esp32sim) is the engine's checkout.
"""
import argparse, binascii, json, os, re, shutil, struct, subprocess, sys
from html import escape

HOME = os.path.expanduser(os.environ.get("TWIN_HOME", "~/twin"))
ENGINE = os.path.expanduser(os.environ.get("TWIN_ENGINE", os.path.join(HOME, "esp32sim")))
EXE = os.path.join(ENGINE, "target", "release", "esp32sim")
ROM = os.path.join(HOME, "rom", "esp32s3_rev0_rom.elf")
STATE = os.path.join(HOME, "state")
FLASH = os.path.join(STATE, "flash.bin")
WIFI = os.path.join(STATE, "wifi.txt")
# What a new chip is written with: TWIN_IMAGE, or else the release the flasher offers
# (docs/firmware/latest, flasher_firmware), the build the panel runs once it is updated.
IMAGE = os.environ.get("TWIN_IMAGE")
# The engine's symbols (names in traces and crash reports, nothing else: esp32sim --elf,
# Machine::add_symbols): TWIN_ELF, or else the firmware.elf under FW whose SHA-256 the app the
# chip boots carries in its descriptor (symbols_for).
ELF = os.environ.get("TWIN_ELF")
FW = os.path.join(HOME, "fw")   # one directory a build: merged.bin, firmware.bin, firmware.elf
EFUSE = os.path.join(HOME, "efuse-opi.txt")
# The engine's pages and the flasher's copy, made again by every run with --web (build_web).
WEB = os.path.join(STATE, "web")
HERE = os.path.dirname(os.path.abspath(__file__))
DOCS = os.path.join(os.path.dirname(os.path.dirname(HERE)), "docs")   # the public flasher page
FLASHER_SRC = os.path.join(HERE, "flasher")                           # twin-serial.js, twin-lang.js, selftest.html
FLASH_MB = 32
# The module's flash answers as a Macronix octal part. IDF 4.4.7 accepts any 0xC2 0x8x ID
# (spi_flash_oct_flash_init.c, s_probe_mxic_chip); c28039 is Macronix's MX25UM25645G (256 Mbit).
# Not read from our module: esptool flash_id on the panel would settle it.
FLASH_ID = "c28039"
# The twin's own MAC (the owner, 2026-09-29: its own address, never the panel's 90:E5:B1:D2:0E:2C).
# Locally administered (bit 1 of the first byte set, IEEE 802 §8.4), so it can belong to no
# vendor's device; 54 57 49 4E is "TWIN" in ASCII.
MAC = "02:54:57:49:4E:01"
# Where an app image goes: ESP32_APP_OFFSET, app0 in this build's partition table (tools/flash/README.md).
APP0 = 0x10000
# esp_app_desc_t.magic_word, ESP_APP_DESC_MAGIC_WORD (IDF 4.4 esp_app_format.h), at 0x20 of an app
# image: after the 24-byte image header and the first 8-byte segment header
# (bootloader_common_get_partition_description). A bootloader image has no app descriptor.
APP_DESC_MAGIC = (0xABCD5432).to_bytes(4, "little")


def _boot_app0() -> bytes:
    """otadata as `pio run -t upload` writes it at 0xe000 (tools/flash/README.md:62, 70, 77):
    framework-arduinoespressif32 tools/partitions/boot_app0.bin, sha256 f94c5d78..., the same 8 KiB
    as merged.bin's 0xe000. Entry 0: ota_seq 1, label and state blank, crc = crc32_le(UINT32_MAX,
    seq) (IDF 4.4 bootloader_common_ota_select_crc); entry 1, the second sector: ota_seq 0, crc
    blank, so not valid. The bootloader therefore starts ota_{(1 - 1) % 2} = app0."""
    seq = (1).to_bytes(4, "little")
    e0 = seq + b"\xff" * 24 + binascii.crc32(seq, 0xFFFFFFFF).to_bytes(4, "little")
    return e0 + b"\xff" * (0x1000 - 32) + b"\0" * 4 + b"\xff" * (0x1000 - 4)


BOOT_APP0 = _boot_app0()


def partitions(head: bytes):
    """The partition table at 0x8000: esp_partition_info_t, 32 bytes each (magic AA 50, type, subtype,
    offset, size, label[16], flags; IDF 4.4 esp_flash_partitions.h), up to 0xC00 bytes
    (ESP_PARTITION_TABLE_MAX_LEN), ended by the MD5 entry (EB EB) or blank flash.
    Returns (type, subtype, offset, size, label) tuples."""
    out = []
    for i in range(0x8000, 0x8C00, 32):
        e = head[i:i + 32]
        if e[:2] != b"\xaa\x50":
            break
        out.append((e[2], e[3], int.from_bytes(e[4:8], "little"), int.from_bytes(e[8:12], "little"),
                    e[12:28].split(b"\0")[0].decode("ascii", "replace")))
    return out


def boot_slot(otadata: bytes, apps: int) -> int:
    """The OTA slot the IDF 4.4 bootloader starts (bootloader_utility.c): of the two otadata entries
    (one per 4 KiB sector), the valid one - ota_seq not blank, ota_state not INVALID (3) or ABORTED
    (4), crc right (bootloader_common_ota_select_valid) - with the highest ota_seq picks
    ota_{(seq - 1) % apps}. With neither valid it tries ota_0 (this layout has no factory app)."""
    best = None
    for k in (0, 0x1000):
        e = otadata[k:k + 32]
        seq, state, crc = (int.from_bytes(e[o:o + 4], "little") for o in (0, 24, 28))
        if seq != 0xFFFFFFFF and state not in (3, 4) and crc == binascii.crc32(e[:4], 0xFFFFFFFF):
            best = seq if best is None else max(best, seq)
    return 0 if best is None else (best - 1) % apps


def app_partitions(table):
    """The app partitions, ota_0 first (type 0, subtypes 0x10..0x1F)."""
    return sorted((p for p in table if p[0] == 0 and 0x10 <= p[1] <= 0x1F), key=lambda p: p[1])


def app_elf_sha(app: bytes):
    """The SHA-256 of the ELF an app image was linked as, which the build writes into the app's
    descriptor: esp_app_desc_t.app_elf_sha256 at +0x90 (after magic_word, secure_version,
    reserv1[2], version[32], project_name[32], time[16], date[16], idf_ver[32]; IDF 4.4
    esp_app_format.h, the framework-arduinoespressif32 2.0.17 copy). None without a descriptor."""
    if app[:1] != b"\xe9" or app[0x20:0x24] != APP_DESC_MAGIC:
        return None
    return app[0xB0:0xD0]


def booted_elf_sha(path):
    """app_elf_sha of the app the bootloader starts from PATH, a merged image or the flash chip:
    the partition table, then otadata (boot_slot). None if there is no table or no app."""
    with open(path, "rb") as f:
        table = partitions(f.read(0x8C00))
        apps = app_partitions(table)
        if not apps:
            return None
        ota = next((p for p in table if p[0] == 1 and p[1] == 0), None)
        slot = 0
        if ota is not None:
            f.seek(ota[2])
            slot = boot_slot(f.read(0x2000), len(apps))
        f.seek(apps[slot][2])
        return app_elf_sha(f.read(0x100))


def symbols_for(path, root=None):
    """The firmware.elf under ROOT (FW: ~/twin/fw/<build>/) that the app PATH boots was built
    from, found by the SHA-256 in its descriptor; None if no ELF there matches."""
    import hashlib
    root = root or FW
    sha = booted_elf_sha(path) if os.path.exists(path) else None
    if sha is None or not os.path.isdir(root):
        return None
    for d in sorted(os.listdir(root)):
        elf = os.path.join(root, d, "firmware.elf")
        if os.path.isfile(elf):
            h = hashlib.sha256()
            with open(elf, "rb") as f:
                for chunk in iter(lambda: f.read(1 << 20), b""):
                    h.update(chunk)
            if h.digest() == sha:
                return elf
    return None


def wifi_spec(ssid: str, pw: str) -> str:
    """The engine's --wifi value for the virtual AP. ApConfig::parse (esp32sim esp-soc/src/wifi.rs)
    splits it at ',' with no escaping, so a ',' in either cannot get through; refused here rather
    than the engine exiting on it. An empty password leaves psk out, an open AP: WiFi.begin(ssid, "")
    joins an open network (Arduino-ESP32 2.0.17 WiFiSTA.cpp wifi_sta_config sets the password and
    WPA2 only for a non-empty one), while psk= would advertise WPA2 with an empty key."""
    for what, v in (("SSID", ssid), ("password", pw)):
        if "," in v:
            sys.exit(f"the {what} holds a ',', which the engine's --wifi cannot carry (esp-soc/src/wifi.rs "
                     "splits the spec at ','); choose one without")
    return f"ssid={ssid}" + (f",psk={pw}" if pw else "")


# The bridge (ADR-TWIN-02): socket_vmnet v1.2.2 in bridged mode on en0, installed once by the owner.
LAN_SOCKET = os.environ.get("TWIN_LAN_SOCKET", "/var/run/socket_vmnet.bridged.en0")
LAN_IFACE = "en0"
LAN_STATE = os.path.join(STATE, "lan.txt")
LAN_INSTALL = """\
The bridge daemon is not there. Once, with sudo (ADR-TWIN-02 §3; tools/twin/README.md "В домашней сети"):

  cd ~/Downloads
  curl -OSL https://github.com/lima-vm/socket_vmnet/releases/download/v1.2.2/socket_vmnet-1.2.2-arm64.tar.gz
  gh attestation verify --owner=lima-vm socket_vmnet-1.2.2-arm64.tar.gz
  sudo tar -C / -xzvf ~/Downloads/socket_vmnet-1.2.2-arm64.tar.gz ./opt/socket_vmnet
  sudo mkdir -p /var/log/socket_vmnet
  sudo cp /opt/socket_vmnet/share/doc/socket_vmnet/launchd/io.github.lima-vm.socket_vmnet.bridged.en0.plist /Library/LaunchDaemons/
  sudo launchctl bootstrap system /Library/LaunchDaemons/io.github.lima-vm.socket_vmnet.bridged.en0.plist
  sudo launchctl enable system/io.github.lima-vm.socket_vmnet.bridged.en0
  sudo launchctl kickstart -kp system/io.github.lima-vm.socket_vmnet.bridged.en0

If it is installed but stopped: sudo launchctl kickstart -k system/io.github.lima-vm.socket_vmnet.bridged.en0
"""


def improv_hex(ssid: str, password: str) -> str:
    """The Improv-Serial "send Wi-Fi settings" packet (Improv WiFi Library, parseImprovSerial)."""
    s, p = ssid.encode(), password.encode()
    rpc = bytes([len(s)]) + s + bytes([len(p)]) + p
    data = bytes([0x01, len(rpc)]) + rpc
    pkt = b"IMPROV" + bytes([1, 3, len(data)]) + data
    return (pkt + bytes([sum(pkt) & 0xFF])).hex()


def nvs_string(flash, namespace, key):
    """A string from the firmware's NVS in the flash file, as ESP-IDF lays it out: 4 KiB pages,
    a 32-byte header (state, sequence), a 32-byte table of 2-bit entry states (0b10 written), then
    126 entries of 32 bytes: ns, type (0x01 u8, 0x21 string), span, chunk, crc, key[16], data[8];
    a string's bytes follow in the next span-1 entries (ESP-IDF nvs_constants.h, nvs_types.hpp,
    nvs.h). The partition comes from the table at 0x8000. None if there is no such value."""
    with open(flash, "rb") as f:
        f.seek(0x8000); table = f.read(0xC00)
        nvs = None
        for i in range(0, len(table), 32):
            e = table[i:i + 32]
            if e[:2] != b"\xaa\x50": break
            if e[2] == 1 and e[3] == 2: nvs = struct.unpack("<II", e[4:12])
        if not nvs: return None
        f.seek(nvs[0]); data = f.read(nvs[1])
    found, ns_index = [], None
    for want_ns in (True, False):
        for page in range(0, len(data), 4096):
            state, seq = struct.unpack("<II", data[page:page + 8])
            if state not in (0xFFFFFFFE, 0xFFFFFFFC, 0xFFFFFFF8): continue   # active, full, freeing
            bitmap = int.from_bytes(data[page + 32:page + 64], "little")
            i = 0
            while i < 126:
                e = data[page + 64 + 32 * i:page + 96 + 32 * i]
                if (bitmap >> (2 * i)) & 3 != 0b10: i += 1; continue
                ns, typ, span, name = e[0], e[1], max(e[2], 1), e[8:24].split(b"\0")[0].decode(errors="replace")
                if want_ns and ns == 0 and typ == 0x01 and name == namespace: ns_index = e[24]
                if not want_ns and ns == ns_index and typ == 0x21 and name == key:
                    size = struct.unpack("<H", e[24:26])[0]
                    start = page + 64 + 32 * (i + 1)
                    found.append((seq, data[start:start + size].split(b"\0")[0].decode(errors="replace")))
                i += span
        if ns_index is None: return None
    return max(found)[1] if found else None


def default_gateway():
    """(interface, gateway IP, gateway MAC) of the default route, from route(8) and arp(8)."""
    route = subprocess.run(["route", "-n", "get", "default"], capture_output=True, text=True).stdout
    fields = dict(l.strip().split(": ", 1) for l in route.splitlines() if ": " in l)
    ip, iface = fields.get("gateway"), fields.get("interface")
    mac = None
    if ip:
        words = subprocess.run(["arp", "-n", ip], capture_output=True, text=True).stdout.split()
        if "at" in words:
            octets = words[words.index("at") + 1].split(":")
            if len(octets) == 6 and all(o and len(o) <= 2 for o in octets):
                mac = ":".join(f"{int(o, 16):02x}" for o in octets)
    return iface, ip, mac


def lan_checks():
    """What must hold before the twin goes on the LAN (ADR-TWIN-02 §4.2). Exits with the reason."""
    import socket
    if not os.path.exists(LAN_SOCKET):
        sys.exit(f"{LAN_SOCKET}: no such socket\n\n{LAN_INSTALL}")
    try:
        s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM); s.settimeout(2); s.connect(LAN_SOCKET); s.close()
    except OSError as e:
        sys.exit(f"{LAN_SOCKET}: {e}\n\n{LAN_INSTALL}")
    # The home guard: the daemon bridges whatever network en0 is on, so the twin goes out only on
    # the one recorded at home.
    if not os.path.exists(LAN_STATE):
        sys.exit(f"no {LAN_STATE}: run `twin.py lan-setup` once at home first")
    want = dict(l.split("=", 1) for l in open(LAN_STATE).read().split() if "=" in l)
    iface, ip, mac = default_gateway()
    here = {"interface": iface, "gateway_ip": ip, "gateway_mac": mac}
    wrong = [k for k in ("interface", "gateway_ip", "gateway_mac") if want.get(k) != here[k]]
    if wrong:
        sys.exit(f"not the home network ({', '.join(wrong)} differ from {LAN_STATE}): the twin stays off this LAN")
    name = nvs_string(FLASH, "pcmonitor", "deviceName") if os.path.exists(FLASH) else None
    if not (name or "").startswith("TWIN-"):
        sys.exit(f"the twin's name is {name or 'the default (none stored)'}, not TWIN-...: rename it first in a normal run, "
                 f"so the router and HA can tell it from the panel:\n  curl -X POST -d '{{\"name\":\"TWIN-NickoScopeMatrix-64x128-01\"}}' "
                 f"http://127.0.0.1:8080/api/rename   (then restart the twin)")
    print(f"LAN: {LAN_SOCKET}, home network ({ip} on {iface}), name {name}", file=sys.stderr)


def cmd_lan_setup(a, _):
    iface, ip, mac = default_gateway()
    if not (ip and mac):
        sys.exit(f"no default gateway with a known MAC (route: {ip}, arp: {mac}); ping the router once and retry")
    if iface != LAN_IFACE:
        sys.exit(f"the default route goes through {iface}, not {LAN_IFACE}, the interface the daemon bridges")
    os.makedirs(STATE, exist_ok=True)
    with open(os.open(LAN_STATE, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600), "w") as f:
        f.write("# twin.py lan-setup: the home network, the guard for run --lan. Not in any repository.\n")
        f.write(f"interface={iface}\ngateway_ip={ip}\ngateway_mac={mac}\n")
    print(f"recorded the home network: gateway {ip} ({mac}) on {iface} -> {LAN_STATE}")


# ---- the web flasher's copy for the twin ----------------------------------------------------------
# ESP Web Tools pinned to the version the shim was written against (twin-serial.js). docs/index.html
# asks unpkg for a 10.x: @10 (whatever 10.x is current) before main c9acf5f, @10.4.0 since; the twin's
# copy asks for this one either way (FLASHER_EDITS), and a page that moves to another major version
# stops the build.
EWT_VERSION = "10.4.0"
EWT_SCRIPT = re.compile(r"https://unpkg\.com/esp-web-tools@10(?:\.\d+){0,2}/")
# docs/flasher.js BOARDS.waveshare.firmware: the <firmware> in the names of the files the page asks for
FIRMWARE_ID = "waveshare"
# The parts the page writes, each at its own offset and nothing between them (docs/flasher.js
# buildManifest, since main 76c5ebd): the bootloader, the partition table, the OTA data that boots the
# app written, and the app itself, the OTA image. release.py puts them in docs/firmware/latest
# (write_flasher_parts, copy_ota_bin) beside the merged Full.bin, which the page no longer writes:
# its 0xFF over NVS (0x9000-0xDFFF) wiped the settings on an install without erase.
# Each: the offset, the file's name in firmware/latest/, and the words of its line in buildManifest.
FLASHER_PARTS = (
    (0x0, "AnimatedPixelClock-{fid}-{version}-bootloader.bin", "{ path: part('bootloader'), offset: 0x0 }"),
    (0x8000, "AnimatedPixelClock-{fid}-{version}-partitions.bin", "{ path: part('partitions'), offset: 0x8000 }"),
    (0xE000, "AnimatedPixelClock-{fid}-{version}-otadata.bin", "{ path: part('otadata'), offset: 0xE000 }"),
    (0xF10000, "AnimatedPixelClock-{fid}-{version}-sense.bin", "{ path: part('sense'), offset: 0xF10000 }"),
    (0x10000, "OTA_ONLY_firmware-{version}-{fid}.bin",
     "{ path: url(`OTA_ONLY_firmware-${version}-${board.firmware}.bin`), offset: 0x10000 }"),
)
# The Sense module's firmware lies in a partition of its own since the layout of 2.22; a release before that has
# neither. Its part is then left out here, and its line out of the twin's copy of flasher.js (flasher_js).
SENSE_AT = 0xF10000
# What must stand in docs/flasher.js, once each, for FLASHER_PARTS to be the files it asks for: the
# board's firmware id, the directory, how part() names the first three, and each part's line. A
# flasher.js that asks for other files stops the build (flasher_js_check), as FLASHER_EDITS does for
# index.html, instead of a copy whose page gets 404 for a part.
FLASHER_JS_ANCHORS = (
    f"firmware: '{FIRMWARE_ID}',",
    "const url = (name) => new URL(`firmware/latest/${name}`, location.href).href;",
    "const part = (label) => url(`AnimatedPixelClock-${board.firmware}-${version}-${label}.bin`);",
    *(line for _, _, line in FLASHER_PARTS),
)
GENERATED = ".twin-generated"
# The twin's own files beside the public page, from tools/twin/flasher/
FLASHER_FILES = ("twin-serial.js", "twin-lang.js", "selftest.html")
# What each built-in screen of this firmware shows and how it is driven, in English and Russian: the
# panel page's "This screen" block under the panel reads it (a page served without it hides the block).
# Lua effects are not in it: each describes itself in its script's header (gallery/README.md).
SCREENS = os.path.join(HERE, "screens.json")
# The twin's note over the public page, in the language of the twin's pages (flasher/twin-lang.js:
# ?lang=, then localStorage['twin-lang'], then English), with the EN · RU switch and the link back to
# the panel, which carries ?lang= of the language in force. The public page is English and stays so:
# only the note and the title's prefix switch. The note is written in English (the default); the
# script right after it puts it in the page's language before anything is drawn.
BANNER_TEXT = {
    "en": {"note": "Flasher copy for the virtual twin: Install → “Twin” flashes the emulator on this Mac, "
                   "“Board over USB” a real board.",
           "panel": "Twin panel", "group": "Language", "title": "Twin · "},
    "ru": {"note": "Копия прошивальщика для виртуального двойника: Install → «Двойник» прошивает эмулятор "
                   "на этом Mac, «Плата по USB» — настоящую плату.",
           "panel": "Панель двойника", "group": "Язык", "title": "Двойник · "},
}
_BANNER_SCRIPT = """(function () {
  'use strict';
  const L = window.twinLang, bar = document.getElementById('twin-banner');
  if (!L || !bar) return;
  const TEXT = %s;
  const base = document.title.startsWith(TEXT.en.title) ? document.title.slice(TEXT.en.title.length) : document.title;
  const group = bar.querySelector('[data-twin="group"]'), link = bar.querySelector('[data-twin="panel"]');
  L.bindSwitch(group);
  L.watch((lang) => {
    const t = TEXT[lang];
    bar.lang = lang;
    bar.querySelector('[data-twin="note"]').textContent = t.note;
    link.textContent = t.panel;
    link.setAttribute('href', '../panel.html?lang=' + lang);
    group.setAttribute('aria-label', t.group);
    for (const b of group.querySelectorAll('button[data-lang]')) {
      const on = b.dataset.lang === lang;
      b.style.background = on ? '#f4f0e7' : 'transparent';
      b.style.color = on ? '#1d1b16' : '#f4f0e7';
    }
    document.title = t.title + base;
  });
})();
"""


def _banner() -> str:
    """The note as the page starts: English, the EN button pressed; then its script."""
    t = BANNER_TEXT["en"]

    def button(code, name, on):
        colors = "background:#f4f0e7;color:#1d1b16" if on else "background:transparent;color:#f4f0e7"
        return (f'<button type="button" data-lang="{code}" lang="{code}" title="{name}" aria-pressed="{str(on).lower()}" '
                'style="font:600 12px/1.4 system-ui,-apple-system,sans-serif;letter-spacing:.04em;margin:0;padding:1px 7px;'
                f'border:1px solid rgba(244,240,231,.45);border-radius:5px;cursor:pointer;{colors}">{code.upper()}</button>')
    text = json.dumps(BANNER_TEXT, ensure_ascii=False).replace("</", "<\\/")
    return ('<div id="twin-banner" role="note" lang="en" style="background:#1d1b16;color:#f4f0e7;'
            'font:14px/1.45 system-ui,-apple-system,sans-serif;padding:8px 16px;text-align:center">'
            f'<span data-twin="note">{escape(t["note"])}</span> '
            f'<a data-twin="panel" href="../panel.html?lang=en" style="color:#f0b429;white-space:nowrap">{escape(t["panel"])}</a> '
            f'<span data-twin="group" role="group" aria-label="{escape(t["group"])}" '
            'style="display:inline-block;white-space:nowrap;margin-left:10px">'
            + button("en", "English", True) + '<span aria-hidden="true" style="padding:0 4px;opacity:.6">·</span>'
            + button("ru", "Русский", False) + '</span></div>\n'
            '<script>\n' + _BANNER_SCRIPT % text + '</script>')


BANNER = _banner()
# (anchor, replacement): each anchor - a string, or a pattern - must occur exactly once in
# docs/index.html, so a change to the public page that moves one stops the build instead of leaving a
# half-made copy.
FLASHER_EDITS = (
    # first in <head>, a classic script: it must run before ESP Web Tools' module (twin-serial.js);
    # then the language of the twin's note and chooser (twin-lang.js)
    ('<meta charset="utf-8">', '<meta charset="utf-8">\n  <script src="twin-serial.js"></script>\n'
                               '  <script src="twin-lang.js"></script>'),
    (EWT_SCRIPT, f"https://unpkg.com/esp-web-tools@{EWT_VERSION}/"),
    # English until the note's script puts the title in the page's language
    ("<title>", "<title>" + BANNER_TEXT["en"]["title"]),
    ("<body>", "<body>\n" + BANNER),
)


def flasher_index(html: str) -> str:
    """docs/index.html as the twin serves it: the navigator.serial shim, the twin's language, ESP Web
    Tools pinned, a title and a note that say whose page it is (the note in English or Russian, with
    its EN · RU switch). Nothing else changes; flasher.js is copied as is (flasher_js_check)."""
    for old, new in FLASHER_EDITS:
        if isinstance(old, re.Pattern):
            html, n = old.subn(lambda _m: new, html)
            what = old.pattern
        else:
            n = html.count(old)
            html = html.replace(old, new)
            what = old
        if n != 1:
            raise ValueError(f"docs/index.html: {what!r} occurs {n} times, not once; the twin's copy of the page "
                             "would be wrong, so update FLASHER_EDITS in tools/twin/twin.py")
    return html


def flasher_js_check(js: str) -> None:
    """docs/flasher.js must ask for the files FLASHER_PARTS names, at their offsets, and for nothing else."""
    for anchor in FLASHER_JS_ANCHORS:
        n = js.count(anchor)
        if n != 1:
            raise ValueError(f"docs/flasher.js: {anchor!r} occurs {n} times, not once; the page would ask for files "
                             "the twin's copy does not have, so update FLASHER_PARTS in tools/twin/twin.py")
    n = js.count("offset: 0x")
    if n != len(FLASHER_PARTS):
        raise ValueError(f"docs/flasher.js: {n} parts with an offset, FLASHER_PARTS has {len(FLASHER_PARTS)}; "
                         "update FLASHER_PARTS in tools/twin/twin.py")


def flasher_js(js: str, sense: bool) -> str:
    """The twin's copy of docs/flasher.js: as it is, or without the line of the Sense's part."""
    if sense:
        return js
    word = next(line for at, _, line in FLASHER_PARTS if at == SENSE_AT)
    return "".join(x for x in js.splitlines(keepends=True) if word not in x)


def image_length(data: bytes, at: int = 0):
    """The length of the ESP32-S3 image (a bootloader or an app) at AT in DATA, read the way esptool 4.9.0
    reads one (esptool/bin_image.py, ESP32FirmwareImage.__init__ and read_checksum): the 8-byte header
    (magic 0xE9, the number of segments), the 16-byte extended header (chip id at +12, 9 for the ESP32-S3:
    targets/esp32s3.py IMAGE_CHIP_ID; its last byte 1 when a SHA-256 digest follows), each segment (an
    8-byte header - load address, length - and its bytes), the padding and the checksum byte that end on
    a 16-byte boundary (align_file_position), then the 32-byte digest. None if DATA has no such image at
    AT or it runs past DATA's end."""
    if len(data) < at + 24 or data[at] != 0xE9 or int.from_bytes(data[at + 12:at + 14], "little") != 9:
        return None
    pos = at + 24
    for _ in range(data[at + 1]):
        if pos + 8 > len(data):
            return None
        pos += 8 + int.from_bytes(data[pos + 4:pos + 8], "little")
    pos += 16 - (pos - at) % 16
    if data[at + 23] == 1:
        pos += 32
    return pos - at if pos <= len(data) else None


def merged_parts(img: bytes, what: str) -> list:
    """The parts of the merged image IMG (named WHAT in messages), in FLASHER_PARTS' order, as release.py
    writes them from the build: the bootloader to its image's end; the partition table, 0xC00 bytes
    (ESP_PARTITION_TABLE_MAX_LEN, the size of the release's partitions.bin); the otadata partition; the
    Sense module's firmware, which ends the image, or None if it has none (before 2.22); the app to its image's end.
    release.py's Full.bin is these at their offsets with 0xFF between them (merge_segments), so they come
    back byte for byte. Exits when IMG is laid out otherwise than the
    page writes it: the page's offsets are fixed."""
    boot = image_length(img, 0)
    table = partitions(img)
    ota = next((p for p in table if p[0] == 1 and p[1] == 0), None)
    apps = app_partitions(table)
    app = image_length(img, APP0)
    if boot is None or boot > 0x8000:
        sys.exit(f"{what}: no ESP32-S3 bootloader image at 0x0 that ends before the partition table at 0x8000")
    if ota is None or (ota[2], ota[3]) != (0xE000, 0x2000):
        sys.exit(f"{what}: no otadata partition of 8 KiB at 0xe000, where the page writes the OTA data")
    if not apps or apps[0][2] != APP0:
        sys.exit(f"{what}: no ota_0 partition at {APP0:#x}, where the page writes the app")
    if app is None or app > apps[0][3]:
        sys.exit(f"{what}: no whole ESP32-S3 app image at {APP0:#x} that fits {apps[0][4]}")
    sense = next((p for p in table if p[0] == 1 and p[4] == "sense"), None)
    if len(img) > SENSE_AT and (sense is None or sense[2] != SENSE_AT or len(img) > SENSE_AT + sense[3]):
        sys.exit(f"{what}: goes on past {SENSE_AT:#x}, but there is no sense partition there that holds it")
    return [img[:boot], img[0x8000:0x8C00], img[0xE000:0x10000], img[SENSE_AT:] or None, img[APP0:APP0 + app]]


def release_sums(latest: str) -> dict:
    """{name: sha256 hex} from LATEST/SHA256SUMS.txt (release.py write_checksums: `<hex>  <name>`)."""
    path = os.path.join(latest, "SHA256SUMS.txt")
    if not os.path.exists(path):
        sys.exit(f"{path} is missing: the release's files cannot be checked")
    sums = {}
    with open(path) as f:
        for line in f:
            if line.strip():
                h, name = line.split(None, 1)
                sums[name.strip().lstrip("*")] = h.lower()
    return sums


def checked(latest: str, name: str, sums: dict) -> bytes:
    """LATEST/NAME, whose SHA-256 must be the one SHA256SUMS.txt gives it."""
    import hashlib
    path = os.path.join(latest, name)
    if not os.path.exists(path):
        sys.exit(f"{path} is missing: docs/firmware/latest does not hold the release the page offers")
    with open(path, "rb") as f:
        data = f.read()
    if name not in sums:
        sys.exit(f"{path}: not in SHA256SUMS.txt")
    if hashlib.sha256(data).hexdigest() != sums[name]:
        sys.exit(f"{path}: not the checksum in SHA256SUMS.txt")
    return data


def flasher_firmware(image=None, version=None):
    """(image, version): the merged image of what the twin's flasher offers - the release in
    docs/firmware/latest (its Full.bin, checked against SHA256SUMS.txt), or IMAGE under VERSION. A new
    chip starts from it (run, --flash-image); the page writes it in parts (flasher_parts)."""
    if image is None:
        if version is not None:
            sys.exit("--flasher-version goes with --flasher-image")
        latest = os.path.join(DOCS, "firmware", "latest")
        with open(os.path.join(latest, "VERSION")) as f:
            version = f.read().strip()
        name = f"AnimatedPixelClock-{FIRMWARE_ID}-{version}-Full.bin"
        image = os.path.join(latest, name)
        if not os.path.exists(image):
            sys.exit(f"{image} is missing: docs/firmware/latest has VERSION {version} but not its image")
        checked(latest, name, release_sums(latest))
        return image, version
    if not version:
        sys.exit("--flasher-image needs --flasher-version (the name the page shows and builds the file name from)")
    if not re.fullmatch(r"[A-Za-z0-9._-]+", version):
        sys.exit(f"--flasher-version {version!r}: letters, digits, '.', '_' and '-' only (it becomes a file name)")
    with open(image, "rb") as f:
        head = f.read(0x8002)
    if head[:1] != b"\xe9" or head[0x8000:0x8002] != b"\xaa\x50":
        sys.exit(f"{image}: not a merged image (bootloader at 0x0, partition table at 0x8000); the page's parts "
                 "are cut from one")
    return image, version


def flasher_parts(image=None, version=None):
    """(version, [(name, bytes)]): the files the twin's flasher page writes (FLASHER_PARTS), in its order.
    The release: docs/firmware/latest's own part files, each checked against SHA256SUMS.txt and against
    the same part cut from the release's Full.bin (merged_parts), so the page writes byte for byte what
    the public flasher writes and a new chip of the engine (--flash-image) starts from the same firmware.
    IMAGE: a merged image under VERSION, cut into its parts."""
    release = image is None
    image, version = flasher_firmware(image, version)
    with open(image, "rb") as f:
        cut = merged_parts(f.read(), image)
    rows = [(at, name.format(fid=FIRMWARE_ID, version=version), part)
            for (at, name, _), part in zip(FLASHER_PARTS, cut) if part is not None]
    if release:
        latest = os.path.dirname(image)
        sums = release_sums(latest)
        for offset, name, part in rows:
            if checked(latest, name, sums) != part:
                sys.exit(f"{os.path.join(latest, name)} is not the part at {offset:#x} of {image}: the release's files "
                         "disagree, so the page and a new chip would get different firmware")
    return version, [(name, part) for _, name, part in rows]


def build_web(dest, image=None, version=None):
    """Make DEST: the engine's web/ (panel.html and the rest), screens.json beside panel.html (SCREENS),
    and flasher/ with the page from docs/ (flasher_index), flasher.js (flasher_js_check), styles.css,
    img/, the twin's own files (FLASHER_FILES: the shim, the language, the self-test page) and in
    firmware/latest/ the parts the page writes (flasher_parts), VERSION and SHA256SUMS.txt of the parts.
    Everything is read and checked before DEST is touched. Made again on every run; DEST must be absent
    or made by this function. Returns the firmware version offered."""
    version, parts = flasher_parts(image, version)
    with open(os.path.join(DOCS, "index.html"), encoding="utf-8") as f:
        page = flasher_index(f.read())
    with open(os.path.join(DOCS, "flasher.js"), encoding="utf-8") as f:
        js = f.read()
    flasher_js_check(js)
    js = flasher_js(js, any(name.endswith("-sense.bin") for name, _ in parts))
    if os.path.lexists(dest):
        if not os.path.exists(os.path.join(dest, GENERATED)):
            sys.exit(f"{dest} exists and was not made by twin.py; move it away (it is rebuilt on every run)")
        shutil.rmtree(dest)
    shutil.copytree(os.path.join(ENGINE, "web"), dest)
    with open(os.path.join(dest, GENERATED), "w") as f:
        f.write("made by tools/twin/twin.py on every run with --web; edits here are lost\n")
    shutil.copy2(SCREENS, dest)
    fl = os.path.join(dest, "flasher")
    fw = os.path.join(fl, "firmware", "latest")
    os.makedirs(fw)
    with open(os.path.join(fl, "index.html"), "w", encoding="utf-8") as f:
        f.write(page)
    shutil.copy2(os.path.join(DOCS, "styles.css"), fl)
    with open(os.path.join(fl, "flasher.js"), "w", encoding="utf-8") as f:
        f.write(js)
    shutil.copytree(os.path.join(DOCS, "img"), os.path.join(fl, "img"))
    for name in FLASHER_FILES:
        shutil.copy2(os.path.join(FLASHER_SRC, name), fl)
    import hashlib
    for name, data in parts:
        with open(os.path.join(fw, name), "wb") as f:
            f.write(data)
    with open(os.path.join(fw, "VERSION"), "w") as f:
        f.write(version + "\n")
    with open(os.path.join(fw, "SHA256SUMS.txt"), "w") as f:     # as release.py writes it: sorted, LF
        f.write("".join(f"{hashlib.sha256(data).hexdigest()}  {name}\n" for name, data in sorted(parts)))
    return version


def cmd_run(a, extra):
    os.makedirs(STATE, exist_ok=True)
    if (a.flasher_image or a.flasher_version) and not a.web:
        sys.exit("--flasher-image and --flasher-version go with --web (the flasher page is served there)")
    if a.lan:                                   # before --fresh or --blank could touch the flash
        if a.fresh or a.blank:
            sys.exit("--lan with --fresh/--blank: a new chip has no TWIN- name yet; name it in a normal run first")
        if not os.path.exists(WIFI):
            sys.exit("--lan needs the virtual AP: twin.py wifi SSID PASSWORD first")
        lan_checks()
    if (a.fresh or a.blank) and os.path.exists(FLASH):
        # The old chip is kept, never just deleted: it holds what the firmware stored (Wi-Fi, settings,
        # the remote's codes, Lua effects, and on the owner's twin the broker credentials).
        import time
        keep = os.path.join(STATE, "backup", time.strftime("flash-%Y%m%d-%H%M%S.bin"))
        os.makedirs(os.path.dirname(keep), exist_ok=True)
        os.replace(FLASH, keep)
        print(f"the old flash chip is kept as {keep}", file=sys.stderr)
    # --blank: no image, so the flash file starts erased (0xFF) and the ROM finds nothing to boot.
    # An existing flash file wins over the image (esp32sim --flash-persist), so the image only
    # matters for a new chip.
    image = None if a.blank else (IMAGE or flasher_firmware()[0])
    boots = FLASH if os.path.exists(FLASH) else image   # what the chip starts from; None when --blank
    elf = ELF or (symbols_for(boots) if boots else None)
    if elf is None and boots:
        print(f"no symbols: no {FW}/*/firmware.elf matches the firmware the chip boots (the SHA-256 in its app "
              "descriptor); crash reports show addresses only. Put the build's firmware.elf there, or set TWIN_ELF",
              file=sys.stderr)
    args = [EXE, "--board", "panel", "--boot", "rom", "--rom", ROM, *(["--flash-image", image] if image else []),
            "--flash-mb", str(FLASH_MB), "--flash-id", FLASH_ID, "--psram-mb", "16",
            "--efuse-regs", EFUSE, *(["--elf", elf] if elf else []), "--console", "usb", "--no-dump",
            "--flash-persist", FLASH, "--mac", a.mac]
    ssid = pw = None
    if os.path.exists(WIFI):
        ssid, pw = (open(WIFI).read().splitlines() + ["", ""])[:2]
        args += ["--wifi", wifi_spec(ssid, pw)]   # checked again: wifi.txt may have been edited by hand
        if a.lan:
            # its own address from the router; nothing forwarded to 127.0.0.1
            args += ["--net", f"bridge:{LAN_SOCKET}"]
        else:
            # The portal, the API and the UDP port, from the Mac only (127.0.0.1), as on the LAN.
            args += ["--hostfwd", f"tcp:{a.http}-80", "--hostfwd", f"udp:{a.udp}-4210"]
        if a.provision:
            args += ["--serial-hex", improv_hex(ssid, pw)]
    if a.web:
        version = build_web(WEB, a.flasher_image, a.flasher_version)
        args += ["--web", str(a.web), "--web-dir", WEB]
        portal = f"http://<the IP Address line>/ (discover.py --mac {a.mac})" if a.lan else f"http://127.0.0.1:{a.http}/"
        print(f"the panel: http://127.0.0.1:{a.web}/panel.html   its portal: {portal}\n"
              f"the flasher ({version}): http://127.0.0.1:{a.web}/flasher/index.html", file=sys.stderr)
    if a.seconds:
        args += ["--max-seconds", str(a.seconds)]
    if a.png:
        args += ["--tft-png", a.png]
    if a.cpi:
        args += ["--cpi", a.cpi]
    if a.sense:
        args += ["--sense"]
    if a.sd:
        args += ["--sd", os.path.join(STATE, "sdcard.img")]
    if a.web and a.open:
        # Open the page once the engine's web server answers (macOS `open`).
        import threading, time, urllib.request
        def opener():
            for _ in range(60):
                try:
                    urllib.request.urlopen(f"http://127.0.0.1:{a.web}/panel.html", timeout=1); break
                except Exception:
                    time.sleep(0.5)
            subprocess.run(["open", f"http://127.0.0.1:{a.web}/panel.html"])
        threading.Thread(target=opener, daemon=True).start()
        sys.exit(subprocess.call(args + extra))
    os.execv(EXE, args + extra)


def cmd_flash(a, _):
    data = open(a.image, "rb").read()
    if a.at:
        at = int(a.at, 0)
    elif data[:1] == b"\xe9" and len(data) > 0x10000 and data[0x8000:0x8002] == b"\xaa\x50":
        at = 0x0                  # a merged image: bootloader, partition table, otadata and app
    elif data[:1] == b"\xe9" and data[0x20:0x24] == APP_DESC_MAGIC:
        at = APP0                 # an app image
    else:
        sys.exit(f"{a.image}: neither a merged image nor an app image, so give its address with --at, as esptool "
                 "needs: in this build's merged.bin the bootloader is at 0x0 and the partition table at 0x8000")
    if not os.path.exists(FLASH):
        sys.exit("no twin flash yet: run the twin once (it creates it), or pass --fresh to run")
    size = os.path.getsize(FLASH)
    if at + len(data) > size:
        sys.exit(f"{a.image}: {len(data)} bytes at {at:#x} do not fit the {size >> 20} MB flash")
    with open(FLASH, "r+b") as f:
        f.seek(at)
        f.write(data)
        print(f"wrote {len(data)} bytes at {at:#x} into {FLASH}")
        f.seek(0)
        table = partitions(f.read(0x8C00))
        apps = app_partitions(table)
        ota = next((p for p in table if p[0] == 1 and p[1] == 0), None)
        slot = next((i for i, p in enumerate(apps) if p[2] == at), None)
        if ota is None or slot is None:
            return
        if slot == 0 and ota[3] >= len(BOOT_APP0):
            # pio upload writes boot_app0.bin with every app: after an OTA (app1 selected) an app
            # written to app0 alone would never run (tools/flash/README.md:77).
            f.seek(ota[2])
            f.write(BOOT_APP0)
            print(f"otadata at {ota[2]:#x} set to boot {apps[0][4]} (boot_app0.bin, as pio upload writes it)")
            return
        f.seek(ota[2])
        active = boot_slot(f.read(0x2000), len(apps))
        if active != slot:
            print(f"note: otadata still starts {apps[active][4]}; this image in {apps[slot][4]} runs only once "
                  "an OTA selects it", file=sys.stderr)


def cmd_wifi(a, _):
    wifi_spec(a.ssid, a.password)   # refuse before writing what the engine cannot take
    os.makedirs(STATE, exist_ok=True)
    with open(WIFI, "w") as f:
        f.write(f"{a.ssid}\n{a.password}\n")
    print(f"the virtual AP is '{a.ssid}'; add --provision to the next run to hand it over by Improv")


def cmd_erase(a, _):
    if os.path.exists(FLASH):
        os.remove(FLASH)
    print("the twin's flash is erased; the next run writes the image into a new chip")


def differing(a: bytes, b: bytes, block=4096):
    """[start, end) ranges where A and B differ, over the shorter of the two."""
    n, out, i = min(len(a), len(b)), [], 0
    while i < n:
        j = min(n, i + block)
        if a[i:j] == b[i:j]:
            i = j
            continue
        for k in range(i, j):
            if a[k] != b[k]:
                if out and out[-1][1] == k:
                    out[-1][1] = k + 1
                else:
                    out.append([k, k + 1])
        i = j
    return [tuple(r) for r in out]


def cmd_verify(a, _):
    image = a.image or flasher_firmware()[0]
    with open(image, "rb") as f:
        img = f.read()
    if not os.path.exists(FLASH):
        sys.exit("no twin flash yet: run the twin once")
    with open(FLASH, "rb") as f:
        flash = f.read(len(img))
    table = partitions(img)
    if not table:
        sys.exit(f"{image}: no partition table at 0x8000, so not a merged image")

    def home(off):
        return next((p for p in table if p[2] <= off < p[2] + p[3]), None)
    bad, data = [], {}
    for lo, hi in differing(img, flash):
        p = home(lo)
        if p is not None and p[0] == 1 and hi <= p[2] + p[3]:   # a data partition (type 1)
            data[p[4]] = data.get(p[4], 0) + hi - lo
        else:
            bad.append((lo, hi, p[4] if p else "no partition (bootloader, table)"))
    print(f"{FLASH} against {image} ({len(img)} bytes)")
    for label, n in data.items():
        print(f"  {label}: {n} bytes differ (a data partition: the firmware's own)")
    for lo, hi, where in bad:
        print(f"  DIFFERENT {lo:#x}..{hi:#x} ({hi - lo} bytes) in {where}")
    print("the same outside the data partitions" if not bad else f"{len(bad)} range(s) differ outside the data partitions")
    sys.exit(1 if bad else 0)


def main():
    argv = sys.argv[1:]
    extra = []
    if "--" in argv:
        i = argv.index("--")
        argv, extra = argv[:i], argv[i + 1:]
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    r = sub.add_parser("run")
    r.add_argument("--web", type=int)
    r.add_argument("--sd", action="store_true", help="an SD card in the slot: state/sdcard.img, made 2 GB of FAT32 if it is not there")
    r.add_argument("--sense", action="store_true", help="a Sense module on the header: its air, knob and LED strip on the page")
    r.add_argument("--seconds", type=float)
    r.add_argument("--png")
    r.add_argument("--open", action="store_true", help="with --web, open the panel page in the browser")
    r.add_argument("--mac", default=MAC, help=f"the twin's station MAC (default {MAC})")
    r.add_argument("--cpi", default="2.45", help="cycles per instruction; 2.45 fits the panel's Lua draw times "
                   "(calibrate.py: the 10 fitted scenes then run -12%% to +30%% against the panel's times, "
                   "slowest on text; validate.py: 3 held-out effects within about 16%%); 1 = the engine's full speed")
    r.add_argument("--fresh", action="store_true", help="a new chip written with the image")
    r.add_argument("--blank", action="store_true", help="a new chip with nothing on it, for the web flasher")
    r.add_argument("--flasher-image", help="with --web: a merged image the flasher offers, cut into the parts the page "
                   "writes (default: the release's parts in docs/firmware/latest)")
    r.add_argument("--flasher-version", help="with --flasher-image: its version, as the page shows it")
    r.add_argument("--provision", action="store_true", help="send the Wi-Fi pair over Improv at boot")
    r.add_argument("--http", type=int, default=8080, help="the twin's port 80 on 127.0.0.1 (default 8080)")
    r.add_argument("--udp", type=int, default=4210, help="the twin's UDP 4210 on 127.0.0.1")
    r.add_argument("--lan", action="store_true", help="on the home network with its own IP (socket_vmnet bridge); "
                   "no ports on 127.0.0.1 then, the portal is at the twin's own address")
    f = sub.add_parser("flash")
    f.add_argument("image")
    f.add_argument("--at")
    w = sub.add_parser("wifi")
    w.add_argument("ssid")
    w.add_argument("password", help='"" for an open network')
    sub.add_parser("erase")
    sub.add_parser("lan-setup")
    v = sub.add_parser("verify")
    v.add_argument("image", nargs="?", help="a merged image (default: the flasher's, docs/firmware/latest)")
    a = ap.parse_args(argv)
    {"run": cmd_run, "flash": cmd_flash, "wifi": cmd_wifi, "erase": cmd_erase, "lan-setup": cmd_lan_setup,
     "verify": cmd_verify}[a.cmd](a, extra)


if __name__ == "__main__":
    main()
