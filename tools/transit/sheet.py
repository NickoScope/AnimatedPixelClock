#!/usr/bin/env python3
"""Every transition as a strip of eight frames: python3 tools/transit/sheet.py a.raw b.raw out.png [name ...]. Needs Pillow."""
import concurrent.futures as cf, pathlib, subprocess, sys, tempfile
from PIL import Image, ImageDraw
R = pathlib.Path(__file__).resolve().parents[2]; names = sys.argv[4:] or sorted(p.stem for p in (R / "tools/transit/scripts").glob("*.lua")); K, F = 2, 7
subprocess.run(["sh", R / "tools/transit/build.sh"], check=True)
def run(n):
    with tempfile.TemporaryDirectory() as t:
        p = subprocess.run([R / "tools/transit/trhost", R / f"tools/transit/scripts/{n}.lua", str(F), t + "/o", "--old", sys.argv[1], "--new", sys.argv[2], "--panel-limits"], capture_output=True, text=True)
        if p.returncode: print(n, p.stderr.strip().splitlines()[:1]); return b"\0" * 24576 * F
        return open(t + "/o", "rb").read()
im = Image.new("RGB", (F * (128 * K + 4), len(names) * (64 * K + 16)), (60, 60, 60)); d = ImageDraw.Draw(im)
with cf.ThreadPoolExecutor(6) as ex:
    for i, (n, raw) in enumerate(zip(names, ex.map(run, names))):
        d.text((3, i * (64 * K + 16) + 2), n, fill=(255, 255, 120))
        for k in range(F): im.paste(Image.frombytes("RGB", (128, 64), raw[k * 24576:(k + 1) * 24576]).resize((128 * K, 64 * K), 0), (k * (128 * K + 4), i * (64 * K + 16) + 14))
im.save(sys.argv[3])
