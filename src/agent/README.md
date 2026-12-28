# The panel's agent

Ask Claude from the page at `http://<panel>/agent`. It looks at the aircraft
overhead, the yachts, the air and the web, remembers facts, and can draw a
scene. The answer is on the page and on the panel.
Built on NickoClaw, the private core of all our agents; `core/NICKOCLAW.txt` names its version. In `env:matrix-waveshare-rgb-agent`,
which is the released firmware since 2.12.0; without a key it does nothing.
Tried on virtual twins, and on the owner's panel since 2026-12-25.

| Part | |
|---|---|
| `core/` | NickoClaw's `src/`, unchanged; `SHA256SUMS` holds it to that: a fix goes to NickoClaw first |
| `panel/` | the panel's tools, character, limits, Lua screens; shared with `tools/claude_agent` |
| `agent.cpp` | what the core asks of a firmware: TLS, clock, files, the world, the screen, the page's API |
| `page.html` | the page. After editing it or `panel/*.lua` run `tools/claude_agent/gen_embed.py` |

**Threads.** A conversation is one long job on the network broker's task
(`nbRunLong`): no second task, stack or TLS session. While it runs, usually
3-20 s and 170 s at most, the trains, flights and weather wait and the portal's
big pages answer 503. A scene is tried by `loop()`, as an upload is, and shown
from memory (`LUA_FX_RAM`): no slot and no flash write.

**The AGENT page** (`panel/home.lua`) shows a QR code to `/A`, the same page (`panel/qr.h`), by
turns large and dim, sturdier, and large and bright: rows are lit one after another, and a
camera that shortens its exposure sees only some of them (the twin's "camera, 1/250 s" shows it). While `/agent` is open in a browser the panel shows
the same (`panel/listen.lua`): the question letter by letter, of a PIN or a key only
as many dots. The page posts `here` on every change and every 9 s; 30 s of silence
or `bye` ends it. The question itself needs the PIN to appear.

**On the screen:** a crystal while Claude thinks, then the scene in whole turns
(16 s or more), then the text, and round again until somebody turns to another
screen: the knob, the remote, a page chosen in the portal, or "Убрать с экрана"
on `/agent`. The carousel waits. Scenes start at their beginning (`px.t()` 0),
not at the wall clock's. Claude is told to draw for every question; when the
picture says it all the text is a lone full stop and no card follows. An error
goes away after 20 s.

**What it can draw.** Everything a gallery effect can: chapters 11.1-11.4 of `panel/PANEL.md` tells
Claude all 46 `px` functions, what each costs and how good scenes are made, with
one example. `tools/claude_agent/test/sdk_check.py` fails if a function is added
to `lua_px.cpp` and not told. The SDK is cached by Anthropic for five minutes.
A scene is tried on eight frames along its loop; past 60 ms a frame it goes back
to Claude, twice at most, and the slow one is shown if nothing lighter comes.

**The panel's own devices** (`panel/panel_device.h`, `devices.cpp`). Every question carries a live list of what is
plugged in: the Sense's parts as they name themselves, the card, the climate sensor. The tool `panel` uses them: look
(the camera), live, film, hear, sensors, visualizer, screens, show, sd. A photo goes to Anthropic as an image: the core
writes text only, so `panel/image_send.h` puts it into the request as it leaves. The camera is used only for a question
that asks for it, twice at most, and never after a web search. `sd_card` became `panel`'s `sd`.
Tried on a twin with `tools/link/fake_sense.py` and `test/fake_claude.py`.

**The long memory** (`panel/panel_notes.h`). Notes the agent writes by itself, one JSON a line in `/agent/notes.jsonl` on
the card: people, tastes, the owner's rules. With a question go those that share its words, those about people and rules,
and the newest, 6 KB at most; `find` looks through all of them and through the private journal of ten days. The page lists
and deletes them. After a web search, a source or a connector the panel asks the owner first. Without a card the core's 160 facts serve. The tool `memory`
took the place of `remember` and `forget`.

**Yes or no.** Every action has a risk (`risk_*` in `panel/panel_tools.cpp`). The owner's request is the permission,
until the question has read a stranger's text: then a note, a setting or a device waits for the owner's "да", for ten
minutes, once, in the same talk. The core reads the "да", not Claude. The camera and the microphone do not ask: they stay off.
An errand has nobody to ask, so it is refused. Sound, drawings and changes of screens in a copy are free of this.

**Two roads** (`src/net/road.h`). A question goes by the Sense's Wi-Fi first: it costs the panel no memory. The sending is
timed, `[agent] 57344 B sent in ...` in the log; below 6 KB/s, or broken, the next one goes by the panel's own Wi-Fi, and the
faster road is kept for ten minutes.

**The price** of a question is counted by the core from what Anthropic reports, the cache apart; the day's sum is on `/agent`.

**A photograph under the knob** (`photo_view.cpp`). A click on the answer's photograph opens the page PHOTO, turns zoom
it, a click gives the knob back. The picture is kept up to 1024 wide, 1.5 MB of PSRAM.

**Photographs** (`show_photo`, `photo.cpp`). Openverse finds a Creative Commons
picture, Wikimedia Commons stands behind it; a 330-wide copy is decoded by the ROM
(baseline JPEG), scaled, sharpened and written into a Lua script, so the album keeps
it like any scene. The author and the licence run along the bottom.

**The ball does not stop.** Its 160 frames are recorded after the start (25 s, 3.9 MB of
PSRAM); `[luafx] film:` in the log tells the longest pause of each showing. Drawn live
it paused for 2.6 s on a twin; on the panel the film's longest was 90 ms.

**The journal and the card.** `src/debug/sd_journal.h`: the whole log on the card, a file
a day, read at `/api/journal` or on `/sd`. `src/sdfiles`: that page, the card's files.

**Instant answers** (`panel/quick.h`). The time, the date, the room's readings and what one of the notes plainly says are
answered by the panel at once, with no request to Claude. Any word it does not know, or two notes that fit, and the
question is Claude's; asked the same again within three minutes, too. `test/quick_test.cpp` holds what must not be answered.

**Light** (`src/link/lights.h`, `light_code.h`, `src/link/sense.cpp`). The strip inside the case: `light` sets it, `light_make` takes a
small program from Claude, compiles and tries it, and keeps it by name; `glow` of `draw_scene` is the light of that one answer. Over
the owner's own light come, in this order: a signal of an event, a light for so many seconds, the fog while Claude thinks, the answer's.

**A drawing as a screen** (`drawnScreen` in `agent.cpp`). The tool `panel`, action `keep_screen`, or "Сделать экраном" on the
page: the scene goes through the same checks and trial run as an upload and stays in `/lua` as `NAME.lua` with `-- @by agent`.
Only what `draw_scene` made, never a photograph; only the agent's own screens can be replaced. With `gallery` it is also marked
`-- @gallery wish`: the panel has no key for GitHub, so `tools/agent/agent_screens.py` on the Mac lists the marked ones and
publishes one at a time, after the owner's yes.

**Whose face it is** (`src/link/faces_db.h`, `src/link/sense.cpp`). The Sense makes a print of each face in a photo; the names
are in `/agent/faces.bin` on the card, given by the owner. They go to Claude as words beside the picture; the prints never do.

**The album** (`album.cpp`). "Сохранить" on the page keeps the last scene, nothing is
kept by itself: a file in `/scenes` on the card (LittleFS, 40 at most, while there is no
card) with the question, the answer, a 64 x 32 picture and the script. `save`, `album`
(eight from N), `pic`, `show`, `remove`, all behind the PIN. Showing one costs nothing.

**The SD card.** The tool `sd_card` lists the card and makes folders when the owner
asks (`photos`, `photos/2026`; Latin names, two deep). It cannot delete, and it
changes nothing after a web search. The work is done by `loop()`, as the portal's
is. This build also makes `/scenes /effects /photos /sounds /journal` at mount;
nothing reads them yet. The folders were made on a real 32 GB card (2026-12-25); the tool itself was not yet asked there.

**Money and access.** About $0.03-0.045 a question with its scene, $0.085 with a web search. Questions cost, so they need a PIN of 4-12 digits, set on
the page; five wrong ones lock it for a minute. 20 questions and 5 searches a
day (`panel/panel_config.h`); "Сбросить лимит" on the page starts the day anew for the PIN typed again. The key is `claude` in `/api/keys`: written, never
read back, kept out of memory between conversations. The PIN and the key are files in
`/agent` on LittleFS: the owner's NVS was full (`nvs` in `/api/info`), and refused both. Without a PIN yet, anyone
on the network can set the first one.

**`/api/agent`.** (Also `save`, `album`, `pic`, `show`, `remove`, `here`, `bye`, `dismiss`.) GET: is there a key and a PIN, today's counts. POST JSON with
`pin` and one of `ask` (`screen`, `session`), `state`, `cancel`, `memory`,
`forget`, or `setPin`.

**Measured on a virtual twin**, whose pace is calibrated to the panel but whose
memory is only a guide: 50 questions in a row with the portal in use, no failed
allocation, no leak; lowest internal heap 46.1 KB against 58-59 KB before the
first question; the broker's stack never under 3.7 KB free of 10 (a TLS
handshake with api.anthropic.com). Fourteen scenes drawn with the whole SDK: 2-50 ms a frame, one of 98.
On a panel, watch `netBroker.stackFreeMin`, `dmaMin` and `allocFails` first.

**Not here:** the drum's topics, Home Assistant and Alice, the voice. The yachts
are known only while the yacht radar has data.

**Tests.** `tools/claude_agent/test/run_tests.sh` on the host. For the firmware,
`env:matrix-waveshare-rgb-agent-fake` talks to `test/fake_claude.py`:
`FAKE_BIND=<this computer> test/fake_claude.py 8799`, and build with
`AGENT_TEST_HOST` set to the same address.
