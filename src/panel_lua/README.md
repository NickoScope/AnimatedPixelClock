# panel_lua: the table `panel` of a screen

What a Lua screen may ask of the panel besides drawing (`px`) and sound (`snd`). The words for it are chapter 11.7 of
`src/agent/panel/PANEL.md`; `tools/claude_agent/test/sdk_check.py` holds them to `panel_lua.cpp`. An example that uses it all:
`docs/sdk_examples/room_live.lua`. `PANEL_LUA_ENABLED`, on in `matrix-waveshare-rgb-agent`.

- **`panel.get(topic)`**: loop() copies what a module already holds into a JSON document in PSRAM, only while a screen reads that
  topic and three seconds after; the screen's task takes the document whole and makes a table of it once. Nobody waits.
  A new topic: a line in `kTopic` and `kEveryMs`, a case in `build()`, its fields in 11.7.
- **Costs of the owner's:** nothing here makes AeroAPI be asked. `yachts` has Pelyr asked as the page YACHTS does, twice a minute.
  The owner's portfolio is not handed out.
- **`panel.keep`**: `/lua_keep/<screen>.json` on LittleFS, written 5 s after a change. A trial and an answer's picture keep nothing.
- **`panel.light`**: three seconds at a time over the owner's own light (`senseLightFor`), by his switch for events, never by night.
- **`panel.photo`**: `/photos` of the card, read and scaled on the network broker's task.
- **`mic`**: numbers of the room's sound while a screen reads them; no sound is kept or sent.
