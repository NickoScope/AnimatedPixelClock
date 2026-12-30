# The bench of two twins

How the module was tried on 30 December 2026, without a real panel.

1. `tw.sh start a 3000` and `tw.sh start b 3000`: two virtual panels, web on 8181 and 8281, their telex lines on 9134 and 9234.
2. A twin's network does not see this computer's loopback: `../road.py ADDRESS 9134 9234` carries what the twins dial.
3. `../twins.py 127.0.0.1:8181 127.0.0.1:8281 ADDRESS 9234 9134`: numbers, books, telegrams both ways and two at once.
4. `many.py 5`, `cut.py` (with `road.py ADDRESS 9234 --cut-after 70`), `subscribers.py ADDRESS`, `shots.py`.

Measured there (internal memory, bytes): without the module 26 496 free, least 13 360; with it and telegrams going 20 844 free,
least 15 652 and 14 696. Before the answer of `/api/telex` went into PSRAM the least was 124.
