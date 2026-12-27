#!/usr/bin/env python3
"""measure.py a.wav left_hz right_hz: level against -6.2 dB full scale and what is not the sine, over the second second."""
import struct, math, wave, sys
w = wave.open(sys.argv[1]); w.readframes(48000); d = struct.unpack('<96000h', w.readframes(48000)); bad = 0
for c, f in ((0, float(sys.argv[2])), (1, float(sys.argv[3]))):
    x = [d[2*i+c]/32768 for i in range(48000)]; W = 2*math.pi*f/48000
    s = sum(v*math.sin(W*i) for i, v in enumerate(x))/24000; k = sum(v*math.cos(W*i) for i, v in enumerate(x))/24000
    r = sum((v-s*math.sin(W*i)-k*math.cos(W*i))**2 for i, v in enumerate(x))/48000; a = math.hypot(s, k)
    lv, n = 20*math.log10(a/(16000/32768)+1e-9), 10*math.log10(r/(a*a/2)+1e-12); bad |= abs(lv) > .5 or n > -40
    print(f"{'LR'[c]} {f:.0f} Hz: level {lv:+.2f} dB, noise and distortion {n:.1f} dB")
sys.exit(bad)
