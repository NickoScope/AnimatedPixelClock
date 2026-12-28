# The page /home

What the panel and the house do for each other, on one page (2.32.0, the owner's word of 2026-12-28).

| Part | Whose work it is | What is here |
|---|---|---|
| The visualizer as a screen | `viz`, `audio` | when it stands in the walk (never, while music plays, always); whether it comes by itself when music begins and goes when it ends |
| Brightness by the sun | the errands (`agent/errands.cpp`) | the page keeps two errands, `sunset` and `sunrise`, each with one step `brightness` |
| The room's climate for Home Assistant | `climate/climate.cpp` | the switch; the numbers are the Sense's BME688, by MQTT discovery |
| Notes and cards | `notify`, `cards` | their switch and side, a trial of each, and a ready automation to paste into Home Assistant |

Music means the panel's own loudspeaker (`soundMusic()`: a station, a file, a song, not a screen's own sounds) or the player Home
Assistant follows, if a microphone of the Sense can hear it. A pause under four seconds is no end of it. The visualizer does not come
over the night clock, an answer, an alarm, a clip or a page the knob is inside; turned away from, it waits for the next music.

`GET /api/home` tells the state. `POST` takes any of `walk` 0..2, `auto`, `style`, `notify`, `top`, `climate`, and `card` true for a trial card.
NVS `home`: `vizWalk`, `vizAuto`.
