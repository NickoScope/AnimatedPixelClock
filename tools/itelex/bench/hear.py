"""What a twin has heard in a talk, kept as a WAV on this computer. A test build of the panel sends here every packet of
voice it has opened, as sound; this puts them in the order they were said, silence where one is missing.

    hear.py OUT.wav [SECONDS]        listens on UDP 4299 until nothing has come for 3 s (or for SECONDS at the most)
"""
import socket, struct, sys, time, wave
out, most = sys.argv[1], float(sys.argv[2]) if len(sys.argv) > 2 else 600
s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); s.bind(("0.0.0.0", 4299)); s.settimeout(0.5)
got, t0, last, turn, was = {}, time.time(), None, 0, None      # the count of 16 bits turns over every 22 minutes
while time.time() - t0 < most and (last is None or time.time() - last < 3):
    try: d = s.recv(2048)
    except socket.timeout: continue
    if len(d) != 646: continue
    seq, ms = struct.unpack("<HI", d[:6])
    if was is not None and seq < was - 30000: turn += 1
    if was is not None and seq > was + 30000 and turn: seq -= 65536
    was = max(was or 0, seq) if was is None or abs(seq - was) < 30000 else seq
    got[turn * 65536 + seq] = d[6:]; last = time.time()
if not got: print("nothing was heard"); sys.exit(1)
a, b = min(got), max(got)
with wave.open(out, "wb") as w:
    w.setnchannels(1); w.setsampwidth(2); w.setframerate(16000)
    for k in range(a, b + 1): w.writeframes(got.get(k, bytes(640)))
print("heard %d packets of %d, %.1f s: %s" % (len(got), b - a + 1, (b - a + 1) * 0.02, out))
