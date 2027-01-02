# NickoScope-Matrix

**English** · [По-русски](README.ru.md)

A 128x64 RGB LED wall panel on the Waveshare ESP32-S3-RGB-Matrix board that you
can talk to. Ask Claude a question from your phone, and the answer comes with a
picture drawn for it, on the wall. Add a small camera module, and the panel can
look around, film, listen to the music in the room, tell you how clean the air
is and recognise the people you introduced to it.

It grew out of [AnimatedPixelClock](https://github.com/Keralots/AnimatedPixelClock) by Keralots,
a retro-arcade clock, and all of that is still here, with thanks. On top of it there are live screens
fed from the network, Lua effects uploaded over WiFi, a knob, an infrared remote
and a carousel, Home Assistant over MQTT, text in Latin and Cyrillic on every
screen, and an SDK that lets an AI agent drive the panel.

![Four drawings by Claude on the panel: a lighthouse in a storm, Saturn and its rings, the climate in the room, Tokyo at night in the rain](img/agent.png)

*Drawn by Claude for four questions put to the agent: "Draw a lighthouse in a
storm at night", "Why does Saturn have rings?", "What is the weather in the
room? Make it pretty", "Draw Tokyo at night in the rain". Each is a small
program that the panel animates; these are single frames.*

![Nine of the panel's screens: aquarium, world clock, flight board, rail board, markets, media player, football clock, room radar, Tetris clock](img/screens.png)

*The pages. Host renders of the panel's own frames, 128x64 scaled 3x. Top row: the Lua
aquarium, the world clock, the flight board. Middle: the rail board, the market
dashboard, the media player. Bottom: the football clock, the room radar and the
Tetris clock.*

- **Flash it from the browser:** [nickoscope.github.io/NickoScope-Matrix](https://nickoscope.github.io/NickoScope-Matrix/)
- **Releases:** [github.com/NickoScope/NickoScope-Matrix/releases](https://github.com/NickoScope/NickoScope-Matrix/releases/latest)
- **OCEANARIUM, the tank on the panel and how it works:** [in English](https://nickoscope.github.io/NickoScope-Matrix/oceanarium/en.html) · [по-русски](https://nickoscope.github.io/NickoScope-Matrix/oceanarium/)
- **Report a bug:** [issues](https://github.com/NickoScope/NickoScope-Matrix/issues)

## New in 2.58

The first release under the project's own name, and everything since 2.7.14 in it.

Since 2.15:

- **Sound.** The board's loudspeaker: internet radio, a player for Music Assistant, melodies played by recorded
  instruments, chimes, speech. Page `/sound`.
- **A MEDIA screen** for the players of the house through Home Assistant: what plays, the cover, the words of
  the song, favourites, and the knob as its remote.
- **A remote with fifteen keys**, each taught from any infrared remote and given a function; a key that opens a
  screen keeps it by name.
- **Commands by knocking on the case.** Six rhythms, each taught like a key: two quick knocks and two slow ones
  are two commands. The panel takes its own music out of what the sensor feels.
- **Fifty screens in Lua** instead of 36, 83 transitions between them, a gallery with previews.
- **Festive screens** that come by the calendar. Page `/holidays`.
- **A drawing studio** (optional, an app for Home Assistant): pictures and short clips made for the panel, for you
  and for the agent. See `tools/ha/panel_studio`.
- **The agent's skills and rules are files** on the card, added under your PIN; the firmware keeps no policy.
- **The virtual twin** has a virtual Sense module, an LED strip and a card.
- **The Sense module keeps no version of its own**: it is a part of this firmware, and the panel rewrites it only
  when its build differs from the one kept inside.

And in 2.15, all still here:

- **Claude on the panel.** Questions from a web page, answers with an animated
  drawing, web search, a long memory on the SD card. See [Ask Claude](#ask-claude).
- **Instant answers.** The time, the date, the room's readings and plain notes
  are answered by the panel itself, with no request to Claude.
- **Any drawing can stay.** Save it to the album, or make it one of the panel's screens.
- **Errands by the clock and by events.** "Remind me tomorrow at 9", a timer, an
  alarm, "every weekday at 7", `0 9 * * 1-5`, "when the air has been stale for ten
  minutes", "when the dollar is over 100". The panel does these itself, free;
  a question to Claude by the clock is paid and has a limit a day and a month. Page `/tasks`.
- **Sources, connectors, skills.** Any HTTP API that answers with JSON, MCP servers
  through Anthropic's connector, and your own `SKILL.md` notes on the SD card. Page `/links`.
- **A camera module**, the XIAO ESP32S3 Sense: photos, films with sound, a live
  picture, a microphone for the visualizer, face recognition that runs on the
  module, sensors on I2C. See [The Sense module](#the-sense-module-optional).
- **The room's climate** from a BME688 sensor, on the weather screen as well, with
  a little face for the air.
- **A start-up screen** that lists what was found and what works.
- **The SD card in the browser**: folders, upload, download, a private journal.
- **Light for the case**: an LED strip on the module, with effects, with effects
  Claude writes, or with the colours of whatever is on the screen.
- **A night clock** to sleep beside: thin red figures, as faint as you like.
  See [Night clock](#night-clock).
- **The board's own clock chip** gives the time before there is a network.
- **The module's firmware travels with the panel's**, and the panel updates it over
  the wire by itself.
- **Room to grow.** A new flash layout: 7.5 MB for the program instead of 4.5.
  See [the note on updates](#ota-updates).

![The start-up log, the crystal ball while Claude thinks, the weather screen with the room's air, the agent's page with its QR code](img/new.png)

*From the virtual twin: the start-up log, the crystal ball while Claude thinks,
the weather screen with the room's climate, and the page with the QR code that
opens the agent on a phone.*

**None of this needs to be used.** Without an Anthropic key the agent sleeps, and
without the module the panel works as it did before.

## Hardware

| Part | Notes |
|------|-------|
| Waveshare ESP32-S3-RGB-Matrix | ESP32-S3-WROOM-2 N32R16V: 32 MB octal flash, 16 MB octal PSRAM, a 2x8 HUB75 socket with on-board buffers, two USB-C sockets (USB and POWER), BOOT and RESET buttons, and an SHTC3 temperature and humidity sensor |
| 2x 64x64 HUB75E panels | Chained OUT to IN with the ribbon into one 128x64 canvas, 1/32 scan. The panels here are `RGB-Matrix-P2-64x64-B` with FM6124HJ column drivers; the firmware initialises them in FM6126A mode |
| 5V power | Each panel has its own power harness. The board has a USB-C socket marked POWER and 5V/GND posts |
| EC11 rotary knob (optional) | One knob with a push switch. Without it the carousel runs the panel by itself |
| microSD card (optional) | In the board's slot, FAT32. Holds the agent's memory, the album, faces and the video clips |
| Seeed XIAO ESP32S3 Sense (optional) | The camera module, on the four-pin header where the knob would be; the knob then moves to the module |
| M5Stack Unit ENV Pro, BME688 (optional) | Temperature, humidity, pressure and air of the room, on the module's I2C |

This is the only board this project is tested and released for. The firmware still
builds for the boards AnimatedPixelClock supports (ESP32-S3-WROOM-1 devkit, ESP32-S3-Zero,
Super Mini, wired by hand to the panels), but none of those has been flashed
here; for them, see [AnimatedPixelClock](https://github.com/Keralots/AnimatedPixelClock)
and its [wiring guide](docs/HUB75_WIRING.md).

## What is on the panel

The pages:

| Page | What it shows | Needs | Details |
|------|---------------|-------|---------|
| Clock | Fourteen animated clock styles, see [Clock styles](#clock-styles) | nothing | this file |
| World clock | A dotted world map with day, night and twilight, your cities, and home's time in home's zone | nothing | [src/worldclock](src/worldclock/README.md) |
| Flight board | Departures and arrivals for any airport, and flights you track | a FlightAware AeroAPI key, or Home Assistant | [src/flightboard](src/flightboard/README.md) |
| Rail board | Departures and arrivals for any National Rail station | a Realtime Trains token, or Home Assistant | [src/railboard](src/railboard/README.md) |
| Yacht radar | Vessels in six ports of the Riviera, Monaco to St Tropez: a sweeping plot over a chart of each and a vessel table | a free Pelyr key | [src/yachtradar](src/yachtradar/README.md) |
| Media | Now playing on a Home Assistant or Music Assistant player, and the knob as its remote | Home Assistant, MQTT | [src/media](src/media/README.md) |
| Markets | Indices, ticker, portfolio and holdings pages with an exchange tape | Home Assistant, MQTT | [src/market](src/market/README.md) |
| Lua effects | Up to 50 on a panel, loaded over the air; none are compiled in since 2.6.0. The gallery has the ones that used to be (football, snooker, snake and Tetris clocks, Minecraft, the room radar, La Gioconda) and more | nothing; the room radar needs a presence sensor over MQTT | [src/lua](src/lua/README.md), [gallery](gallery/README.md) |

The weather clock, the ambient screensavers (all but upstream's aquarium and
burning room, removed in 2.7.8), custom GIF animations, the PC monitor and the
audio visualizer from upstream are still in; they are described further down.

The board's own SHTC3 sensor reports temperature and humidity in `/api/info`, on
the portal's Clock page, and, on request, as two Home Assistant sensors
([src/climate](src/climate/README.md)).

### Lua effects over WiFi

A new screen is a Lua script, sent to the running panel in about a second: no
build, no flash, no reboot. The panel keeps **36** effects, each as big as it
needs (the filesystem's room, up to 512 KB since 2.6.3); since 2.6.0 none are compiled into the firmware, so a freshly flashed
panel starts with none and you add them from the portal's "Add from the
gallery". They survive reboots and OTA updates.

```bash
python3 tools/agent/gallery.py show aquarium      # one of the gallery's screens
```

From the web portal too (2.5.7), on the Effects & clips page: each effect has
a switch that keeps it in or out of the knob's walk and the carousel, uploaded
ones have Delete, and **Add from the gallery** lists this repository's
[gallery](gallery/README.md) with previews and sends the one you pick to the
panel; the browser fetches it from GitHub, the panel never goes out for it.

The [gallery](gallery/README.md) has an aquarium that reacts to people in the
room, OCEANARIUM (a public aquarium's tank of over a hundred kinds of sea life,
[how it works](https://nickoscope.github.io/NickoScope-Matrix/oceanarium/en.html)),
golf on real courses, a starship, the Bay of Cannes, La Gioconda, a laser that
writes the time, the day, the date and the weather on a brick wall (LASER
CLOCK), a flip board of seven-segment digits (KINETIC DIGITS LED) and a
kaleidoscope. Scripts are written and checked on the host first with
[`tools/luasim`](tools/luasim), which runs the same API the panel does.

The API does whole-screen work in C, where a Lua loop over 8,192 pixels would
take a frame and more. Since 2.7.4:
- `px.fade` and `px.blur` fade or soften the whole screen in 2-5 ms;
- `px.mode("add")` makes light add up;
- `px.palette`, `px.layer` and `px.show` give palettes and 8-bit layers, with
  palette cycling;
- `px.scroll` and `px.mirror` move or fold the screen;
- `px.weather()` and `px.city()` give an effect the weather and the home city.

Earlier releases added sprites (`px.grab`, `px.blit`), the effect's button
(`px.button`), snapshots and 3D ground. The full list, with what each call
costs on the panel, is in [`tools/luasim/README.md`](tools/luasim/README.md)
and [AGENTS.md](AGENTS.md).

### Text: Latin and Cyrillic, on every screen

Everything the panel draws as text is UTF-8, in both of its fonts (the classic
5x7 and the small Picopixel), capitals and lowercase: banners, cards, media
titles, the boards, city and airport names, the original clock screens, and Lua
effects (`px.text(x, y, s, r, g, b, "5x7")`). Write Russian as it is. The
Cyrillic comes from the public-domain X11 misc-fixed fonts, sized to the Latin
it stands beside; anything the fonts cannot draw shows as a solid block rather
than vanishing. Details and tests: [AGENTS.md](AGENTS.md), section 8.

### The knob, the remote and the carousel

Turn the knob to walk every clock style, then every page. Click enters a page
that has controls of its own, such as the media remote, and click again leaves
it. An infrared receiver on the BOOT button's line adds a remote beside the
knob: fifteen keys you teach in the portal, each with a function you choose
([src/ir](src/ir/README.md)). The board's motion sensor adds commands by knocking on the case: six rhythms, taught
the same way (portal, card "Knocks"). Leave the knob alone for 60 seconds and the carousel
takes over, showing each page and each clock style for 15 seconds. Both numbers
can be changed in the web portal.

### Home Assistant

The panel talks to Home Assistant over MQTT, through one connection shared by
every page. It has no default broker: it connects only after you give it one in
the portal. Without Home Assistant the clock, world clock, flight board, rail
board, yacht radar and Lua effects all work on their own; the media and market
pages and the room radar need it. The Home Assistant side of each page (the
AppDaemon apps) lives next to it under [`tools/`](tools).

### An SDK for AI agents

[`tools/agent/`](tools/agent/README.md) is a Python SDK and an MCP server
(over stdio) that let Claude Code, Codex or any MCP client
find panels on the network by MAC address, bring a new one up, switch pages,
read what the panel is doing, and write and upload new Lua screens.
[`AGENTS.md`](AGENTS.md) is where an agent starts. It deliberately has no
flashing tool: building and flashing is a person's call.

## Ask Claude

Open `http://<panel>/agent` on a phone or a computer, or scan the QR code on the
panel's AGENT page. You need a key of your own from the
[Claude Console](https://platform.claude.com/); questions are billed to it.

![The agent's page in the browser](img/web-agent.png)

**What it does**

- Answers and draws. Claude writes a small Lua program for each answer; the panel
  tries it off screen first, and shows it only if it runs and is fast enough.
- Knows what is around: the aircraft overhead, the yachts, the air outside, the
  room's climate, what is plugged into the panel. It can search the web.
- Finds photographs in open libraries and shows them with the author's name. On
  a photograph, press the knob and turn it to zoom.
- Remembers. Notes about people, tastes and your remarks go to the SD card; you
  can read and delete them on the page.
- Uses the panel's devices when you ask: the camera, a film, the microphone, the
  sensors, any of the screens.
- Turns a drawing into a permanent screen: "make it a screen", or the button on the page.

**Instant answers.** "What time is it?", "How warm is it in the room?" or "Where
are the spare keys?", if there is a note about them, are answered by the panel at
once. When it is not sure, the question goes to Claude. Ask the same thing again
within three minutes, and Claude answers.

**Good to know**

- **The page and the answers are in Russian for now.** The instant answers
  understand Russian questions only.
- **A question costs money.** The four drawings above took 23-27 thousand input
  and 1.2-4.7 thousand output tokens each. The panel stops at 20 questions and 5
  web searches a day; set a hard limit on the key in the Console too.
- **Questions need a PIN** of 4 to 12 digits, set on the page. Set it right away:
  until there is one, anybody on your network can.
- **What leaves the house:** the question, the readings and notes that go with
  it, and a photo when the question needs the camera, all to Anthropic. Web
  searches go through Anthropic as well.
- **The key and the PIN are stored in the panel's flash unencrypted.** The page
  never shows them again, but somebody with the board in their hands could read them.

How it is built, measured and tested: [src/agent](src/agent/README.md). The same
agent runs on a computer, without a panel: [tools/claude_agent](tools/claude_agent/README.md).

## The Sense module (optional)

A [Seeed XIAO ESP32S3 Sense](https://wiki.seeedstudio.com/xiao_esp32s3_getting_started/)
on three wires, ground and two for data, and 5 V. The panel finds it by itself, lists its
parts, and gives it its firmware. It uses no WiFi of its own.

![The module's page in the browser](img/web-sense.png)

The page is `http://<panel>/sense`; the camera and the microphone are behind the
agent's PIN.

- **Camera** (tried with the OV3660): photos up to 1600x1200, a live picture on
  the panel, films of up to 30 seconds with sound in H.264, which then play on the panel.
- **Microphone**: feeds the panel's audio visualizer, records sound, measures
  how loud the room is. It does not recognise words.
- **Faces.** Say "remember, this is Anna" to the agent, or use the page. The
  module finds the face and makes a print of it, the panel compares it with its
  own list, and the agent gets the name. Prints stay on the SD card, unencrypted;
  the name goes to Claude together with the photo. Add only people who agree.
  So far it has been tried on photographs of one person, so expect mistakes.
- **An LED strip**, WS2812B or SK6812 (RGB), up to 144 LEDs, made to light a
  transparent case from inside. Twenty modes, eight of them from the author's
  [Atom VoiceS3R](https://github.com/NickoScope/esphome-nickohome_atom-voices3r-led).
  Claude writes new ones when asked, to the music too, and they are kept by name.
  The case glows while Claude thinks, takes the colours of the answer, or follows any screen in its rhythm. "Make the
  strip blue" is done at once. The whole strip is held to about 0.5 A.
- **Sensors on I2C.** The module recognises a BME688 and starts its driver. An
  unknown sensor is listed by its address.

| XIAO | Goes to |
|------|---------|
| D6 | the panel's IO45 |
| D7 | the panel's IO46 |
| GND | the panel's GND |
| 5V | the 5 V supply **through a Schottky diode**, 1 A or more |
| D0, D1, D3 | the knob: A, B, button; its common goes to **GND** here |
| D4, D5 | I2C: SDA, SCL |
| D10 | the LED strip's data. A short strip works straight from the pin (15 LEDs here); if it flickers, add a 74AHCT125. Its 5 V straight from the supply, the grounds together |

**Take the knob off IO45, IO46 and 3V3 before you connect the module.** Wires up
to 20 cm. The first firmware goes in over the module's own USB
(`pio run -d xiao -t upload`); after that the panel keeps it up to date. Pins, power and the order of work are in
[xiao/README.md](xiao/README.md) (in Russian). An infrared transmitter and a
presence sensor have pins there and no code yet.

## The SD card

`http://<panel>/sd`, behind the agent's PIN: folders, upload, download, rename,
delete. The panel keeps the agent's notes, faces and album there, and a journal
of questions and answers. All of it is plain files: take the card out, and
anybody can read them.

## Clock styles

| ID | Style | Description |
|----|-------|-------------|
| 0 | Mario | Mario jumps to bounce changed digits; optional idle enemy encounters |
| 1 | Standard | Traditional digital clock with date |
| 2 | Large | Extra-large digits |
| 3 | Space Invaders | Shoots lasers to change digits; choose an invader or spaceship character |
| 5 | Pong / Arkanoid | Breakout-style ball physics, digits shatter and reassemble |
| 6 | Pac-Man | Pac-Man eats pellet-based digits |
| 7 | Snake | Nokia-style snake hunts pellets left by changed digits |
| 8 | Tetris | Block digits rebuilt by slabs or falling dots, idle falling blocks with a separate configurable color per shape; optional small corner-clock mode hands the whole panel to an auto-played game with a much taller stack |
| 9 | Cycle All Styles | Choose enabled styles, their order and duration in Clock settings; Weather is skipped until configured |
| 10 | Asteroids | Wireframe ship shoots changed digits into spinning line shards |
| 11 | Dino Runner | A T-Rex runs and jumps cacti; a pterodactyl swaps changed digits |
| 12 | Matrix Rain | Digital rain with fading glyph trails; changed digits decode out of the rain |
| 16 | TRON | Two neon light cycles leave fading trails, avoid walls and crash into sparks; one traces changed digits as a continuous line |
| 15 | Bomberman | Brick digits explode with cross-shaped blasts and rebuild; a tiny hero navigates between digits, bombs crates and collects bonuses |
| 14 | Weather Clock | Time plus live local weather: animated condition icon, temperature, daily range, humidity, sunrise/sunset |

Select **Bomberman** in **Clock > Clock style** and save. Its digit color is
configurable in **Colors**. It respects 12/24-hour time and colon blinking.
The hero follows corridors around the digits, chooses different bombing spots,
and retreats to safety. Blast arms stop at the first digit brick or crate.
In **Cycle All**, enable Bomberman and set its duration; existing rotations keep
their order and durations, with Bomberman initially disabled.

Select **TRON** in **Clock > Clock style** and save. **Colors** controls the
time digits and both light cycles. It supports 12/24-hour time and colon blinking.
Under TRON settings, **Motorcycle variant** selects **Motorcycle (side view)**
(the default) or **Light cycle (top view)**. Save to keep the choice across reboots;
it also applies when TRON runs in Cycle All.
Enable TRON separately in **Cycle All**; existing rotations retain their settings
with the new style initially disabled.

ID 4 is a legacy alias for the Space Invaders renderer and is not a separate
choice in the web interface. ID 13 is retired; use the IDs listed above.

Style colors are editable in the web interface (digits,
characters, effects, backgrounds), so each clock can match your setup.

The style names describe what each animation is styled after. This project is
not affiliated with or endorsed by the rights holders; see
[Trademarks and attribution](#trademarks-and-attribution).

## Web interface

Once on WiFi, open the device's IP address or `http://pixelclock.local` in a browser:

- **Clock settings**: style, 12/24 hour, date format, position, per-style animation
  options, per-element colors with one-click reset to defaults
- **Display**: brightness (live slider), colon blink mode/rate, adaptive refresh rate,
  scheduled night dimming (start/end time to the minute + dim level) and a scheduled
  power-off window that blanks the panel overnight to spare the LEDs
- **Audio visualizer**: effect style, its colors and the oscilloscope options
- **Timezone**: built-in region list with automatic DST transitions (POSIX TZ rules, no
  manual toggles)
- **Network**: DHCP or static IP, device name (mDNS), show IP at boot, NTP time
  servers (see below)
- **PC monitor layout**: which metrics are visible and where, 5-row / 6-row / large
  text modes, progress bars, drag-and-drop placement on a live preview
- **Config export/import** as JSON (includes the color palette)
- **Keys** (Panel group): the FlightAware AeroAPI key, the Realtime Trains token and
  the Pelyr key the flight board, rail board and yacht radar fetch with.
  Write-only: the portal shows whether each is stored, never the key, and the
  settings export leaves them out. A new key is taken at the page's next fetch,
  without a restart. The `env:provision` image still works for a board with no
  network yet.
- **Firmware update**: upload a `.bin` over the air

### Night clock

Between two times of the day, 23:00 and 7:00 until you change them, the screen is thin
red figures on black: the time, the room's temperature (from the module's sensor), the
weather outside (if it is set up). Nothing moves, nothing comes over it, the case's light is off.
Only the red LEDs are lit.

![The night clock: 03:27, 25 degrees in the room, snow and -4 outside; and a clear night with a moon](img/night.png)

*Drawn by the firmware's own code, brighter than it is in the dark.*

- Turn the knob: brightness, 18 levels. Choose it in the dark, from the bed.
- Press the knob: the panel is back, dimmed, until five minutes after the last touch.
- *Dark until touched*: a black screen; a touch shows the time for ten seconds.

The card is **Night clock** beside the brightness, with a button to try it for a minute.
`GET` and `POST /api/night`: `{on, from, to, level, dark, try}`.

### Time servers (NTP)

The clock gets the time over NTP and applies the timezone rules locally. The
board has a clock chip of its own, a PCF85063. At the start the panel takes the time
from it, before there is a network; the network's time then sets the chip and, once a
day, corrects its rate. To keep the time through a power cut it needs a 3 V battery on
the socket J4 (SH1.0; by the schematic pin 1 is plus, and the board does not charge it). A start
on the battery alone has not been tried yet. By default the panel
asks `pool.ntp.org`, then `time.nist.gov`.

The **Network** page has a *Time servers (NTP)* card with a primary and a secondary
field. Either accepts a hostname or an IP, so you can point the clock at a local time
source (a router, a pfSense box, an internal NTP server) instead of the public pool.
Leave the primary blank to fall back to the compiled default; leave the secondary blank
to use no fallback server at all.

**Test** probes each configured server directly and reports whether it answered, with
the UTC time it returned. That check uses its own throwaway socket, so it never
disturbs the running clock. Saving the settings reapplies the timezone and forces a
resync, which can take a few seconds on a slow server.

Both fields are included in config export/import.

## Weather (optional)

The Weather Clock (style 14) shows current conditions next to the time: an animated
icon (sun, clouds, rain, snow, storm...), the temperature, today's high/low, humidity
and sunrise/sunset times. When enabled it also joins the Cycle All rotation as an
extra screen.

Setup (web interface, Clock page, Weather Clock style):

1. Tick **Enable weather updates**.
2. Type your city into **Find your location** and press Search - it fills in the
   coordinates (the lookup runs in your browser; the device only stores latitude and
   longitude). You can also enter coordinates manually.
3. Pick Celsius or Fahrenheit. Save.

Data comes from [Open-Meteo](https://open-meteo.com/) (no account or API key needed),
fetched every 10 minutes. The optional API key field is only for Open-Meteo
commercial subscriptions. Icon, effect and temperature colors are editable in the
style's Colors card like any other clock.

## Ambient screensaver

On the web interface's Display page you can run an **ambient screensaver** instead of
the clock: a Space Invaders battle, a Pac-Man chase, a starfield, or your own uploaded
animation. An optional small clock stays in the corner. Press **Start
now** to keep the effect on until you stop it, or enable the schedule to have it come
on automatically during set hours (e.g. 20:00-23:00). `GET /api/mode/ambient` /
`/api/mode/auto` do the same from automations.

### Custom animations (upload your own GIFs)

The **Custom animation** ambient effect plays animations you upload to the device
from the board's flash storage (about 23 MB free on the Waveshare board, shared
with the Lua effects). The UI reports the current upload budget, including space
needed for a temporary file.

In the desktop companion, save `pixelclock.local` (or your clock's IP) on
**Connection**, then open **Animations**. Refresh storage, select a GIF, choose
crop/pad/stretch and its anchor, and create a preview. Automatic frame skipping
fits the clip to available space while preserving its duration. Upload the result
and use **Play** to try it. To keep it as the ambient effect, select it on the
clock's Display page and save. GIF input is limited to 8MiB; trim large clips first.

Alternatively, convert a GIF with the command-line tool:

```bash
pip install pillow
python tools/gif2pca.py my.gif                        # writes my.pca
python tools/gif2pca.py my.gif --preview check.gif    # eyeball the result first
python tools/gif2pca.py my.gif --upload http://pixelclock.local   # convert + upload
```

The converter fits the GIF to the 128x64 panel (`--fit crop|pad|stretch`, with
`--anchor start|center|end` choosing which edge survives a crop - use `--anchor end`
to keep a caption at the bottom), quantizes all frames to one 16-color palette and
packs them into a compact `.pca` file (4KiB of pixel data per frame, 1.5MiB max, up to 360
frames; use `--frame-skip 2` for long GIFs).

Upload either with `--upload`, with the file picker on the Display page (select the
ambient effect "Custom animation" to see it), or with curl:

```bash
curl -F "anim=@my.pca" "http://pixelclock.local/api/anim/upload"
```

Then pick the animation in the dropdown, **Save**, and **Start now**. Uploaded
animations survive reboots and normal firmware-only OTA updates; replacing or
erasing the filesystem removes them. Manage them with
`GET /api/anim/list` and `POST /api/anim/delete?name=<name>` (a POST since 2.7.9: a delete cannot be undone).

### Custom clock rotation

Select **Custom rotation** (style 9) in Clock settings. Enable the desired styles,
move them with **Up/Down**, and set each duration from 5 to 3600 seconds, then
save. At least one non-weather style must remain enabled. Rotation resumes from
the first available style after another display mode interrupts it. Settings are
included in configuration export/import.

### Device diagnostics

Expand **Diagnostics** under **Device status** in the web portal for firmware,
flash/storage capacity, heap usage, reset reason, time/weather state and animation
errors. **Download diagnostics** saves the same information as JSON, without WiFi
credentials. It is also available at `GET /api/diagnostics`.

## PC monitor mode (optional)

With the companion app running on your PC, the display switches to live hardware
stats (CPU/GPU temps and loads, RAM, disks, fans, network throughput; up to 20
metrics) and returns to the clock when the PC goes offline.

**Companion app v4** (Windows + Linux) lives in
[`PC-Companion-App-v4/`](PC-Companion-App-v4/): a tray app with a
web-style config window, live device preview, drag-and-drop layout editor and
sensor picker.

- **Windows**: download and run
  [`pc_stats_monitor_v4.exe`](https://github.com/NickoScope/NickoScope-Matrix/releases/latest/download/pc_stats_monitor_v4.exe),
  no Python needed. Install
  [LibreHardwareMonitor](https://github.com/LibreHardwareMonitor/LibreHardwareMonitor/releases)
  and run it as Administrator for temperature/fan/power sensors (on 0.9.5+ enable
  Options > Remote Web Server > Run).
- **Linux**: `cd PC-Companion-App-v4/linux-companion`, then
  `python3 -m pip install -r requirements.txt` and
  `python3 pc_stats_monitor_v4_linux.py`.

The release includes the Windows companion alongside the firmware. Follow the
[Windows companion instructions](PC-Companion-App-v4/win-companion/README.md)
to run from source or rebuild it.

Metrics are sent as JSON over local UDP (port 4210), at the companion's configured
update interval. Both companions default to 3 seconds. CPU usage depends
on the host, enabled sensors and update interval.

Do not want the stats screen? Untick **Send PC stats to the display** on the
Connection page. The companion stops reading sensors and stops sending packets,
so the device falls back to its clock or scheduled ambient screen. Combined with
the audio visualizer below, that gives a display that is either the equalizer
while music plays or the clock the rest of the time.

## Audio visualizer (optional)

With the companion app streaming your PC's sound, the display becomes a 32-band
spectrum analyzer: smooth bars with a green/yellow/red gradient (colors editable),
falling peak dots, and an optional small clock in the corner.

Choose **Visualizer style** in the device web UI's **Display -> Audio visualizer**
card, then **Save settings**:

- **Classic EQ**: the original 32 bars, editable colors and falling peak dots (default).
- **Neon Mirror**: segmented cyan and magenta bars pulse outward from a central
  horizon, with bright peak markers for a synthwave look.
- **Phosphor Waterfall**: a scrolling spectrum history in green, mint and amber,
  inspired by vintage computer displays. Bass is on the left, treble on the right;
  new sound enters at the top and fades downward.
- **Purple LED Stage**: a curved concert light wall. Each column follows its own
  band, bass opens the wave and treble adds pale pink highlights.
- **Starfield Overdrive**: flight through stars whose trails stretch on every
  bass onset.
- **Oscilloscope**: the live waveform on a lab-scope graticule, with a phosphor
  trail behind it. The trace is trigger-aligned on the PC so it stands still
  instead of sliding, and it takes its colors from the same three editable slots
  as Classic EQ (grid from the low color, trace from mid, peaks from the top one).

Classic EQ and the Oscilloscope each have their own color pickers, and the
**Colors and options** card shows the set that belongs to the selected style; the others use fixed palettes. All of them support the small clock and the same companion audio
stream. Style selection survives restarts and is included in settings
export/import; older settings keep Classic EQ by default on a fresh device.

Selecting the Oscilloscope also reveals its own options, all of which default to
the look above:

- **Graticule**: its own color, or switched off for a bare trace (default on).
- **Trace colors**: the trace itself and the color it fades to at full
  deflection (default yellow fading to red).
- **Flat trace color**: drops that fade so the trace is one color (default off).
- **Fill to centre line**: a solid silhouette instead of a bare line (default off).
- **Phosphor trail**: 0 to 4 ghost traces behind the live one. 0 is a single
  sharp line, 4 smears the most (default 3).
- **Vertical gain**: 50 to 200 percent trace height. Above 100 the loud parts
  flatten against the top and bottom edges, like a scope driven too hard
  (default 100).

**Restore oscilloscope defaults on save** puts all of those back, colors
included, without touching any other setting.

The Oscilloscope needs the waveform that the companion app from this release
sends alongside the spectrum. An older companion streams the spectrum only, and
the device then says so on screen instead of drawing a trace; the other styles
keep working with either version.

Turning **Show small clock** off also hides the fixed guide lines in Neon Mirror
and Phosphor Waterfall. Waterfall then uses the full display height, and the
Oscilloscope re-centers its graticule on the full panel.

Setup:

1. On the PC: tick **Audio visualizer stream** on the companion's Connection
   page and save. The Windows executable build bundles the audio dependencies;
   when running from source, install `soundcard` and `numpy` if needed
   (`python -m pip install soundcard numpy`). It captures whatever the PC is
   playing (WASAPI loopback on Windows, PulseAudio monitor on Linux) - no cables,
   no microphone.
2. On the device: **Audio visualizer** page -> **Start visualizer**
   (or `GET /api/mode/viz` from an automation).

The visualizer stays on until you stop it; if the audio stream disappears for 10
seconds the display falls back to automatic display selection: PC stats while
the companion is online, otherwise the scheduled ambient effect or clock. The
visualizer returns automatically when the stream resumes.

### Start it automatically when music plays

Step 2 can be automatic. Under the stream checkbox, tick **Start the visualizer
when music plays** and save. The companion then watches how loud the captured
audio is and switches the display for you:

| Setting | Default | What it does |
|---|---|---|
| Start delay | 3 s | Sound must keep playing this long before the companion calls `/api/mode/viz`. Short sounds (Windows pops, chat notifications) never reach it. |
| Stop delay | 20 s | Quiet for this long calls `/api/mode/auto`, handing the display back to PC stats, ambient or the clock. |
| Sound threshold | -45 dB | Anything quieter counts as silence. Lower it (-55) if quiet music is missed, raise it (-35) if background sounds trigger it. |

Quiet gaps shorter than a second (between tracks, pauses in a song) do not
restart the start delay, and the companion only releases the display if it was
the one that switched it. The Connection page shows the current sound level in
dB, so you can read it while music plays and set the threshold below it.

After a temporary network failure (for example, waking the PC), failed automatic
mode changes are retried until they succeed or a newer mode replaces them. The
stream keeps its last resolved device IP through temporary `.local` lookup failures.
If the clock restarts during playback, automatic mode restores the visualizer
after detecting its new uptime (checked every 10 seconds).

## Flashing

### Web flasher (recommended)

Open **[nickoscope.github.io/NickoScope-Matrix](https://nickoscope.github.io/NickoScope-Matrix/)**
in Chrome or Edge on a desktop, plug the board in over USB and press Install. It
asks whether to erase the board first: erase a new board; don't, to reinstall on
a board that already runs this firmware, and its Wi-Fi, settings and keys stay.
It writes the firmware in its four parts at their own offsets and nothing in
between, then, on a fresh board, hands your WiFi to it over USB (Improv Serial)
in the same tab. The page also has a serial log viewer, useful
if the panel stays dark after a flash, and the Windows companion download.

The page carries one board, the Waveshare ESP32-S3-RGB-Matrix, because it is
the one that has been flashed from there and seen to boot. Upstream runs its own
flasher at [pixelclock.stolaris.dev](https://pixelclock.stolaris.dev) for the
boards it supports.

### Building from source

Built with [PlatformIO](https://platformio.org/).

```bash
pio run -e matrix-waveshare-rgb-agent -t upload
```

That is the released firmware, with the agent and the Sense module's image inside
(built by itself when the module's sources change). `matrix-waveshare-rgb` is the
same panel without either.

The board needs `opi_opi` memory, not the `qio_opi` of WROOM-1 builds: with quad
flash set, the image uploads and then every boot dies in `do_core_init` right
after "Octal Flash Mode Enabled". `platformio.ini` has it right; the note is here
because the symptom looks like a dead board. **Do not flash it with a WROOM
image** for the same reason.

`matrix-waveshare-rgb-bringup` builds a standalone panel self-test
(`bringup/hello_matrix.cpp`), useful before the full firmware. The upstream
environments (`matrix-s3-wroom`, `matrix-s3`) still build.

Release packaging is described in [docs/firmware/README.md](docs/firmware/README.md).

### First-time WiFi setup

The web flasher hands your network over right after installing. If you miss
that, the board opens an open access point named **PixelClock-Setup**; join it
and a captive portal (or `192.168.4.1`) takes your WiFi credentials. Then the
panel shows its IP address, and the portal is at that address or at
`http://pixelclock.local`.

### OTA updates

After the first flash, update over WiFi from the portal's Firmware Update
section, or from the command line:

```bash
curl -F "firmware=@.pio/build/matrix-waveshare-rgb-agent/firmware.bin" http://<device-ip>/update
```

A build also makes `firmware-full.bin`: the Sense module's firmware and the panel's in one
file, for the same address. `xiao/dist/xiao.img` alone updates only the module's.

**The flash layout changed in 2.13** ([partitions/waveshare_32MB.csv](partitions/waveshare_32MB.csv)).
A panel with the old one takes this firmware over WiFi and works, but has no place to keep
the module's firmware. The layout itself changes only over USB: the web flasher does not
bring uploaded effects and animations along, [tools/flash](tools/flash/README.md) does.

**The repository was renamed on 2 January 2027** (it was `NickoScope/AnimatedPixelClock`). A panel on 2.57.0 or
older asks for new versions at the old address and will not offer one by itself; from 2.58.0 on it does.

From a [release](https://github.com/NickoScope/NickoScope-Matrix/releases/latest),
upload `OTA_ONLY_firmware-v<version>-waveshare.bin`. Do not upload the full
`firmware-v<version>-waveshare.bin`: it carries the bootloader and partition
table and belongs at `0x0` over USB. Downloads can be checked against
`SHA256SUMS.txt`.

## Virtual twin

The real firmware image, unchanged, running on a Mac: an emulated ESP32-S3 and a model of the
128x64 HUB75 panel. It shows on screen what the LEDs would show. It takes the IR remote and the
knob at pin level, so the firmware decodes them itself. It joins Wi-Fi (a virtual access point, or
your home network through a bridge), serves the web portal and API, runs Lua effects, updates
over OTA, and can be flashed from the web flasher like a new board. Use it to try a build or an
effect before it goes to the panel.

- The emulator: [NickoScope/TWIN-NickoScopeMatrix-64x128](https://github.com/NickoScope/TWIN-NickoScopeMatrix-64x128),
  our fork of [esp32sim](https://github.com/joakimeriksson/esp32sim) by Joakim Eriksson (MIT),
  branch `nickoscope/twin`.
- How to set it up and run it: [`tools/twin/README.md`](tools/twin/README.md).
- What it matches and what it cannot (cycle timing, the radio, the look of the LEDs): the
  "Known differences" section there.

## HTTP control API

Simple GET endpoints for home automation (Home Assistant, Node-RED, cron + curl).
These controls do not save settings themselves. Mode/display overrides reset on
reboot; brightness and style changes update the in-memory settings and can be
persisted by a later settings save. No authentication (only the agent, the
camera and the SD card have a PIN), so keep the device on a trusted LAN.

Since 2.7.9 every request that writes - settings, import, rename, uploads,
firmware, deletes, the keys, factory reset, notifications - is refused (403) when
a browser sends it from any page other than the panel's own portal, opened by
its IP address or its `.local` name. Home Assistant, curl and the agent tools
send no `Origin` header and are not affected. A local `.html` file (Origin
`null`) cannot write either. Factory reset is `POST /reset` with the JSON body
`{"confirm":"factory-reset"}`.

| Endpoint | Description |
|----------|-------------|
| `/api/status` | Current display/mode state as JSON |
| `/api/display/off` / `/api/display/on` | Blank / restore the panel |
| `/api/display/brightness?value=0-100` | Set brightness (percent) |
| `/api/mode/clock` / `/api/mode/auto` | Force the clock / resume automatic mode |
| `/api/mode/ambient` | Force the ambient screensaver on now |
| `/api/mode/viz` | Force the audio spectrum visualizer (needs the companion streaming) |
| `/api/clock/style?id=<id>` | Switch the clock style; use an ID from the table above (13 is retired) |
| `/api/ntptest?server=<host>` | Probe an NTP server and report whether it answers |
| `/api/reboot` | Soft-restart (settings kept) |

```bash
curl http://pixelclock.local/api/display/off
curl "http://pixelclock.local/api/display/brightness?value=30"
curl "http://pixelclock.local/api/clock/style?id=8"
```

Home Assistant example:

```yaml
rest_command:
  clock_display_off:
    url: "http://pixelclock.local/api/display/off"
  clock_display_on:
    url: "http://pixelclock.local/api/display/on"
```

### Reading back what the panel runs

Two read-only routes return the panel's firmware and its uploaded effects byte
for byte. The [virtual twin](#virtual-twin) syncs from them, so it can run the
panel's exact build (a local one included, not only a release) and the same
effects.

| Endpoint | Returns |
|----------|---------|
| `GET /api/firmware/image` | The app the panel is running, read from its OTA slot: the same bytes as the build's `firmware.bin` or a release's `OTA_ONLY_...bin`. `application/octet-stream`. Needs the request header `X-Twin-Sync: 1` |
| `HEAD /api/firmware/image` | The same headers, no body. A cheap way to ask which build is running. Needs `X-Twin-Sync: 1` too |
| `GET /api/lua/source?name=<script>` | An uploaded effect's script as it was uploaded. `text/plain; charset=utf-8` |
| `GET /api/lua/source?i=<index>` | The same, by the effect's index in `GET /api/lua` |

The image comes with these headers:
- `X-Firmware-Version`: the version `/api/info` reports.
- `X-App-Elf-Sha256`: the SHA-256 of the `firmware.elf` it was linked from. Two
  images with the same value are the same build.
- `Content-Length`: the image's length, taken from its header: segments,
  checksum and appended SHA-256.

Without `X-Twin-Sync: 1` the image route answers 403 and sends nothing else.
The header is there because of browsers: a page from another site cannot send
it without a CORS preflight, which the panel does not answer, so such a page
cannot make the panel stream its firmware. It is not a password - anything on
your network that knows to send it gets the image. The image route sends no
CORS header. A build with a Wi-Fi password compiled in
(`HARDCODED_WIFI_PASSWORD`, `src/config/user_config.h`) has no image route at
all, and answers 404: that image carries the password in plain text.

`name` is the script name that `GET /api/lua` lists under
`uploaded.scripts[].name`. The answer is 400 when you send both `name` and `i`,
or neither. It is 404 when there is no uploaded script by that name or at that
index. Effects compiled into the firmware have no file to return, so those
indexes are 404 too. This route sends `Access-Control-Allow-Origin: *`, as
`GET /api/lua` does: the twin's panel page reads the description lines at the
top of a script from it. Any page can read your uploaded scripts the same way.

Both routes send the body in pieces straight from flash, so a big file never
has to fit in memory. Like the portal's pages, a GET may get a 503 with
`Retry-After: 1` while the panel is short of memory or a fetch is running;
retry it. The panel's own loop sends the image, so its picture holds still for
the few seconds that takes, as it does during an OTA.

```bash
curl -sI -H 'X-Twin-Sync: 1' http://pixelclock.local/api/firmware/image                 # which build: version and ELF SHA-256
curl -s  -H 'X-Twin-Sync: 1' http://pixelclock.local/api/firmware/image -o running.bin  # the app itself
curl -s "http://pixelclock.local/api/lua/source?name=aquarium" -o aquarium.lua
```

## Notifications API

Push a message banner onto the display from anything that can send an HTTP request.
The banner appears over the active screen (including ambient effects and the
visualizer), scrolls if the
text is too long, and disappears on its own.

```bash
curl -X POST http://pixelclock.local/api/notify \
  -H "Content-Type: application/json" \
  -d '{"text":"Doorbell!","icon":"bell","color":"#FFAA00","duration":8000}'
```

| Field | Required | Description |
|-------|----------|-------------|
| `text` | yes | Message, UTF-8, up to 200 bytes: 200 Latin letters or 100 Cyrillic ones |
| `color` | no | Banner color as `#RRGGBB` (default white) |
| `icon` | no | One of `bell`, `mail`, `alert`, `heart`, `check`, `cross`, `info`, `home`, `music`, `star` |
| `duration` | no | Display time in ms, 1000-60000 (default 5000) |
| `position` | no | `top` or `bottom` (default: the position set in the web interface) |

`GET /api/notify/dismiss` clears the banner early. A new POST replaces the current
banner. The feature can be disabled entirely on the web interface's Display page
(Notifications card), where the default banner position is also set.

Home Assistant example:

```yaml
rest_command:
  clock_notify:
    url: "http://pixelclock.local/api/notify"
    method: POST
    content_type: "application/json"
    payload: '{"text":"{{ message }}","icon":"{{ icon | default(''info'') }}","color":"{{ color | default(''#FFFFFF'') }}"}'
```

## Credits

Thank you to [Waveshare](https://www.waveshare.com/) for the panels and the board: two
[RGB-Matrix-P2-64x64-B](https://www.waveshare.com/rgb-matrix-p2-64x64.htm) panels and the
[ESP32-S3-RGB-Matrix](https://www.waveshare.com/esp32-s3-rgb-matrix.htm) board. Everyone else this
project stands on - the authors of the ideas and algorithms behind the effects, the data, the fonts -
is in [CREDITS.md](CREDITS.md).

NickoScope-Matrix is based on [AnimatedPixelClock](https://github.com/Keralots/AnimatedPixelClock)
by Keralots, and began as a fork of it in September 2026: the clock styles, the ambient effects, the first
web portal, the PC companion and the audio visualizer come from there. Thank you, Keralots. What came from
where is in [NOTICE.md](NOTICE.md); his copyright stands in [LICENSE](LICENSE) beside ours. Its sibling project for
small OLED screens is [SmallOLED-PCMonitor](https://github.com/Keralots/SmallOLED-PCMonitor).

The virtual twin (see "Virtual twin" above) runs on [esp32sim](https://github.com/joakimeriksson/esp32sim) by
Joakim Eriksson (@joakimeriksson) and Alice (@aliceisjustplaying), MIT; its other building blocks and their
authors are listed in [tools/twin/README.md](tools/twin/README.md#authors-and-thanks). Thank you.

## Libraries

- [ESP32-HUB75-MatrixPanel-DMA](https://github.com/mrcodetastic/ESP32-HUB75-MatrixPanel-DMA) by mrcodetastic (matrix driver)
- [WiFiManager](https://github.com/tzapu/WiFiManager) (tzapu, tablatronix), [ArduinoJson](https://arduinojson.org/) (Benoît Blanchon),
  [Adafruit GFX](https://github.com/adafruit/Adafruit-GFX-Library) (Adafruit)
- [Improv WiFi Library](https://github.com/jnthas/Improv-WiFi-Library) (jnthas), [QRCode](https://github.com/ricmoo/QRCode) (Richard Moore)
- [PubSubClient](https://github.com/knolleary/pubsubclient) (Nicholas O'Leary)
- The yachts' page: AIS data from [Pelyr](https://pelyr.com) (Pelyr Data Licence 2.0, non-commercial), shores (c) [OpenStreetMap](https://www.openstreetmap.org/copyright) contributors (ODbL), heights and depths EU-DEM, SRTM and GEBCO 2020 by [Open Topo Data](https://www.opentopodata.org)
- [IRremoteESP8266](https://github.com/crankyoldgit/IRremoteESP8266) (David Conran, Mark Szabo, Sébastien Warin, Ken Shirriff and others)
- [ESP-DL](https://github.com/espressif/esp-dl) (Espressif, MIT) finds and compares faces, [esp_h264](https://components.espressif.com/components/espressif/esp_h264) (Espressif, Apache-2.0) with [OpenH264](https://github.com/cisco/openh264) (Cisco, BSD-2-Clause) encodes the films, and
  [BME68x](https://github.com/boschsensortec/BME68x_SensorAPI) (Bosch Sensortec, BSD-3-Clause) reads the air sensor, all in the Sense module
- [Lua 5.4](https://www.lua.org/) (PUC-Rio) for the effects
- [ESP Web Tools](https://github.com/esphome/esp-web-tools) (ESPHome) and [esptool-js](https://github.com/espressif/esptool-js) (Espressif) for the web flasher

## License

Licensed under the [MIT License](LICENSE).

## Trademarks and attribution

AnimatedPixelClock is an independent, non-commercial hobby project. It is not
affiliated with, endorsed by, sponsored by or connected to Nintendo, The Tetris
Company, Bandai Namco, Taito, Atari, Konami or any other rights holder.

The clock and ambient style names describe what each animation is styled after,
so that you can tell the styles apart. Every sprite and effect in this firmware
is drawn procedurally from the source in this repository, with user-configurable
colors. No game artwork, sprite sheets, tile data, ROM data, fonts, sounds or
music from any commercial game are copied, bundled or distributed here, and the
firmware does not emulate or reproduce any of those games.

All product names, game titles, logos and brands referenced in this project are
the property of their respective owners. They are used here only to describe the
visual style of an animation, and their use does not imply any endorsement,
sponsorship or affiliation.
