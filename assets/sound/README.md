# synth.bank

Recorded instruments of the synthesizer: nylon guitar, solo violin, string section, trumpet, drum kit. 82 recordings, 2.9 MB.
The panel keeps it in its flash as `/sound/synth.bank`; send it on the Sound page's upload (`POST /api/sound/upload`).

All sources are CC0 1.0 (public domain):

- VSCO 2 Community Edition, Versilian Studios: https://github.com/sgossner/VSCO-2-CE
- Virtuosity Drums, Versilian Studios: https://github.com/sfzinstruments/virtuosity_drums
- Spanish classical guitar, FreePats: https://github.com/freepats/spanish-classical-guitar

Made by `tools/sound/bank_build.cpp` from the files `tools/sound/bank_sources.py` picks.
For the card: `067.bank`, a tenor saxophone out of VCSL (CC0, https://github.com/sgossner/VCSL), made by `bank_build wavs 067.bank tenor`. Put it into `/sounds/instruments/`, named by its General MIDI number.
