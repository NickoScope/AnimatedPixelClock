# Festive screens

A screen of the store that names its day in its first lines,

    -- @holiday 01-02 11:15

(month-day and the hour of the moment, every year) has the panel from a day before that moment to the end of that
day: `holidayLoop()` in `loop()` puts it on the screen when nobody has the panel, and the carousel waits while it is
up. A hand, the remote, the web page or the agent takes the panel away; ten minutes of quiet give it back. The night
clock, an answer and an alarm come before it. Of two that are due, a celebration going on comes before a countdown; of two countdowns, the nearer.

| File | What |
|---|---|
| `holiday_rule.h` | the rules, plain C++: the line's reading, the window, which of two |
| `holiday.cpp` | the store's screens read once, the loop's part, `/holidays`, `GET /api/holidays` |
| `holidays.in.html` | the page: name, day, hour, words, a photograph to choose and move; it draws the screen in the browser (canvas, a real typeface, 8 times finer and averaged down) and uploads it through `/api/lua/upload` |
| `screen.lua` | the screen the page fills in; `holidays.html` is the two together, by `tools/holiday/make_page.py` |

The photographs stay in the browser: the panel gets the finished 128 x 64 picture only.

Checks: `python3 tools/holiday/check_holiday.py` (the rules on a desk, and that the page is not stale).
