# The day a spare Sense is on the desk: its voice into a virtual panel

No real panel takes part. The Sense is on this Mac's USB; a twin stands for its panel; a second twin is the one called.
What is tried: the real microphone, the coder, the cipher, the home's Wi-Fi, and the called panel's opening of it. What comes
out is a WAV on this Mac to listen to. What is not tried: a real loudspeaker, a real panel's memory and Wi-Fi.

Things only the owner does (they touch the Sense's USB, or are his secrets): steps 2, 3 and 5.

1. **Before.** Merge the panel's `main` into this branch (2.59.0 at least: until then an answer of the agent stopped the panel's
   loop for 4-5 s, and the wire to the Sense with it). Both twins run the test build and `tools/itelex/bench/all.sh ADDRESS` says `all: well`.
2. **The Sense's firmware**, as `README.md` here says: apply `sound_ring.patch`, move `call.cpp` into `xiao/src`,
   then with the Sense on USB: `pio run -d xiao -t upload`. No number to give: the build's fingerprint is what counts.
   Do this in a copy of the checkout or take it back afterwards (`git checkout xiao/src xiao/dist`, `git mv` back): the
   branch must keep the released Sense firmware until the module has been tried.
3. **The bridge**, in a terminal of the owner's, with the Sense's port (`ls /dev/cu.usbmodem*`):
   `BRIDGE_NET=1 ~/.platformio/penv/bin/python tools/link/bridge.py /dev/cu.usbmodemXXXX http://127.0.0.1:8181 900`
   It asks for the home's Wi-Fi (the password is not shown): a twin knows only its own made-up network.
   The twin's firmware must carry the same Sense firmware as the Sense has, or it offers it an "update": build the test
   env from the same copy as step 2.
4. **A door and an ear** on this Mac:
   `python3 tools/itelex/bench/udp_door.py 4242 4232` and `python3 tools/itelex/bench/hear.py ~/sense-voice.wav 300`.
   Tell the called twin to name the door: `{"op":"set","mediaHost":"ADDRESS","mediaPort":4242}` to `:8281/api/telex`.
5. **The call.** On the first twin's page (`http://127.0.0.1:8181/telex`) call 10201; on the second's answer. The
   microphone opens only by a click of the knob: the Sense's own knob, or `http://127.0.0.1:8181/api/ir/do?fn=ok` for the
   twin. Speak for ten seconds, click again, ring off.
6. **What to look at:** the Sense's line `call` on `:8181/sense` (joining, listening, talking; `sent`); the door's count;
   `talk.voiceIn` of the second twin; then the WAV.

If the Sense does not say it can talk, the twin's screen says НЕТ МОДУЛЯ SENSE: the firmware of step 2 is not on it.
