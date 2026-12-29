#!/usr/bin/env python3
"""A XIAO Sense that is not there, for the panel's test build on a twin (AGENT_TEST_HOST).

    python3 tools/link/fake_sense.py http://127.0.0.1:8081 PHOTO.jpg [seconds]

With FAKE_OLD=1 it says it has another build, takes the update as the real one does, asks some pieces twice and checks
the SHA-256. FAKE_FACES="1,2" are the people in every photo, by number.

It says HELLO with the build that is inside the panel's firmware, so that no update begins, names its parts, and
answers the orders for a photo with PHOTO.jpg, and for a film with a few bytes and a clip of its small copies
(SMALL.jpg beside it, 128 x 64, if there is one). A recording (rec) is the file FAKE_WAV, 16 kHz mono, given back after its own length.
No camera and no microphone are behind it. With FAKE_RADIO=1 it holds a station as xiao/src/radio.cpp does; FAKE_RADIO=0.02
loses that part of the pieces on the way. FAKE_MOTION=30: at 30 s the camera sees five seconds of movement. FAKE_RADAR=1: a radar, twenty seconds with somebody and twenty without. FAKE_AIR=FILE: the pipe takes so many KB/s up as the file says. With FAKE_PIPE=1 it carries a connection as xiao/src/pipe.cpp does; a part of 1 loses frames too."""
import hashlib, os, pathlib, random, socket, struct, sys, threading, time, urllib.request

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
build = (pathlib.Path(__file__).resolve().parents[2] / "xiao/dist/xiao.img").read_bytes()[48:56]
small = pathlib.Path(sys.argv[2]).with_name("small.jpg")
clip = b""
if small.exists():
    j = small.read_bytes()
    clip = b"SCL1" + struct.pack("<HH", 4, 0) + b"".join(struct.pack("<II", len(j), k * 250) for k in range(4)) + j * 4
queue, done = [], set()
born = time.time()
lose, air = os.environ.get("FAKE_RADIO"), None
class Station:                                   # the address is called, the titles are taken out, the bytes are kept
    def __init__(self, i, url, to=None):
        self.to = to
        self.id, self.url, self.b, self.on, self.state, self.codec, self.said, self.text = i, url, bytearray(), True, 0, 0, 0, ["", "", "", ""]
        threading.Thread(target=self.run, daemon=True).start()
    def run(self):
        if self.to:                              # a fetch: the request as it is, the head, the bytes to their end
            try:
                c = socket.create_connection(self.to, 8); c.sendall(self.url); f = c.makefile("rb"); h = b""
                while not h.endswith(b"\r\n\r\n"): h += f.read(1)
                self.text[3], self.state, self.said = h.decode(), 1, 0
                while self.on and (d := f.read1(4096)): self.b += d
            except OSError as e: self.text[0] = str(e)
            self.state, self.said = 2, 0; return
        try: r = urllib.request.urlopen(urllib.request.Request(self.url, headers={"Icy-MetaData": "1"}), timeout=8)
        except OSError as e: self.text[0], self.state, self.said = f"станция ответила {getattr(e, 'code', '?')}", 2, 0; return
        self.codec, every = {"audio/mpeg": 2, "audio/aac": 1, "audio/aacp": 1}.get(r.headers["Content-Type"], 0), int(r.headers.get("icy-metaint") or 0)
        self.text[1], self.state, self.said, left = r.headers.get("icy-name") or "", 1, 0, every
        while self.on and (d := r.read(min(1024, left) if every else 1024)):
            self.b += d; left -= len(d)
            if every and not left:
                left = every
                if (n := r.read(1)[0] * 16): self.text[2], self.said = r.read(n).split(b"StreamTitle='")[1].split(b"';")[0].decode(), 0
    def say(self, k): return pack(11, struct.pack("<BBBBHII", self.id, self.state, self.codec, k, 128, 0, len(self.b)) + self.text[k].encode()[:900 if k == 3 else 170])
pipes, pipe = os.environ.get("FAKE_PIPE"), None
class Pipe:                                      # one connection, both ways
    def __init__(self, i, host, port):
        self.id, self.state, self.why, self.got, self.took, self.on, self.said, self.c = i, 0, "", bytearray(), 0, True, 0, None; self.born = time.time()
        threading.Thread(target=self.run, args=(host, port), daemon=True).start()
    def run(self, host, port):
        try: self.c = socket.create_connection((host, port), 8); self.c.settimeout(None)
        except OSError as e: self.why, self.state = str(e), 2; return
        self.state = 1
        try:
            while self.on and (d := self.c.recv(4096)): self.got += d
        except OSError: pass
        self.state = 2
    def drop(self): self.on = False; self.c and self.c.close()
    def say(self): return pack(14, struct.pack("<BBII", self.id, self.state, self.took, len(self.got)) + self.why.encode()[:120])
def air_took(p):                               # FAKE_AIR=FILE: so many KB/s go up by this air, read anew each time; 0: nothing
    f = os.environ.get("FAKE_AIR")
    if not f: return False
    return p.took > float(pathlib.Path(f).read_text()) * 1024 * (time.time() - p.born)
def gone(): return random.random() < (float(pipes) if float(pipes) < 1 else 0)
old, fw = os.environ.get("FAKE_OLD"), None
if old: build = b"another!"
def faces():
    people = [int(x) for x in os.environ.get("FAKE_FACES", "").split(",") if x]
    out = b"FAC1" + struct.pack("<BBH", len(people), 0, 512)
    for k, who in enumerate(people):
        g = random.Random(who); base = [g.randint(-127, 127) for _ in range(512)]
        out += struct.pack("<4hBB", 100 + 300 * k, 200, 350 + 300 * k, 600, 97, 0) + struct.pack("<512b", *(max(-127, min(127, v + random.randint(-40, 40))) for v in base))
    return out
light = code = had = b""
envs = music = loud = 0; heard = time.time()
seen = bytearray()                              # what went to servers: FAKE_SEEN keeps it, to look for a key in it
t0, said, told, shot, orders = time.time(), 0, 0, None, []
while time.time() - t0 < secs:
    out, now = b"", time.time()
    if now - said > 1: said = now; out += pack(1, struct.pack("<BHIHH", 1, 0x17 | (0x140 if lose else 0) | (0x200 if pipes else 0), int(now - t0) + 5, 1000, 0) + b"fake".ljust(16, b"\0") + build)
    if now - told > 2:
        told = now
        out += part(1, "camera", "OV3660") + part(2, "i2c", "77 bme688") + part(3, "knob") + part(4, "sense", "slowest: knob, 0 ms") + part(5, "sound", "listening") + part(6, "leds", "off")
        if os.environ.get("FAKE_RADAR"):
            on = (now - born) % 40 < 20              # twenty seconds somebody, twenty nobody
            out += part(7, "radar", "LD2410") + values(7, ("here", on, ""), ("moves", on and (now - born) % 40 < 8, ""), ("dist", 2.3 * on, "m"), ("moveE", 4, "%"), ("stillE", 62 * on, "%"))
        if os.environ.get("FAKE_MOTION"): out += values(1, ("motion", 12.0 if int(os.environ["FAKE_MOTION"]) <= time.time() - born < int(os.environ["FAKE_MOTION"]) + 5 else 0.5, "%"))
        out += values(2, ("temp", 23.4, "C"), ("hum", 41, "%"), ("press", 1025, "hPa"), ("gas", 50, "kOhm"), ("air", 88, "%")) + values(5, ("level", -52.5, "dB"), ("bpm", 0, "")) + values(4, ("chip", 44, "C"))
    if air and air.on and now - air.said > (.3 if air.to else 1): air.said = now; out += air.say(3) + air.say(0) if air.to else air.say(0) + air.say(1) + air.say(2)
    if pipe and pipe.on and now - pipe.said > .05: pipe.said = now; out += pipe.say()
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
                if w == "rec" and i not in done and os.environ.get("FAKE_WAV"):
                    done.add(i); wav = pathlib.Path(os.environ["FAKE_WAV"]).read_bytes(); queue.append((now + len(wav) / 32000 + 1.2, 3, i, wav))
                if w in ("photo", "film") and i not in done:
                    done.add(i)
                    if w == "photo": queue += [(now, 2, i, photo), (now + 1, 6, i, faces())]
                    else: queue += [(now + (arg >> 1), 4, i, b"not a real film" * 300), (now + (arg >> 1), 5, i, clip)]
            elif t == 17 and old and not fw:
                size, sha = struct.unpack("<I32s", d); fw = {"size": size, "sha": sha, "b": b"", "t": time.time()}; print(f"{now - t0:6.1f} offered {size} B", flush=True); more += pack(4, struct.pack("<I", 0))
            elif t == 18 and fw:
                at = struct.unpack("<I", d[:4])[0]
                if at == len(fw["b"]) - len(d) + 4 and at: assert fw["b"][at:] == d[4:], "a piece asked twice differs"
                elif at == len(fw["b"]): fw["b"] += d[4:]
                fw["ms"] = time.time()
                if len(fw["b"]) >= fw["size"]:
                    ok = hashlib.sha256(fw["b"]).digest() == fw["sha"]; print(f"{time.time() - t0:6.1f} the update is whole: {len(fw['b'])} B, SHA-256 {'right' if ok else 'WRONG'}", flush=True)
                    more += pack(5, struct.pack("<B40s", ok, b"")); build, old, fw = (pathlib.Path(__file__).resolve().parents[2] / "xiao/dist/xiao.img").read_bytes()[48:56], None, None
                else: more += pack(4, struct.pack("<I", len(fw["b"]) if random.random() > .02 or len(fw["b"]) < 1024 else len(fw["b"]) - 1024))
            elif t == 23:
                envs += 1
                if os.environ.get("FAKE_ENV"): pathlib.Path(os.environ["FAKE_ENV"]).write_bytes(d)
                (envs < 3 or envs % 12 == 0) and print(f"{now - t0:6.1f} around: air {d[0]}, temp {d[1]}, minute {d[2] | d[3] << 8}, picture {d[4]} columns {d[5:11].hex()}", flush=True)
            elif t == 22:
                if d[2] == 0: code = b""
                code += d[4:]
                if d[2] + 1 == d[3] and code != had: had = code; print(f"{now - t0:6.1f} the strip's program: {code.decode()!r}", flush=True)
            elif t == 31:                                          # what the panel plays, for the strip
                music += 1; loud = max(loud, *d)
                if now - heard > 3: print(f"{now - t0:6.1f} music for the strip: {music} frames, the loudest band {loud}", flush=True); heard, music, loud = now, 0, 0
            elif t == 21: light != d and print(f"{now - t0:6.1f} the strip: {struct.unpack('<11B', d)}", flush=True); light = d
            elif t == 24 and lose:
                i, on = d[0], d[1]
                if not on: air and setattr(air, "on", False)
                elif not air or air.id != i or not air.on:
                    air and setattr(air, "on", False); air = Station(i, d[8:], (".".join(map(str, d[2:6])), d[6] | d[7] << 8)) if on == 2 else Station(i, d[2:].decode()); print(f"{now - t0:6.1f} station {i}: {air.url}", flush=True); more += air.say(0)
            elif t == 28 and pipes:
                i, on, port = struct.unpack("<BBH", d[:4])
                if not on: pipe and pipe.id == i and pipe.drop()
                elif not pipe or pipe.id != i or not pipe.on: pipe and pipe.drop(); pipe = Pipe(i, d[4:].decode(), port); print(f"{now - t0:6.1f} pipe {i} to {d[4:].decode()}:{port}", flush=True)
            elif t == 29 and pipe and d[0] == pipe.id and pipe.c and not gone():
                at = struct.unpack("<I", d[1:5])[0]
                if at == pipe.took and not air_took(pipe): pipe.took += len(d) - 5; seen += d[5:]; pipe.c.sendall(d[5:])
                more += pipe.say()
            elif t == 30 and pipe and d[0] == pipe.id and not gone():
                at = struct.unpack("<I", d[1:5])[0]
                if at < len(pipe.got): more += pack(15, d + bytes(pipe.got[at:at + 1024]))
            elif t == 26 and lose: print(f"{now - t0:6.1f} the home's Wi-Fi: a name of {len(d[:33].split(bytes(1))[0])} letters", flush=True)
            elif t == 25 and air and d[0] == air.id:
                at = struct.unpack("<I", d[1:5])[0]
                if at <= len(air.b) and random.random() >= (float(lose) if float(lose) < 1 else 0): more += pack(12, d + bytes(air.b[at:at + 1024]))
            elif t == 20 and shot:
                k, i, at = struct.unpack("<BBI", d)
                if i == shot[0] and k == shot[2]:
                    if at >= len(shot[3]): print(f"{time.time() - t0:6.1f} kind {k} is over", flush=True); shot = None; break
                    shot[1] = time.time() + 1; more += pack(9, d + shot[3][at:at + 1024])
        if more: todo.append(bytes.fromhex(urllib.request.urlopen(urllib.request.Request(url + "/api/link/test", data=("hex=" + more.hex()).encode()), timeout=20).read().decode()))
    if os.environ.get("FAKE_SEEN"): pathlib.Path(os.environ["FAKE_SEEN"]).write_bytes(seen)
    time.sleep(.01 if air and air.on or pipe and pipe.on else .1)
