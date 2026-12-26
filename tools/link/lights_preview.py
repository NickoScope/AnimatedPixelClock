#!/usr/bin/env python3
"""The strip's effects (src/link/lights.h) as a picture: LEDs across, eight seconds down.
    python3 tools/link/lights_preview.py out.png [LEDs]        needs Pillow"""
import pathlib, subprocess, sys, tempfile
from PIL import Image
ROOT = pathlib.Path(__file__).resolve().parents[2]
CPP = r'''
#include "lights.h"
#include <stdio.h>
#include <stdlib.h>
int main(int, char **v) { lights::Memory M; lnk::Light L = {0, 255, 60, 20, 30, 80, 255, 80, 50, (uint8_t)atoi(v[1]), 0}; uint8_t o[lights::kMost * 3];
  for (int e = 1; e < lights::EFFECTS; e++) for (int t = 0; t < 8000; t += 40) { L.effect = e; float m[32];
    for (int i = 0; i < 32; i++) m[i] = (i < 6 ? powf(1 - fmodf(t / 480.0f, 1), 2) : 0.3f + 0.3f * sinf(t / 300.0f + i));
    lights::frame(M, L, t, m, o); fwrite(o, 3, L.count, stdout); } }
'''
n = int(sys.argv[2]) if len(sys.argv) > 2 else 15
with tempfile.TemporaryDirectory() as d:
    d = pathlib.Path(d); (d / "p.cpp").write_text(CPP)
    subprocess.run(["c++", "-std=c++11", "-O1", f"-I{ROOT / 'src/link'}", str(d / "p.cpp"), "-o", str(d / "p")], check=True)
    raw = subprocess.run([str(d / "p"), str(n)], stdout=subprocess.PIPE, check=True).stdout
k = len(raw) // (200 * n * 3)
sheet = Image.new("RGB", (k * (n * 8 + 10), 400), (40, 40, 46))
for e in range(k):
    m = Image.frombytes("RGB", (n, 200), raw[e * 200 * n * 3:(e + 1) * 200 * n * 3]).point(lambda x: int(255 * (x / 255) ** (1 / 2.2)))
    sheet.paste(m.resize((n * 8, 400), 0), (e * (n * 8 + 10), 0))
sheet.save(sys.argv[1])
