# How one screen turns into the next

When the screen changes, the old picture falls to dust, is eaten by a shark, burns in a projector, and the next one is there.
Every transition is a Lua file, `/transit/<name>.lua` on LittleFS. None is compiled in: they are put on the panel and taken off it
over the air, as the screens are, and GitHub keeps them all (`gallery/transitions` on `main`, made from `tools/transit/scripts`).

| File | What |
|---|---|
| `tr_lua.h`, `tr_lua.cpp` | The table `tr` a script has besides `px`: the two pictures, cards cut from them, a formula for every point |
| `transit.*` | `tr.run`: pieces, a front, a bend, a morph, a mosaic. Quicker done here than in a script |
| `shader.*` | `tr.field`: a formula compiled into steps, a row at a time. It has no loops and touches nothing but the picture |
| `transit_score.h` | Sound and light, from the script's `MOOD` and `CLIMAX`, the two pictures, and the moments the pieces fall |
| `transitions.*` | On the panel: keeps the files, picks one, reads both pictures off the driver. `/transit`, `/api/transit` |
| `src/lua/lua_effects.cpp` | Runs the script, beside the screen's own and on the same task and core; `loop()` only shows the frames |

**A script knows nothing of screens.** It is given two pictures, so any works between any two screens, old ones and those to come.
`PERIOD` is how long it lasts and `px.t()` goes from 0 to 1 once. How to write one: `src/agent/panel/PANEL.md`, chapter 11.10.

**The choice.** By chance; a used one is marked and does not come again until all have been. Those with `-- @plain` in the head
take part in every third round only. One that fails is left out until the panel starts again or the file is changed. The marks are
written to `/transit/.state` twice an hour and at every change of a setting.

**When not.** At night, under an alarm, a message, the camera, the agent's picture; and when the screen is changed twice in 0.7 s,
because whoever turns the knob fast wants the pages. Turned to by hand, a transition takes three quarters of its time.

**A file is tried before it is kept:** loaded and drawn eight times between two pictures on the panel itself. An error, or more
than 150 ms a frame, and it is refused with the reason.

    curl -H 'Content-Type: application/json' -d '{"op":"put","name":"my_one","text":"..."}' http://PANEL/api/transit
    {"op":"make"} the same and shows it;  {"op":"show"}, {"op":"delete"}, {"op":"code"} with a name;  {"name":"x","on":false}
    GET /api/transit/source?name=x

**The pictures.** `displayRead()` takes the shown frame out of the driver's own buffer, and the new page out of the one being drawn,
so every page, clock, clip and Lua screen has transitions without knowing of them. While a Lua screen has no first picture yet, the
old one stays. The new page goes on moving meanwhile, six pictures a second.

**Sound** is silent over music and speech, at night, and when internal RAM is short. **Light** goes by the switch "events" of the strip.

    sh tools/transit/build.sh                                          # the panel's Lua with `tr`, on this computer
    python3 tools/transit/sheet.py old.raw new.raw out.png [names]     # each as a strip of pictures, 128 x 64 x RGB
    python3 tools/transit/check.py                                     # all of them, and wrong ones
    python3 tools/transit/gallery.py publish                           # to GitHub, with moving previews
