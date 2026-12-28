# sky: the aircraft for AviaRadar

`SKY_ENABLED`, off in the plain build, on in `matrix-waveshare-rgb-agent`. Needs the network broker and the Lua effects.

- **Source:** [adsb.fi](https://adsb.fi) open data, `opendata.adsb.fi/api/v3/lat/43.55/lon/7.01/dist/44`. Personal, non-commercial
  use only, and adsb.fi has to be named. No reserve source: the owner's decision of 28 December 2026.
- **When:** every 20 s, only while a script reads `sky` and 3 s after. After failures: twice at the same pace, then 30 s,
  doubling to 5 min. Opening the page again asks at once.
- **Files:** `sky_model.h` reads the answer and says who is who (plain C++, `python3 tools/sky/check_sky.py`), `sky.cpp` asks and
  hands the lists over, `sky_lua.cpp` is the table `sky`. Its contract is at the head of `docs/aviaradar/aviaradar.lua`.
- **On the twin:** `python3 tools/sky/fake_adsbfi.py [recorded answer]`. Do not commit recorded answers.
- **To see it:** `/api/info`, `sky`.
