#!/usr/bin/env python3
"""A XIAO Sense that is not there, for the panel's test build on a twin (AGENT_TEST_HOST).

    python3 tools/link/fake_sense.py http://127.0.0.1:8081 PHOTO.jpg [seconds]

It says HELLO with the build that is inside the panel's firmware, so that no update begins, names its parts, and
answers the orders for a photo with PHOTO.jpg, and for a film with a few bytes and a clip of its small copies
(SMALL.jpg beside it, 128 x 64, if there is one). No camera and no microphone are behind it."""
import pathlib, struct, sys, time, urllib.request

def crc(b, c=0xFFFF):
    for x in b:
        c ^= x << 8
        for _ in range(8): c = ((c << 1) ^ 0x1021) & 0xFFFF if c & 0x8000 else (c << 1) & 0xFFFF
    return c
def pack(t, d, s=0):
    h = bytes([t, s]) + struct.pack("<H", len(d)) + d
    return b"\xA7\x5C" + h + struct.pack("<H", crc(h))
def frames(b):
    while (i := b.find(b"\xA7\x5C")) >= 0 and len(b) >= i + 8:
        n = struct.unpack("<H", b[i + 4:i + 6])[0]
        yield b[i + 2], b[i + 6:i + 6 + n]
        b = b[i + 8 + n:]
def part(i, name, note="", state=1): return pack(6, struct.pack("<BB12s40s", i, state, name.encode(), note.encode()))
def values(i, *v): return pack(7, bytes([i]) + b"".join(struct.pack("<8sf6s", k.encode(), x, u.encode()) for k, x, u in v))

url, photo, secs = sys.argv[1], pathlib.Path(sys.argv[2]).read_bytes(), float(sys.argv[3]) if len(sys.argv) > 3 else 60
build = (pathlib.Path(__file__).resolve().parents[2] / "xiao/dist/xiao.bin").read_bytes()[176:184]
small = pathlib.Path(sys.argv[2]).with_name("small.jpg")
clip = b""
if small.exists():
    j = small.read_bytes()
    clip = b"SCL1" + struct.pack("<HH", 4, 0) + b"".join(struct.pack("<II", len(j), k * 250) for k in range(4)) + j * 4
queue, done = [], set()
t0, said, told, shot, orders = time.time(), 0, 0, None, []
while time.time() - t0 < secs:
    out, now = b"", time.time()
    if now - said > 1: said = now; out += pack(1, struct.pack("<BHIHH", 1, 0x17, int(now - t0) + 5, 1000, 0) + b"fake".ljust(16, b"\0") + build)
    if now - told > 2:
        told = now
        out += part(1, "camera", "OV3660") + part(2, "i2c", "77 bme688") + part(3, "knob") + part(4, "sense", "slowest: knob, 0 ms") + part(5, "sound", "listening")
        out += values(2, ("temp", 23.4, "C"), ("hum", 41, "%"), ("press", 1025, "hPa"), ("gas", 50, "kOhm"), ("air", 88, "%")) + values(5, ("level", -52.5, "dB"), ("bpm", 0, "")) + values(4, ("chip", 44, "C"))
    if not shot and queue and now > queue[0][0]: _, k, i, b = queue.pop(0); shot = [i, 0, k, b]
    if shot and now - shot[1] > .3: shot[1] = now; out += pack(8, struct.pack("<BBIHH", shot[2], shot[0], len(shot[3]), 1024, 768))
    try: back = bytes.fromhex(urllib.request.urlopen(urllib.request.Request(url + "/api/link/test", data=("hex=" + out.hex()).encode()), timeout=20).read().decode())
    except OSError: time.sleep(1); continue
    todo = [back]
    while todo:
        more = b""
        for t, d in frames(todo.pop()):
            if t == 19:
                p, w, arg, i = struct.unpack("<12s12sHB", d); p, w = p.split(b"\0")[0].decode(), w.split(b"\0")[0].decode()
                if (p, w, arg) != (orders[-1] if orders else None): orders.append((p, w, arg)); print(f"{now - t0:6.1f} order {p} {w} {arg}", flush=True)
                if w in ("photo", "film") and i not in done:
                    done.add(i)
                    if w == "photo": queue.append((now, 2, i, photo))
                    else: queue += [(now + (arg >> 1), 4, i, b"not a real film" * 300), (now + (arg >> 1), 5, i, clip)]
            elif t == 20 and shot:
                k, i, at = struct.unpack("<BBI", d)
                if i == shot[0] and k == shot[2]:
                    if at >= len(shot[3]): print(f"{time.time() - t0:6.1f} kind {k} is over", flush=True); shot = None; break
                    shot[1] = time.time() + 1; more += pack(9, d + shot[3][at:at + 1024])
        if more: todo.append(bytes.fromhex(urllib.request.urlopen(urllib.request.Request(url + "/api/link/test", data=("hex=" + more.hex()).encode()), timeout=20).read().decode()))
    time.sleep(.1)
