# NickoScope-Matrix 2.58.0

The first release under the project's own name. **NickoScope-Matrix is based on
[AnimatedPixelClock](https://github.com/Keralots/AnimatedPixelClock) by Keralots** and began as a fork of it in
September 2026; it has been developed on its own since. His clocks, screensavers and visualizer are all still here.
What came from where: [NOTICE.md](https://github.com/NickoScope/NickoScope-Matrix/blob/main/NOTICE.md).

This release is for the **Waveshare ESP32-S3-RGB-Matrix** board driving a 128x64 HUB75 panel, the only board it has
been tested on.

## Before you update from 2.7.14 or older

- **The repository was renamed** (it was `NickoScope/AnimatedPixelClock`). A panel on 2.57.0 or older looks for new
  versions at the old address and will not offer this one by itself: take the file from this page.
- **The flash layout changed in 2.13.0** (7.5 MB for the program, 4 MB for the Sense module's firmware, 12.9 MB of
  files). A panel still on the old layout takes `OTA_ONLY_...` in its portal and works, but has no place to keep
  the module's firmware. The layout itself changes only over USB: the web installer at
  <https://nickoscope.github.io/NickoScope-Matrix/> (uploaded screens and clips are not carried over), or
  `tools/flash`, which carries them.

## What is new since 2.7.14

- **An agent on the panel.** Ask Claude from a phone; the answer comes with a screen drawn for it. Your
  own key and a PIN, entered on the panel; its skills and rules are files on the card, not in the firmware.
- **The Sense module** (XIAO ESP32S3 Sense on a wire): camera, microphones, the knob, a BME688 air sensor and an
  addressable LED strip. Its firmware lives inside the panel's and is updated by the panel when it differs.
- **Screens in Lua:** 50 places, a gallery on GitHub with previews, 83 transitions, an SDK the agent uses too.
- **Sound:** the board's loudspeaker, internet radio, a Music Assistant player, a MEDIA screen for players of the
  house, real instruments for the melodies, chimes.
- **Control:** an infrared remote taught key by key (15 keys), and commands by knocking on the case: six rhythms,
  each taught like a key.
- **Festive screens** by the calendar, a night clock, the board's clock chip with a battery, a crash journal on the
  card.
- **Drawing studio** (optional, a Home Assistant app): pictures and short clips for the panel, also for the agent.
- **A virtual twin**: the real firmware running on a Mac, with a virtual Sense module, LED strip and card.
- Russian and English on every page of the portal.

## In 2.58.0 itself

- The portal asks for new versions at the project's new address.
- A knock is no longer counted twice while the case rings.
- The remote's page names moved out of the radio's memory.
- The build without the agent compiles again.

## Files

| File | For |
|---|---|
| `firmware-v2.58.0-waveshare.bin` | a new board, or the old flash layout: the whole flash from 0x0 |
| `OTA_ONLY_firmware-v2.58.0-waveshare.bin` | a panel already on the new layout: drop it into the portal, Firmware page |
| `pc_stats_monitor_v4.exe` | the PC companion by Keralots, unchanged |
| `SHA256SUMS.txt` | checksums |
