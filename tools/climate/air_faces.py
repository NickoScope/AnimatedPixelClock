#!/usr/bin/env python3
"""The faces of the room's air on the weather screen, drawn by the firmware's own weather_layout.h.

    python3 tools/climate/air_faces.py      writes preview/air_faces.png, fails if a pixel falls off the panel"""
import pathlib, subprocess, sys, tempfile
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import check_weather_screen as W
from PIL import Image

tmp = pathlib.Path(tempfile.mkdtemp())
exe = W.build(tmp)
Z, lines, off = 4, [], 0
for air in (1, 2, 3, 4, 5):
    for k, now in enumerate((9000, 11150)):
        lines.append(f"air{air}_{k} 1 15 48 1 0 0 1 {now} ffff fe40 8dff ffff 2 1 13 15 8 62 08:01 16:58 0 1 {25.3 if air > 1 else 24.6} 46 {air}")
(tmp / "s.txt").write_text("\n".join(lines) + "\n")
rows = subprocess.run([str(exe), str(tmp / "s.txt")], check=True, capture_output=True, text=True).stdout.splitlines()
sheet, n, i = Image.new("RGB", (2 * (128 * Z + 8), 5 * (64 * Z + 8)), (40, 40, 46)), 0, 0
while i < len(rows):
    if not rows[i].startswith("FRAME"):
        i += 1
        continue
    off += int(rows[i].split()[2])
    im = Image.new("RGB", (128, 64))
    for y in range(64):
        for x in range(128):
            im.putpixel((x, y), W.rgb(int(rows[i + 1 + y][x * 4:x * 4 + 4], 16)))
    sheet.paste(im.resize((128 * Z, 64 * Z), Image.NEAREST), (n % 2 * (128 * Z + 8), n // 2 * (64 * Z + 8)))
    n, i = n + 1, i + 65
sheet.save(W.HERE / "preview/air_faces.png")
print(f"{n} frames, {off} pixels off the panel")
sys.exit(off != 0 or n != 10)
