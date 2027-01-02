"""A talk between two twins: invite, ring, answer by the knob, a voice and a picture between two stand-ins for the Sense
(tools/itelex/media_udp.cpp on this computer, at the addresses the panels have agreed), ringing off, a refusal.
    call.py [shots.png]      twins on 127.0.0.1:8181 and :8281, with papers; TWIN_TOOLS: where grab.py is, for the pictures"""
import json, math, os, pathlib, random, struct, subprocess, sys, tempfile, time, urllib.request as U, urllib.error, wave
R = pathlib.Path(__file__).resolve().parents[3]; A, B = 8181, 8281; bad = []
def c(p, b=None, path="/api/telex"):
    for _ in range(20):
        try: return json.loads(U.urlopen(U.Request("http://127.0.0.1:%d%s" % (p, path), json.dumps(b).encode() if b else None, {"Content-Type": "application/json"}), timeout=30).read().decode(errors="replace"), strict=False)
        except urllib.error.HTTPError as e: return dict(json.loads(e.read()), http=e.code)
        except OSError: time.sleep(3)
    return {}
def ok(x, w): print(("ok   " if x else "FAIL ") + w, flush=True); x or bad.append(w)
def until(f, s):
    t = time.time()
    while time.time() - t < s:
        r = f()
        if r: return r
        time.sleep(1)
def st(p): return c(p)["talk"]
def knob(p, what): U.urlopen("http://127.0.0.1:%d/api/ir/do?fn=%s" % (p, what), timeout=10).read()
# A Sense that is not there, on the first twin's wire (/api/link/test of a test build): it says it has a microphone and can
# talk, and keeps what the panel tells it of a talk (lnk::TALK_SET): where the voice goes, and the key.
import threading
sys.path.insert(0, str(R / "tools/link"))
class Sense(threading.Thread):
    def __init__(self, port):
        super().__init__(daemon=True); self.port, self.sets, self.on = port, [], True; self.start()
    def run(self):
        def crc(b, c=0xFFFF):
            for x in b:
                c ^= x << 8
                for _ in range(8): c = ((c << 1) ^ 0x1021) & 0xFFFF if c & 0x8000 else (c << 1) & 0xFFFF
            return c
        def pack(t, d): h = bytes([t, 0]) + struct.pack("<H", len(d)) + d; return b"\xA7\x5C" + h + struct.pack("<H", crc(h))
        def part(i, name, note=""): return pack(6, struct.pack("<BB12s40s", i, 1, name.encode(), note.encode()))
        build = (R / "xiao/dist/xiao.img").read_bytes()[48:56]; t0 = time.time(); said = 0
        while self.on:
            out = b""
            if time.time() - said > 1:
                said = time.time()
                out = pack(1, struct.pack("<BHIHH", 1, 0x04 | 0x10 | 0x400, int(said - t0) + 5, 1000, 0) + b"fake".ljust(16, b"\0") + build) + part(1, "sound", "off") + part(2, "call", "off")
            try: b = bytes.fromhex(U.urlopen(U.Request("http://127.0.0.1:%d/api/link/test" % self.port, data=("hex=" + out.hex()).encode()), timeout=20).read().decode())
            except (OSError, ValueError): time.sleep(1); continue
            while (i := b.find(b"\xA7\x5C")) >= 0 and len(b) >= i + 8:
                n = struct.unpack("<H", b[i + 4:i + 6])[0]
                if b[i + 2] == 32 and n == 40:
                    on, flags, ip, port, key = struct.unpack("<BB4sH32s", b[i + 6:i + 46])
                    self.sets.append(dict(on=on, flags=flags, host=".".join(map(str, ip)), port=port, key=key.hex()))
                b = b[i + 8 + n:]
            time.sleep(.25)
    def last(self): return self.sets[-1] if self.sets else {}
pics = []
def shot(ws):
    if len(sys.argv) < 2: return
    sys.path.insert(0, os.environ.get("TWIN_TOOLS", "."))
    from grab import frames, picture
    pics.append(picture(list(frames(port=ws, seconds=.5))[-1]))
PIN = os.environ.get("TWIN_PIN", "")
for p, n in ((A, 10201), (B, 10101)): c(p, {"op": "trust", "number": n, "pin": PIN})      # marks left by other trials
# a twin sits behind its engine: what is sent to this computer's 4231 / 4232 comes to the panel's own port of a talk (tw.sh)
c(A, {"op": "set", "mediaHost": "127.0.0.1", "mediaPort": 4231}); c(B, {"op": "set", "mediaHost": "127.0.0.1", "mediaPort": 4232})
# 1. a call with a picture, answered by a click
sense = Sense(A); time.sleep(6)
r = c(A, {"op": "call", "to": 10201, "video": True}); ok(r.get("success"), "asked for a call: %s" % (r.get("said") or r.get("error")))
ok(until(lambda: st(B)["st"] == "incoming", 60), "the other panel rings: %s" % st(B)); shot(8796); shot(8795)
ok(c(B, path="/api/panel")["now"]["name"] == "NICKOTEL", "and its screen came by itself")
knob(B, "ok")
ok(until(lambda: st(A)["st"] == "talking" and st(B)["st"] == "talking", 30), "answered by the knob: both talk")
a, b = st(A), st(B); ok((a.get("theirPort"), b.get("theirPort")) == (4232, 4231) and a.get("session") == b.get("session"), "each knows where the other's Sense listens: %s and %s" % (a.get("theirPort"), b.get("theirPort")))
shot(8795); shot(8796)
with tempfile.TemporaryDirectory() as t:           # the two Senses that are not there
    T = pathlib.Path(t); exe = T / "m"
    ssl = pathlib.Path("/opt/homebrew/opt/openssl@3")
    subprocess.run(["c++", "-std=gnu++11", "-O1", "-DNK_SEAL", "-I%s" % (R / "src/link"), "-I%s" % (R / "tools/itelex"), "-I%s" % (ssl / "include"), str(R / "tools/itelex/media_udp.cpp"), "-L%s" % (ssl / "lib"), "-lcrypto", "-o", str(exe)], check=True)
    ok(a.get("sealed") and b.get("sealed") and a.get("testKey") and a.get("testKey") == b.get("testKey"), "both panels reckoned one key for this talk, each by itself")
    env = dict(os.environ, NK_KEY=a.get("testKey") or "", NK_CALLER="1")
    def wav(name, secs):
        pcm = [int(9000 * (0.5 + 0.5 * math.sin(2 * math.pi * 3.1 * i / 16000)) * math.sin(2 * math.pi * 300 * i / 16000)) for i in range(16000 * secs)]
        with wave.open(str(T / name), "wb") as w: w.setnchannels(1); w.setsampwidth(2); w.setframerate(16000); w.writeframes(struct.pack("<%dh" % len(pcm), *pcm))
    wav("in.wav", 4); wav("short.wav", 1)
    face = None
    try:                                             # a picture one can know again: stripes of colour, 128 x 64, as a Sense's camera would send
        from PIL import Image, ImageDraw
        import io
        face = Image.new("RGB", (128, 64)); d = ImageDraw.Draw(face)
        for i, col in enumerate([(230, 40, 40), (240, 200, 30), (40, 200, 70), (40, 90, 230)]): d.rectangle([i * 32, 0, i * 32 + 31, 63], fill=col)
        d.ellipse([44, 8, 84, 48], fill=(250, 250, 250)); bio = io.BytesIO(); face.save(bio, "JPEG", quality=70); pic = bio.getvalue()
    except ImportError: pic = bytes(random.Random(1).randrange(256) for _ in range(2100))
    (T / "pic").write_bytes(pic)
    def send(env_, *more):                           # the Sense of the one who called, to the called panel itself
        q = subprocess.Popen([str(exe), "send", more[0], a["theirHost"], str(a["theirPort"]), *more[1:]], stdout=subprocess.DEVNULL, env=env_)
        while q.poll() is None: spoke.append('"speech":true' in json.dumps(c(B, path="/api/sound"), separators=(",", ":"))); time.sleep(.4)
        time.sleep(1.5)
        t = st(B); return t.get("voiceIn", 0), t.get("pictures", 0), t.get("notOpened", 0)
    ear = subprocess.Popen([sys.executable, str(R / "tools/itelex/bench/hear.py"), str(T / "heard.wav"), "40"], stdout=subprocess.PIPE, text=True)      # what the twin hears, kept
    time.sleep(.5)
    spoke = []
    h, p, n = send(env, str(T / "in.wav"), str(T / "pic"))
    ok(any(spoke), "and it goes out by the path of the panel's speech: sounding at %d of %d looks (a twin has no loudspeaker to hear it by)" % (sum(spoke), len(spoke)))
    ok(h >= 196 and n == 0, "the called panel itself opened a sealed voice: %d packets of 200, %d not opened" % (h, n))
    print("     in time for their turn %s, played %s (a twin's clock runs behind the world's and its queue of 16 runs over: no measure of the sound)" % (st(B).get("voice"), st(B).get("heard")))
    ok(p >= 36, "and the pictures, whole: %d of 40" % p)
    said = ear.communicate()[0].strip()
    with wave.open(str(T / "in.wav")) as w: src = struct.unpack("<%dh" % w.getnframes(), w.readframes(w.getnframes()))
    try:
        with wave.open(str(T / "heard.wav")) as w: hrd = struct.unpack("<%dh" % w.getnframes(), w.readframes(w.getnframes()))
    except (OSError, EOFError): hrd = ()
    k = min(len(src), len(hrd)); noise = sum((x - y) ** 2 for x, y in zip(src[:k], hrd[:k])) or 1; snr = 10 * math.log10(sum(x * x for x in src[:k]) / noise) if k else -99
    ok(k >= 16000 * 3.8 and snr > 20, "the voice the twin heard is kept as sound on this computer and is the voice that was sent: %s; %.0f dB" % (said, snr))
    if face and len(sys.argv) > 1:                   # and on its screen
        time.sleep(2); shot(8796); got = pics[-1].convert("RGB").resize((128, 64)).crop((0, 0, 128, 56)); want = face.crop((0, 0, 128, 56))
        diff = sum(abs(x - y) for pa, pb in zip(got.getdata(), want.getdata()) for x, y in zip(pa, pb)) / (128 * 56 * 3)
        ok(diff < 45, "the called panel shows the picture that was sent: its screen differs from it by %.0f of 255 a point" % diff)
    spoke = []
    h2, p2, n2 = send(dict(env, NK_KEY="11" * 32), str(T / "short.wav")); ok(h2 == h and n2 == 50, "one with another key is not heard: %d more frames, %d not opened" % (h2 - h, n2))
    h3, p3, n3 = send({k: v for k, v in env.items() if k != "NK_KEY"}, str(T / "short.wav")); ok(h3 == h and n3 == 100, "nor one that sends in the clear: %d more, %d not opened" % (h3 - h, n3))
    h4, p4, n4 = send(dict(env, NK_CALLER="0"), str(T / "short.wav")); quiet = not any(spoke[2:]); ok(h4 == h and n4 == 150, "nor the panel's own side's words sent back to it: %d more, %d not opened" % (h4 - h, n4))
    # words said once and sent twice: the very same packets again, as one who listened on the way would send them
    again = dict(env, NK_SESSION="777"); v0 = st(B).get("voiceIn", 0)
    send(again, str(T / "short.wav")); v1, s1 = st(B).get("voiceIn", 0), st(B).get("stale", 0)
    time.sleep(1); send(again, str(T / "short.wav")); v2, s2 = st(B).get("voiceIn", 0), st(B).get("stale", 0)
    ok(v1 - v0 == 50 and v2 == v1 and s2 - s1 == 50, "the same packets sent a second time are not played again: %d taken the first time, %d the second, %d dropped as old" % (v1 - v0, v2 - v1, s2 - s1))
    # the whole way: the panel that called tells its Sense where to and the key; a Sense sends; the called panel hears
    was = st(B).get("voiceIn", 0); nSets = len(sense.sets); t = sense.last()
    ok(t.get("on") == 1 and t.get("flags") == 1 | 4 and (t.get("host"), t.get("port")) == (a["theirHost"], a["theirPort"]), "the panel tells its Sense of the talk, microphone shut: %s" % {k: v for k, v in t.items() if k != "key"})
    ok(t.get("key") == a.get("testKey"), "with the key of this talk")
    knob(A, "ok"); t = until(lambda: sense.last().get("flags") == 1 | 2 | 4 and sense.last(), 15) or {}
    ok(t and st(A)["mic"], "a click opens the microphone, and the Sense is told at once: flags %s" % t.get("flags"))
    subprocess.run([str(exe), "send", str(T / "short.wav"), t.get("host", ""), str(t.get("port", 0))], capture_output=True, env=dict(os.environ, NK_KEY=t.get("key", ""), NK_CALLER=str(t.get("flags", 0) & 1))); time.sleep(1.5)
    ok(st(B).get("voiceIn", 0) - was >= 48, "what a Sense sends by the panel's word alone, the called panel opens: %d packets of 50" % (st(B).get("voiceIn", 0) - was))
    knob(A, "ok"); ok(until(lambda: sense.last().get("flags") == 1 | 4, 15), "a click shuts it again")
    # Counted by the chip's own clock: a twin on a busy computer runs at half the speed of the world's. Said every 2 s; a Sense waits 7.
    up = lambda: c(A, path="/api/info")["uptime"]
    n0, u0 = len(sense.sets), up(); until(lambda: up() - u0 >= 8, 60); n1, u1 = len(sense.sets), up()
    ok(u1 - u0 >= 8 and n1 - n0 >= (u1 - u0) // 3, "and the panel goes on saying so, for a Sense stops without it: %d times in %d s of its own" % (n1 - n0, u1 - u0))
ok(st(A)["st"] == "talking" and st(B)["st"] == "talking", "the talk is still on after %s s" % st(A).get("secs"))
c(A, {"op": "hangup"}); ok(until(lambda: st(A)["st"] == "none" and st(B)["st"] == "none", 30), "rung off: %s / %s" % (st(A).get("note"), st(B).get("note")))
ok(until(lambda: sense.last().get("on") == 0 and not int(sense.last().get("key", "1"), 16), 15), "at the end the Sense is told to stop, and the key is gone from the wire")
time.sleep(8)
# 2. a call refused by a turn of the knob
c(B, {"op": "call", "to": 10101}); ok(until(lambda: st(A)["st"] == "incoming", 60), "the other way: the first panel rings")
time.sleep(3); turns = 0
while st(A)["st"] == "incoming" and turns < 4: knob(A, "cw"); turns += 1; time.sleep(5)
ok(turns == 1, "one turn of the knob was enough to refuse (it took %d)" % turns)
ok(until(lambda: st(B)["st"] == "none" and st(B).get("note"), 30) == "ОТКАЗ" and st(A).get("note") == "ОТКАЗ", "refused by a turn: %s there, %s here, and no missed call kept" % (st(B).get("note"), st(A).get("note")))
time.sleep(8)
# 3. another talk has another key
key1 = a.get("testKey"); c(A, {"op": "call", "to": 10201}); until(lambda: st(B)["st"] == "incoming", 60); c(B, {"op": "answer", "yes": True})
ok(until(lambda: st(A)["st"] == "talking" and st(B)["st"] == "talking", 30), "a third call, answered from the page")
k2 = st(A).get("testKey"); ok(k2 and k2 == st(B).get("testKey") and k2 != key1, "its key is another one")
c(B, {"op": "hangup"}); until(lambda: st(A)["st"] == "none", 30)
if pics:
    from PIL import Image
    w = Image.new("RGB", (394 * 2 - 10, 200 * ((len(pics) + 1) // 2)), (40, 40, 48))
    for i, m in enumerate(pics): w.paste(m.resize((384, 192), 0), ((i % 2) * 394, (i // 2) * 200))
    w.save(sys.argv[1])
print("call:", "failed" if bad else "all well"); sys.exit(bool(bad))
