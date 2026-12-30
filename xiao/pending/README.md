# Pending: the Sense's module of a talk

`call.cpp` sends the microphone to the other panel while a talk lasts (NickoTel, `src/itelex/README.md`). It was written and
compiled on 30 December 2026 and **has never run on a Sense**. It is kept here, outside `xiao/src`, on purpose: the panel's
build makes a new Sense firmware whenever anything in `xiao/src` or `src/link/link_proto.h` changes, puts it into the panel's
own firmware, and the panel then offers it to its Sense by itself. An untried module must not travel that way.

To try it, on a Sense on the desk:

1. `git apply xiao/pending/sound_ring.patch` (the microphone as a ring: `soundRing`, `soundRingAt`).
2. `git mv xiao/pending/call.cpp xiao/src/call.cpp`.
3. Give the Sense's firmware a number of its own in `xiao/platformio.ini`.
4. `pio run -d xiao -t upload` by the Sense's own USB, and see that camera, microphone, radio, strip and knob work as before.
5. Only then let the panel's build carry it: move the lines of `src/link/talk_proto.h` into `link_proto.h`.

Until then a real Sense does not say it can talk (`CAN_TALK`), and the panel's screen says НЕТ МОДУЛЯ SENSE to one who opens
the microphone. On the bench a stand-in says it for it (`tools/itelex/bench/call.py`).
