#!/usr/bin/env python3
"""Every transition as a strip of six frames: python3 tools/transit/sheet.py a.raw b.raw out.png [name ...]. Needs Pillow."""
import pathlib, re, subprocess, sys, tempfile
from PIL import Image, ImageDraw
R = pathlib.Path(__file__).resolve().parents[2]; J = sorted((R / ".pio/libdeps").glob("*/ArduinoJson/src"))[0]
names = sys.argv[4:] or re.findall(r'"name":"(\w+)"', (R / "src/transit/transit_book.h").read_text(encoding="utf-8"))
K, F = 2, 8
with tempfile.TemporaryDirectory() as t:
    subprocess.run(["c++", "-std=c++17", "-O2", "-isystem", J, R / "tools/transit/transit_host.cpp", R / "src/transit/transit.cpp", R / "src/transit/scenes.cpp", "-o", t + "/h"], check=True)
    im = Image.new("RGB", (F * (128 * K + 4), len(names) * (64 * K + 16)), (60, 60, 60)); d = ImageDraw.Draw(im)
    for i, n in enumerate(names):
        subprocess.run([t + "/h", "strip", sys.argv[1], sys.argv[2], t + "/o", n, str(F)], check=True); raw = open(t + "/o", "rb").read()
        d.text((3, i * (64 * K + 16) + 2), n, fill=(255, 255, 120))
        for k in range(F): im.paste(Image.frombytes("RGB", (128, 64), raw[k * 24576:(k + 1) * 24576]).resize((128 * K, 64 * K), 0), (k * (128 * K + 4), i * (64 * K + 16) + 14))
    im.save(sys.argv[3])
