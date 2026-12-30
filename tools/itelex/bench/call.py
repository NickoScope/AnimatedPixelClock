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
pics = []
def shot(ws):
    if len(sys.argv) < 2: return
    sys.path.insert(0, os.environ.get("TWIN_TOOLS", "."))
    from grab import frames, picture
    pics.append(picture(list(frames(port=ws, seconds=.5))[-1]))
PIN = os.environ.get("TWIN_PIN", "")
for p, n in ((A, 10201), (B, 10101)): c(p, {"op": "trust", "number": n, "pin": PIN})      # marks left by other trials
c(A, {"op": "set", "mediaHost": "127.0.0.1", "mediaPort": 47101}); c(B, {"op": "set", "mediaHost": "127.0.0.1", "mediaPort": 47102})
# 1. a call with a picture, answered by a click
r = c(A, {"op": "call", "to": 10201, "video": True}); ok(r.get("success"), "asked for a call: %s" % (r.get("said") or r.get("error")))
ok(until(lambda: st(B)["st"] == "incoming", 60), "the other panel rings: %s" % st(B)); shot(8796); shot(8795)
ok(c(B, path="/api/panel")["now"]["name"] == "NICKOTEL", "and its screen came by itself")
knob(B, "ok")
ok(until(lambda: st(A)["st"] == "talking" and st(B)["st"] == "talking", 30), "answered by the knob: both talk")
a, b = st(A), st(B); ok((a.get("theirPort"), b.get("theirPort")) == (47102, 47101) and a.get("session") == b.get("session"), "each knows where the other's Sense listens: %s and %s" % (a.get("theirPort"), b.get("theirPort")))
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
    pic = bytes(random.Random(1).randrange(256) for _ in range(2100)); (T / "pic").write_bytes(pic)
    def pass_(out, secs, sender, *more):
        rx = subprocess.Popen([str(exe), "recv", str(a["theirPort"]), str(T / out), str(secs)], stdout=subprocess.PIPE, text=True, env=env); time.sleep(.3)
        subprocess.run([str(exe), "send", more[0], a["theirHost"], str(a["theirPort"]), *more[1:]], capture_output=True, env=sender)
        return rx.communicate()[0].strip()
    said = pass_("out.wav", 5, env, str(T / "in.wav"), str(T / "pic"))
    ok(("heard 2" in said or "heard 19" in said) and "not opened 0" in said, "a sealed voice from the first Sense to the second: " + said)
    ok((T / "out.wav.pic").exists() and (T / "out.wav.pic").read_bytes() == pic, "and the picture, whole")
    said = pass_("no1.wav", 2, dict(env, NK_KEY="11" * 32), str(T / "short.wav")); ok("heard 0 " in said and "not opened 5" in said, "one with another key is not heard: " + said)
    said = pass_("no2.wav", 2, {k: v for k, v in env.items() if k != "NK_KEY"}, str(T / "short.wav")); ok("heard 0 " in said and "not opened 5" in said, "nor one that sends in the clear: " + said)
    said = pass_("no3.wav", 2, dict(env, NK_CALLER="0"), str(T / "short.wav")); ok("heard 0 " in said and "not opened 5" in said, "nor a side's own words sent back to it: " + said)
ok(st(A)["st"] == "talking" and st(B)["st"] == "talking", "the talk is still on after %s s" % st(A).get("secs"))
c(A, {"op": "hangup"}); ok(until(lambda: st(A)["st"] == "none" and st(B)["st"] == "none", 30), "rung off: %s / %s" % (st(A).get("note"), st(B).get("note")))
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
