#!/usr/bin/env python3
"""The charts of the yachts' page, one for each port of the Riviera, into src/yachtradar/ports.h.

A chart never changes, so all of it is settled here: 64x64 in RGB565, the sea coloured by its depth, the land by its height
with the sun in the north-west, the shore drawn on top. The panel copies it and draws the vessels over it. Until 2.25.0 there was
the bay of Cannes alone (yr_basemap_gen.py, git); its frame is as it was.

  python3 tools/yr_ports.py fetch            OpenStreetMap's shore, EU-DEM and GEBCO, into tools/yr_data/<port>.json
  python3 tools/yr_ports.py [--png out.png]  the charts out of those files, no network

The shore: (c) OpenStreetMap contributors, ODbL. Heights: EU-DEM 25 m, gaps from SRTM 30 m; depths: GEBCO 2020; both by
opentopodata.org."""
import json, math, pathlib, struct, sys, time, urllib.parse, urllib.request, zlib

ROOT = pathlib.Path(__file__).resolve().parent.parent
DATA, OUT = ROOT / "tools/yr_data", ROOT / "src/yachtradar/ports.h"
# id, the name on the panel, the middle, km to the outer ring. From the Italian side to the west.
PORTS = [("monaco", "MONACO", 43.7330, 7.4260, 4.0), ("villefranche", "VILLEFRANCHE", 43.6930, 7.3180, 3.2),
         ("nice", "NICE", 43.6800, 7.2500, 5.5), ("antibes", "ANTIBES", 43.5650, 7.1300, 5.5),
         ("cannes", "CANNES", 43.5030, 7.0050, 19 / 3), ("sttropez", "ST TROPEZ", 43.2850, 6.6450, 6.3)]
W, CX, CY, RPX, SS = 64, 31.0, 32.0, 31.0, 6
MAPDIM = 0.55                              # the vessels have to be the brightest thing there
SHOAL, AZURE, DEEP = (46, 190, 190), (16, 92, 168), (6, 26, 64)
LOW, MID, HIGH = (26, 66, 38), (74, 86, 44), (126, 74, 52)
SHORE, RING = (235, 245, 190), (180, 220, 255)


def to_px(port, la, lo):
    k = RPX / port[4]
    return CX + (lo - port[3]) * 111.32 * math.cos(math.radians(port[2])) * k, CY - (la - port[2]) * 110.574 * k
def to_geo(port, x, y):
    k = port[4] / RPX
    return port[2] + (CY - y) * k / 110.574, port[3] + (x - CX) * k / (111.32 * math.cos(math.radians(port[2])))


def ask(url, data=None):
    for n in range(4):
        try:
            return json.load(urllib.request.urlopen(urllib.request.Request(url, data, {"User-Agent": "led-panel-map/1.0"}), timeout=45))
        except Exception as e:
            print("  again:", repr(e)[:90], flush=True); time.sleep(3 + 5 * n)
    sys.exit("no answer from " + url[:60])
def heights(sets, points):
    out = []
    for i in range(0, len(points), 100):
        d = ask("https://api.opentopodata.org/v1/" + sets, urllib.parse.urlencode({"locations": "|".join("%.5f,%.5f" % p for p in points[i:i + 100])}).encode())
        out += [r["elevation"] for r in d["results"]]
        time.sleep(1.1)                    # their limit is a call a second, a thousand a day
    return out
def fetch(only):
    for p in PORTS:
        f = DATA / (p[0] + ".json")
        if only and p[0] not in only or not only and f.exists():
            continue
        (s, w), (n, e) = to_geo(p, -10, W + 10), to_geo(p, W + 10, -10)
        q = '[out:json][timeout:40];(way["natural"="coastline"](%.4f,%.4f,%.4f,%.4f);way["man_made"~"breakwater|pier|groyne"](%.4f,%.4f,%.4f,%.4f););out geom;' % ((s, w, n, e) * 2)
        d = ask("https://overpass-api.de/api/interpreter", urllib.parse.urlencode({"data": q}).encode())
        ways = [[int("natural" in x["tags"]), [[round(g["lat"], 5), round(g["lon"], 5)] for g in x["geometry"]]] for x in d["elements"] if "geometry" in x]
        cov = mask(p, ways)
        at = [(x, y) for y in range(-1, W + 1) for x in range(-1, W + 1) if any(cov[min(63, max(0, y + j))][min(63, max(0, x + i))] > 0 for j in (-1, 0, 1) for i in (-1, 0, 1))]
        land = heights("eudem25m,srtm30m", [to_geo(p, x + .5, y + .5) for x, y in at])
        grid = [(x, y) for y in range(-2, W + 6, 4) for x in range(-2, W + 6, 4)]      # GEBCO has a point every 460 m
        sea = heights("gebco2020", [to_geo(p, x, y) for x, y in grid])
        f.write_text(json.dumps({"frame": p[2:], "fetched": time.strftime("%Y-%m-%d"), "ways": ways, "land": {"%d,%d" % a: round(v or 0) for a, v in zip(at, land)}, "sea": [round(v or 0) for v in sea]}, separators=(",", ":")))
        print(p[0], len(ways), "ways,", len(at), "heights,", len(sea), "depths", flush=True)


def mask(p, ways):
    """How much of each pixel is land. OpenStreetMap draws a shore with the land on its left: the shore is a wall on a fine grid,
    what it parts is filled piece by piece, and each piece is what most of the shore beside it says."""
    N, O = (W + 8) * SS, 4 * SS
    wall, votes = bytearray(N * N), []
    for shore, line in ways:
        if not shore: continue
        q = [to_px(p, *a) for a in line]
        for (x0, y0), (x1, y1) in zip(q, q[1:]):
            x0, y0, x1, y1 = (v * SS + O for v in (x0, y0, x1, y1))
            n = max(1, int(max(abs(x1 - x0), abs(y1 - y0)) * 2)); L = math.hypot(x1 - x0, y1 - y0) or 1
            nx, ny = (y1 - y0) / L, -(x1 - x0) / L                # to the left of the way, y goes down
            for i in range(n + 1):
                x, y = x0 + (x1 - x0) * i / n, y0 + (y1 - y0) * i / n
                if 0 <= x < N and 0 <= y < N: wall[int(y) * N + int(x)] = 1
                votes += [(x + nx * 2, y + ny * 2, 1), (x - nx * 2, y - ny * 2, -1)] if i % 2 == 0 else []
    piece, count = [-1] * (N * N), 0
    for s in range(N * N):
        if wall[s] or piece[s] >= 0: continue
        stack = [s]; piece[s] = count
        while stack:
            a = stack.pop(); x = a % N
            for b, ok in ((a - 1, x > 0), (a + 1, x < N - 1), (a - N, a >= N), (a + N, a < N * N - N)):
                if ok and not wall[b] and piece[b] < 0: piece[b] = count; stack.append(b)
        count += 1
    say = [0] * count
    for x, y, v in votes:
        if 0 <= x < N and 0 <= y < N and piece[int(y) * N + int(x)] >= 0: say[piece[int(y) * N + int(x)]] += v
    cov = [[0.0] * W for _ in range(W)]
    for y in range(W):
        for x in range(W):
            c = 0
            for j in range(SS):
                for i in range(SS):
                    a = (O + y * SS + j) * N + O + x * SS + i
                    c += .5 if wall[a] else say[piece[a]] > 0
            cov[y][x] = c / SS / SS
    return cov


def mix(a, b, t):
    t = min(1.0, max(0.0, t))
    return [a[i] + (b[i] - a[i]) * t for i in range(3)]
def chart(p):
    T = json.loads((DATA / (p[0] + ".json")).read_text())
    assert [round(v, 4) for v in T["frame"]] == [round(v, 4) for v in p[2:]], p[0] + ": another frame, fetch it again"
    cov, G = mask(p, T["ways"]), 18      # G: the depths are 18 by 18
    E = lambda x, y: max(0, T["land"].get("%d,%d" % (x, y), 0))
    def depth(x, y):
        u, v = (x + 2.5) / 4, (y + 2.5) / 4; i, j = int(u), int(v); fu, fv = u - i, v - j
        d = lambda a, b: max(2, -T["sea"][min(G - 1, b) * G + min(G - 1, a)])
        return (d(i, j) * (1 - fu) + d(i + 1, j) * fu) * (1 - fv) + (d(i, j + 1) * (1 - fu) + d(i + 1, j + 1) * fu) * fv
    buf = [[None] * W for _ in range(W)]
    for y in range(W):
        for x in range(W):
            d, e = depth(x, y), E(x, y)
            w = mix(SHOAL, AZURE, d / 60) if d <= 60 else mix(AZURE, DEEP, (d - 60) / 500)
            base = mix(LOW, MID, e / 90) if e < 90 else mix(MID, HIGH, (e - 90) / 300)
            sh = min(1.6, max(.55, 1 + .0045 * 6.33 / p[4] * ((E(x + 1, y) - E(x - 1, y)) / 2 + (E(x, y + 1) - E(x, y - 1)) / 2)))
            buf[y][x] = [v * MAPDIM for v in mix(w, [min(255.0, c * sh) for c in base], cov[y][x])]
    def dot(x, y, c, a):
        x0, y0 = math.floor(x), math.floor(y); fx, fy = x - x0, y - y0
        for i, j, k in ((0, 0, (1 - fx) * (1 - fy)), (1, 0, fx * (1 - fy)), (0, 1, (1 - fx) * fy), (1, 1, fx * fy)):
            if 0 <= x0 + i < W and 0 <= y0 + j < W:
                q = buf[y0 + j][x0 + i]
                for n in range(3): q[n] = q[n] * (1 - a * k) + c[n] * a * k
    def line(q, c, a):                      # a light every half a pixel of its length, whatever the points are
        left = 0.0
        for (x0, y0), (x1, y1) in zip(q, q[1:]):
            L = math.hypot(x1 - x0, y1 - y0)
            while left < L: dot(x0 + (x1 - x0) * left / L - .5, y0 + (y1 - y0) * left / L - .5, c, a); left += .5
            left -= L
    for r, a in ((RPX * 2 / 3, .10), (RPX, .14)):
        line([(CX + .5 + r * math.cos(t / 60 * math.pi), CY + .5 + r * math.sin(t / 60 * math.pi)) for t in range(121)], RING, a)
    line([(CX + .5, 1), (CX + .5, 62)], RING, .09); line([(0, CY + .5), (62, CY + .5)], RING, .09)
    for shore, w in T["ways"]:
        line([to_px(p, *a) for a in w], SHORE, .30 if shore else .22)
    return [[[int(min(255, v)) for v in q] for q in row] for row in buf], T["fetched"]


def main():
    if sys.argv[1:2] == ["fetch"]: return fetch(sys.argv[2:])
    maps = [(p, *chart(p)) for p in PORTS]
    t = '''#pragma once
// GENERATED by tools/yr_ports.py - do not edit.
//
// The ports of the yachts' page, 64x64 in RGB565 each: the sea by its depth, the land by its height, the shore on top.
// Shore: (c) OpenStreetMap contributors, ODbL. Heights: EU-DEM, SRTM; depths: GEBCO 2020, by opentopodata.org.
#include <stdint.h>

#define YR_MAP_W 64
#define YR_MAP_H 64
'''
    for p, buf, when in maps:
        v = [(r & 0xF8) << 8 | (g & 0xFC) << 3 | b >> 3 for row in buf for r, g, b in row]
        t += "\nstatic const uint16_t kYr_%s[YR_MAP_W * YR_MAP_H] = {      // %s\n" % (p[0], when)
        t += "\n".join("  " + " ".join("0x%04X," % a for a in v[i:i + 16]) for i in range(0, len(v), 16)) + "\n};\n"
    t += "\nstruct YrPort { const char *id, *name; float lat, lon, km; const uint16_t *map; };      // km: to the outer ring\nstatic const YrPort kYrPorts[] = {\n"
    t += "".join('  {"%s", "%s", %.4ff, %.4ff, %.4ff, kYr_%s},\n' % (p[0], p[1], p[2], p[3], p[4], p[0]) for p in PORTS) + "};\n"
    OUT.write_text(t)
    print(OUT.name + ":", len(maps), "charts,", len(maps) * 8192, "B")
    if "--png" in sys.argv:
        K, C = 7, 3; w, h = C * (W * K + 8), 2 * (W * K + 8); b = [bytearray(b"\x40" * (w * 3)) for _ in range(h)]
        for k, (p, buf, _) in enumerate(maps):
            ox, oy = k % C * (W * K + 8), k // C * (W * K + 8)
            for y in range(W * K):
                for x in range(W * K):
                    b[oy + y][(ox + x) * 3:(ox + x) * 3 + 3] = bytes(buf[y // K][x // K])
        z = lambda n, d: struct.pack(">I", len(d)) + n + d + struct.pack(">I", zlib.crc32(n + d))
        pathlib.Path(sys.argv[sys.argv.index("--png") + 1]).write_bytes(b"\x89PNG\r\n\x1a\n" + z(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) + z(b"IDAT", zlib.compress(b"".join(b"\0" + bytes(r) for r in b))) + z(b"IEND", b""))


main()
