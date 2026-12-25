#!/usr/bin/env python3
"""A scene as the panel would take it: the panel's own checks, then a trial run.

    scene_try.py script.lua [sheet.png]

Runs validate.py (src/lua/lua_store.cpp itself) and fxhost, the firmware's Lua
runtime with the panel's limits. Prints one line, which the agent reads:
    OK <the most pixels lit in a frame>      ERR <why the panel would refuse it>
fxhost draws on this computer, so a frame that is too slow only on the panel
is not caught here."""
import pathlib, struct, subprocess, sys, tempfile, zlib

SIM = pathlib.Path(__file__).resolve().parents[2] / "luasim"
W, H, FR, SHOTS, Z = 128, 64, 90, 6, 4


def build():
    """fx_parity.py's own build(), without its run."""
    p = SIM / "fx_parity.py"
    src = p.read_text(encoding="utf-8").rstrip()
    assert src.endswith("main()")
    g = {"__name__": "fx_parity", "__file__": str(p)}
    exec(compile(src[:-len("main()")], str(p), "exec"), g)
    g["build"]()


def png(path, frames):
    cols = 3
    rows = (len(frames) + cols - 1) // cols
    gap = 6
    w, h = cols * W * Z + (cols - 1) * gap, rows * H * Z + (rows - 1) * gap
    img = bytearray(bytes((40, 40, 46)) * (w * h))
    for n, f in enumerate(frames):
        ox, oy = (n % cols) * (W * Z + gap), (n // cols) * (H * Z + gap)
        for y in range(H):
            row = b"".join(f[(y * W + x) * 3:(y * W + x) * 3 + 3] * Z for x in range(W))
            for k in range(Z):
                at = ((oy + y * Z + k) * w + ox) * 3
                img[at:at + len(row)] = row
    raw = b"".join(b"\0" + bytes(img[y * w * 3:(y + 1) * w * 3]) for y in range(h))
    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    pathlib.Path(path).write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
                                   + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))


def main():
    if sys.argv[1:] == ["--build"]:
        build()
        return 0
    script = pathlib.Path(sys.argv[1]).resolve()
    sys.path.insert(0, str(SIM))
    import validate
    v = validate.check(script)
    if not v:
        print("ERR проверка панели не запустилась")
        return 1
    if not v["ok"]:
        print("ERR", v["error"])
        return 2
    with tempfile.TemporaryDirectory() as d:
        raw = pathlib.Path(d) / "f.raw"
        try:
            r = subprocess.run([str(SIM / "fxhost"), str(script), str(FR), str(raw), "--panel-limits"],
                               cwd=SIM, capture_output=True, text=True, timeout=20)
        except subprocess.TimeoutExpired:
            print("ERR пробный прогон не уложился в 20 секунд")
            return 2
        if r.returncode:
            text = r.stderr.split("\nstack traceback")[0]
            lines = [x.strip() for x in text.splitlines() if x.strip() and "stack_used" not in x]
            print("ERR", (lines[-1] if lines else "пробный прогон остановлен")[:220])
            return 2
        data = raw.read_bytes()
    size = W * H * 3
    frames = [data[i:i + size] for i in range(0, len(data) - size + 1, size)]
    lit = max(sum(1 for p in range(0, size, 3) if f[p] | f[p + 1] | f[p + 2]) for f in frames)
    if len(sys.argv) > 2:
        png(sys.argv[2], [frames[i * (len(frames) - 1) // (SHOTS - 1)] for i in range(SHOTS)])
    print("OK", lit)
    return 0


sys.exit(main())
