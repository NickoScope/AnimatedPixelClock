# How one screen turns into the next

When the screen changes, the old picture falls to dust, is eaten by a shark, burns in a projector, and the next one is there.
82 recipes come with the firmware, 30 more may be the owner's and the agent's own.

| File | What |
|---|---|
| `transit.h`, `transit.cpp` | A recipe read from JSON and drawn: pieces, a front, a bend, a morph, a mosaic. Plain C++ and ArduinoJson |
| `scenes.cpp` | The little scenes: clouds, a dragon, a meteor, an old television, a film projector |
| `transit_score.h` | Sound and light made from the two pictures and from the moments the pieces fall |
| `transit_book.h` | The recipes, one a line |
| `transitions.*` | On the panel: reads both pictures off the driver, picks, plays, keeps. `/transit`, `/api/transit` |

**The choice.** By chance; a used one is marked and does not come again until all have been. The plain ones (`"rare": true`)
take part in every third round only. The marks are written to `/transit/.state` twice an hour and at every change of a setting.

**When not.** At night, under an alarm, a message, the camera, the agent's picture; and when the screen is changed twice in 0.7 s,
because whoever turns the knob fast wants the pages. Turned to by hand, a transition takes three quarters of its time.

**The pictures.** `displayRead()` takes the shown frame out of the driver's own buffer, and the new page out of the one being
drawn, so that every page, clock, clip and Lua screen has transitions without knowing of them. While a Lua screen has no first
picture yet, the old one stays. The new page goes on moving meanwhile, six pictures a second.

**Sound** is silent over music and speech, at night, and when internal RAM is short. **Light** goes by the switch "events" of the strip.

    c++ -std=c++17 -isystem <ArduinoJson/src> tools/transit/transit_host.cpp src/transit/transit.cpp src/transit/scenes.cpp -o t && ./t check
    python3 tools/transit/sheet.py old.raw new.raw out.png [names]     # each as a strip of pictures, 128 x 64 x RGB
