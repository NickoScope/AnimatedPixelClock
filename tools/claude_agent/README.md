# The panel's agent (stage 1: on a computer)

Claude answers a question about the world around the panel: aircraft, yachts,
air, weather, the web, what it was told to remember - and draws a small scene
to go with it. Built on `oracle_core` v0.4, the agent of NickoScope32.
Nothing here is in the firmware, and nothing is ever sent to the panel: it is
read once, `GET /api/yachtradar`.

```bash
./build.sh                                  # needs curl, python3 and a C++ compiler
./ask.sh "Что летит надо мной?"             # one question
./ask.sh                                    # a conversation; an empty line ends it
AGENT_MODEL=claude-opus-5-6 ./ask.sh "Нарисуй яхту на закате"
```

The answer is printed, and `agent_data/` gets `card_N.png` (the answer as the
panel would show it), `scene_N.lua` and `scene_N.png`. The default model is
`claude-sonnet-5-6`, at most 20 questions and 5 web searches a day
(`panel/panel_config.h`).

**The key** is read from `ANTHROPIC_API_KEY` or the macOS Keychain, never from
a file or the command line. Once, in a terminal of your own; it asks for the key:

```bash
security add-generic-password -a "$USER" -s panel-agent-anthropic -w
```

| Part | What it is |
|---|---|
| `core/` | `oracle_core` v0.4, unchanged. `SHA256SUMS` holds it to that: a fix goes to NickoScope32_Oracle-Kit first |
| `panel/panel_tools.cpp` | the tools. Only `draw_scene` differs from the core's: `px` Lua for 128x64 instead of the CRT's beam |
| `panel/panel_prompts.cpp` | the character; answers up to 140 characters |
| `panel/card.lua` | the answer card, 21 characters by 6 lines, page by page |
| `host/panel_agent.cpp` | live data (OpenSky, Open-Meteo, the panel's yachts), curl as the network |
| `host/scene_try.py` | the panel's own checks and a trial run in `fxhost` with the panel's limits |
| `test/run_tests.sh` | 15 host tests, no key and no network |
| `test/sdk_check.py` | the SDK told to Claude against the functions the firmware has |
| `test/e2e.sh` | the whole chain with live data and a scripted server in place of Claude |

Worth knowing:

- `px.pixel`, `line`, `rect`, `circle`, `text`, `clear` and a few more refuse a fraction, and
  motion makes fractions, so a scene gets a `px` that rounds them (`SHIM`).
- The core marks tool use in an array of 8, so 8 tools is the limit; a
  `static_assert` holds it.
- Yachts are known only while the panel shows its yacht radar.
- The place sent to OpenSky and Open-Meteo is the city, not the house:
  `AGENT_PLACE`, `AGENT_LAT`, `AGENT_LON`.
- `fxhost` runs at this computer's speed: a scene too slow for the panel passes here.
