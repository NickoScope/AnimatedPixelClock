# The bench of two twins

How the module was tried on 30 December 2026, without a real panel.

1. `tw.sh start a 3000` and `tw.sh start b 3000`: two virtual panels, web on 8181 and 8281, their telex lines on 9134 and 9234.
2. A twin's network does not see this computer's loopback: `../road.py ADDRESS 9134 9234` carries what the twins dial.
3. `../twins.py 127.0.0.1:8181 127.0.0.1:8281 ADDRESS 9234 9134`: numbers, books, telegrams both ways and two at once.
4. `many.py 5`, `cut.py` (with `road.py ADDRESS 9234 --cut-after 70`), `subscribers.py ADDRESS`, `shots.py`.

Measured there (internal memory, bytes): without the module 26 496 free, least 13 360; with it and telegrams going 20 844 free,
least 15 652 and 14 696. Before the answer of `/api/telex` went into PSRAM the least was 124.

Since 30 December 2026:
- `clean.py` empties both boxes first: a box of 40 unread telegrams takes no more, as it should.
- `call.py [shots.png]` is a whole talk: invite, ring, answer, a sealed voice and pictures into the called panel, the picture on
  its screen, a Sense that is not there on the first twin's wire, the microphone's click, ringing off, a refusal, a new key.
  It needs OpenSSL (Homebrew's `openssl@3`), `TWIN_PIN`, and `TWIN_TOOLS` with `grab.py` for the pictures. `tw.sh` gives
  each twin a second UDP door: 4231 and 4232 on this computer lead to the panels' port of a talk, 4211.
- The Minitel's office may hold a certificate: `virtual_subscribers.py --papers DIR` (the library's `services/telex3615`);
  then run `OFFICE_PAPERS=1 subscribers.py ADDRESS`. The gateway: `services/telegram_gateway/tools/bench_panel.py`.
- The second twin may hold a P-256 key (`ca.py device-key DIR --p256`, then `papers` with the PIN).
- A twin is started for a number of seconds (`tw.sh start a 40000`) and then ends by itself. After a start it may run an
  older build: wait for `"proof":2` in `/api/telex`, push again if it does not come. `build` of `/api/info` tells nothing.
- `all.sh ADDRESS` runs the whole of it on two running twins and says `all: well` or what failed.
- `hear.py OUT.wav` keeps what a twin has heard in a talk as sound (a test build sends it here, UDP 4299); `udp_door.py`
  lets a real Sense on the Wi-Fi into a twin's talk; `tools/link/bridge.py` with `BRIDGE_NET=1` gives a real Sense the home's
  Wi-Fi in place of the twin's own. The day's order: `xiao/pending/SENSE-DAY.md`.
