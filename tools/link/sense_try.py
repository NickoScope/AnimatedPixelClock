#!/usr/bin/env python3
"""The Sense's camera and microphone tried by its USB, this computer playing the panel.

    ~/.platformio/penv/bin/python tools/link/sense_try.py /dev/cu.usbmodem1101 OUT_DIR live|photo|watch|listen|rec [seconds]"""
import os, struct, sys, time
import serial
import importlib.util
spec = importlib.util.spec_from_file_location("bridge", os.path.join(os.path.dirname(os.path.abspath(__file__)), "bridge.py"))
src = open(spec.origin).read().rsplit("\nmain()", 1)[0]
exec(compile(src, spec.origin, "exec"))
KIND = {1: "live.jpg", 2: "photo.jpg", 3: "sound.wav"}
port, out, what = sys.argv[1:4]
secs = float(sys.argv[4]) if len(sys.argv) > 4 else 10
s = serial.Serial(port, 115200, timeout=0.005)
buf, t0, at_w, at_o, got, want, n = b"", time.time(), 0, 0, b"", None, {}
asked = 0
def ask():
    global asked
    s.write(pack(20, 0, struct.pack("<BBI", want[0], want[1], len(got)))); asked = time.time()
last = {}
while time.time() - t0 < secs:
    now = time.time()
    if now - at_w > 1: s.write(pack(16, 0, struct.pack("<BBI", 1, 0, 0))); at_w = now
    if now - at_o > 2:
        at_o = now
        if what in ("live", "watch"): s.write(order("camera", what))
        elif what == "photo": s.write(order("camera", "photo", 0, 77))
        elif what == "rec": s.write(order("sound", "rec", 4, 78))
        else: s.write(order("sound", "listen"))
    if want and now - asked > 0.4: ask()
    fs, buf = frames(buf + s.read(8192))
    for t, q, d in fs:
        n[t] = n.get(t, 0) + 1
        if t == 8:
            k, i, size, w, h = struct.unpack("<BBIHH", d)
            if not want: want, got, begun = (k, i, size), b"", time.time(); ask()
        elif t == 9 and want:
            k, i, a = struct.unpack("<BBI", d[:6])
            if (k, i, a) != (want[0], want[1], len(got)): continue
            got += d[6:]; ask()
            if len(got) >= want[2]:
                open(os.path.join(out, KIND[k]), "wb").write(got); n["done"] = n.get("done", 0) + 1
                if k != 1: print(f"{time.time() - t0:6.2f} {KIND[k]}: {len(got)} B in {time.time() - begun:.1f} s"); secs = min(secs, time.time() - t0 + 1)
                want = None
        elif t in (3, 6, 7, 10):
            line = show(t, q, d)
            if t != 10 or n[10] % 12 == 0:
                if last.get((t, d[0])) != line: print(f"{time.time() - t0:6.2f} {line}", flush=True)
                last[(t, d[0])] = line
print("frames by type:", n)
