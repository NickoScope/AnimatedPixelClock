#!/usr/bin/env python3
"""The loudspeaker on a twin with the test build (-agent-fake), over HTTP, as a person would use it.

    twin_test.py http://127.0.0.1:8081 http://COMPUTER:8790 [PIN]

The second address is a test station (see tools/sound/README.md): /mp3 /aac /aac128 /flac /pls, /tts, /inference.
With a PIN the agent is asked too: fake_claude.py must run where the build expects it, fake_sense.py for the voice."""
import json, sys, time, urllib.error, urllib.request
P, U, PIN = sys.argv[1], sys.argv[2], sys.argv[3] if len(sys.argv) > 3 else None
bad, checks = [], 0
def http(path, body=None):
    for k in range(6):
        try:
            r = urllib.request.Request(P + path, data=None if body is None else json.dumps(body).encode(), headers={"Content-Type": "application/json"})
            return json.loads(urllib.request.urlopen(r, timeout=25).read())
        except urllib.error.HTTPError as e: return json.loads(e.read() or b"{}")
        except (OSError, ValueError): time.sleep(3)
    raise SystemExit("the twin does not answer")
def do(op, **k): return http("/api/sound", dict(op=op, **k))
def state(): return http("/api/sound")["state"]
def ok(c, what, more=""):
    global checks
    checks += 1
    if not c: bad.append(what)
    print(("ok    " if c else "WRONG ") + what + (f"   {more}" if more and not c else ""), flush=True)
def until(f, t=12):
    end = time.time() + t
    while True:
        s = state()
        if f(s): return s
        if time.time() > end: return None
        time.sleep(.4)
def info(): return http("/api/info")
up0 = info()["uptime"]; do("stop"); do("volume", value=40)
part = set(sys.argv[4].split(",")) if len(sys.argv) > 4 else {"streams", "low", "card", "synth", "speech", "agent", "voice"}
if "streams" in part:
    for p, c in (("mp3", "MP3"), ("aac128", "AAC"), ("aac", "AAC+"), ("flac", "FLAC"), ("pls", "MP3")):
        do("url", url=f"{U}/{p}"); s = until(lambda s: s["kind"] == "radio" and not s["wait"] and s.get("codec") == c and s["at"] >= 2 and s["title"])
        ok(s and s["title"].startswith("Песня"), f"station {p}: {c}, its title in Russian", state())
    do("url", url=f"{U}/nothing"); s = until(lambda s: s.get("why")); ok(s and "404" in s["why"], "a station that is not there says why", state())
    ok(not do("url", url="ftp://x/y")["success"], "an address that is no address is refused")
    do("url", url=f"{U}/mp3?hang=4", name="Обрыв"); until(lambda s: s["at"] >= 3); s = until(lambda s: s["at"] >= 12, 25); ok(s, "a station that hangs up is called again", state()); do("stop")
if "low" in part:            # the test build only: the panel's RAM is said to be out
    do("url", url=f"{U}/mp3"); until(lambda s: s["at"] >= 4 and s["buffer"] > 40000, 20); g = state()["gave"]; do("low", value=60000); ok(until(lambda s: s["gave"] > g, 6), "short of memory, the station lets its connection go", state()); do("low", value=5000)
    a = state()["at"]; ok(until(lambda s: s["at"] >= a + 6 and s["buffer"] > 20000, 25), "and is called again", state()); print(f"      gaps heard: {state()['gaps']}"); do("stop")
if "tight" in part:          # as little room for Wi-Fi as the real panel has: 19 KB with nothing sounding (2026-12-27: a station took it off the air)
    do("stop"); until(lambda s: not s["on"], 12); time.sleep(1); do("hoard", value=19000); i = info(); print(f"      before: dmaFree {i['dmaFree']}, of {i['freeInternalHeap']}")
    do("url", url=f"{U}/mp3"); ok(until(lambda s: s["at"] >= 3, 20), "a station plays in the panel's room", state()); room = []
    for _ in range(12): room.append(info()["dmaFree"]); time.sleep(1.5)
    i = info(); s = state(); ok(min(room) > 5000, "5 KB stay for Wi-Fi", room); ok(s["at"] >= 12 and s["gaps"] <= 1, "and it plays on", s)
    print(f"      playing: dmaFree {min(room)}..{max(room)}, least ever {i['dmaMin']}, given back {s['gave']}, failed allocations {i['allocFails']}, stacks {s['stackAudio']} {s['stackNet']}")
    do("stop"); until(lambda s: not s["on"], 12); s = state(); ok(s["stackAudio"] > 700 and s["stackNet"] > 700, "both stacks have room", s)
    for _ in range(6): do("signal", name="ding"); time.sleep(.3); do("url", url=f"{U}/mp3"); time.sleep(.5); do("stop")
    ok(until(lambda s: not s["on"], 40), "started and stopped in a hurry, all goes to rest", state()); do("hoard", value=0)
if "tls" in part:            # a handshake elsewhere, in the panel's room: the station hangs up first and nobody hears it
    import ssl, socket, threading, subprocess, tempfile, os
    c = tempfile.mkdtemp(); subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "2", "-subj", "/CN=test", "-keyout", c + "/k", "-out", c + "/c"], check=True, capture_output=True)
    x = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); x.load_cert_chain(c + "/c", c + "/k"); L = socket.create_server(("", 8443))
    def serve():
        while True:
            try: x.wrap_socket(L.accept()[0], server_side=True).close()
            except OSError: pass
    threading.Thread(target=serve, daemon=True).start(); host = U.split("/")[2].split(":")[0]
    do("stop"); until(lambda s: not s["on"], 12); do("hoard", value=19000); do("url", url=f"{U}/mp3"); until(lambda s: s["at"] >= 3 and s["buffer"] > 30000, 25); a = state(); f0 = info()["allocFails"]
    r = [do("tls", host=host, port=8443) for _ in range(1)]; ok(all(x["success"] for x in r), "a handshake beside the radio", r); b = state(); ok(b["gave"] > a["gave"], "the station made room", b)
    s = until(lambda s: s["at"] >= a["at"] + 12, 25); i = info(); ok(s and s["gaps"] == a["gaps"] and s["buffer"] > 15000, "it came back unheard", state()); ok(i["allocFails"] == f0, "no buffer refused", i["allocFails"]); print(f"      least DMA memory {i['dmaMin']}")
    do("stop"); do("hoard", value=0)
if "card" in part:
    ok(not do("record", on=True)["success"], "nothing sounds, nothing is recorded")
    do("url", url=f"{U}/mp3", name="Радио Тест"); until(lambda s: s["at"] >= 2); do("record", on=True); ok(until(lambda s: s["rec"], 5), "radio is written down as it comes"); time.sleep(6); do("record", on=False)
    ok(do("record", on=True, mix=True)["state"]["rec"], "the mix into a WAV"); time.sleep(5); do("record", on=False); time.sleep(1); do("stop")
    time.sleep(2); s = state(); ok(s["stackNet"] > 1000, "the task that writes radio down has stack to spare", s["stackNet"])
    f = do("dir", path="/records")["files"]; ok(any(x["name"].endswith("Радио_Тест.mp3") and x["bytes"] > 60000 for x in f) and any(x["name"].endswith(".wav") and x["bytes"] > 700000 for x in f), "both on the card", f)
    # the twin's card is a folder of its emulated flash, too slow for a WAV: they go, the MP3s are played
    if PIN:
        for x in f:
            if x["name"].endswith(".wav"): http("/api/sd", {"pin": PIN, "op": "delete", "path": "/records/" + x["name"]})
    do("folder", path="/records"); s = until(lambda s: s["kind"] == "file" and s["at"] >= 1); n = s and s["tracks"]; ok(s and s["track"] == 1, f"the folder plays, {n} files", state())
    do("skip", by=1); s = until(lambda s: s.get("track") == 2 and not s["wait"]); ok(s, "the next one", state()); do("skip", by=-1); s = until(lambda s: s.get("track") == 1 and not s["wait"]); ok(s, "and back", state())
    names = set(); end = time.time() + 45
    while time.time() < end and len(names) < 3 and state()["kind"]: names.add((state().get("track"), state().get("name"))); time.sleep(.5)
    ok(len(names) >= 2, "one after another by themselves", names); g = state()["gaps"]; ok(g <= len(names), "gaps no more than files", g); print(f"      gaps: {g}. The twin's card opens a file in 3-4 s, longer than these clips leave; a real card has to show none")
    for p in ("/journal", "/music/../journal", "/agent"): ok(not do("folder", path=p)["success"], f"{p} is not music")
if "synth" in part:
    do("notes", text="t132 #1 @12 o5 l8 c e g >c4 <b g4 a f d <b >c2 #10 l8 [{kh} h {sh} h]12"); ok(until(lambda s: s["kind"] == "song" and s["at"] >= 1), "notes play")
    ok("line 1" in do("notes", text="t120 c d x").get("error", ""), "a wrong note is named by its line")
    do("signal", name="alarm"); ok(until(lambda s: s["signal"] and s["kind"] == "song", 4), "a signal over the song"); ok(until(lambda s: s["kind"] == "song" and not s["signal"], 12), "and the song goes on"); do("stop")
    ok(do("save", name="proba", text="t120 @12 o5 c e g")["success"] and not do("save", name="../x", text="c")["success"], "a melody is kept, under a decent name only")
if "speech" in part:
    do("set", sayUrl=f"{U}/tts", sayVoice="test", hearUrl=f"{U}/inference"); do("url", url=f"{U}/mp3"); until(lambda s: s["at"] >= 2); do("say", text="Привет!"); ok(until(lambda s: s["speech"], 10), "speech over the radio"); ok(until(lambda s: not s["speech"] and s["kind"] == "radio", 15), "and the radio is back")
    do("pause", on=True); a = until(lambda s: s["paused"]); time.sleep(2); ok(a and state()["at"] - a["at"] <= 1, "a pause stands still"); do("pause", on=False); do("stop")
def ask(q):
    r = http("/api/agent", {"pin": PIN, "ask": q, "screen": True, "session": 5}); i = r.get("id")
    for _ in range(90):
        s = http("/api/agent", {"pin": PIN, "state": i})
        if s.get("done"): return s.get("text", "")
        time.sleep(1)
    return "(no answer)"
if PIN and "agent" in part:
    do("set", speak=False); t = ask("sound library"); ok("на карте" in t, "the agent looks into the library", t)
    t = ask("compose"); ok("партии в долях: #1 8" in t and "unknown command" in t and "evening_sea" in t and "@34" in t, "the agent reads its skill, composes, saves, reads back", t)
    t = ask("sound play evening_sea"); ok("играет" in t, "and plays its own piece from the card", t); t = ask("sound volume 33"); ok("33" in t and state()["volume"] == 33, "turns the volume", t); ask("sound stop"); ok(not state()["kind"], "and stops")
    t = ask("around"); ok("звук" in t, "a question carries what sounds", t); do("set", speak=True); t = ask("plain"); ok(until(lambda s: s["speech"], 12), "the answer is said aloud", t); do("stop")
if PIN and "morning" in part:
    r = http("/api/tasks", {"pin": PIN, "op": "put", "task": {"name": "morning", "when": "daily", "at": "05:55", "steps": [{"do": "ask", "text": "compose"}]}}); http("/api/tasks", {"pin": PIN, "op": "run", "id": r.get("id")})
    ok(until(lambda s: s["kind"] == "song", 60), "a paid errand composes and plays by itself", state()); http("/api/tasks", {"pin": PIN, "op": "remove", "id": r.get("id")}); do("stop")
if PIN and "voice" in part:
    do("url", url=f"{U}/mp3"); until(lambda s: s["at"] >= 1); r = http("/api/agent", {"pin": PIN, "listen": True}); ok(r.get("success"), "the microphone listens when asked", r)
    h = {}
    for _ in range(60):
        h = http("/api/agent", {"pin": PIN, "heard": True}).get("heard", {})
        if h.get("state") in ("done", "failed"): break
        time.sleep(.7)
    ok(h.get("state") == "done" and h.get("id"), f"heard: {h.get('text')}", h); ok(until(lambda s: s["speech"], 60), "and answered aloud"); ok(until(lambda s: s["kind"] == "radio" and not s["speech"] and s["at"] >= 1, 25), "the station, which had stepped aside, is back", state()); do("stop")
def errand(what):
    r = http("/api/tasks", {"pin": PIN, "op": "put", "task": {"name": "proba", "when": "daily", "at": "05:55", "steps": [{"do": "sound", "name": what}]}}); i = r.get("id"); http("/api/tasks", {"pin": PIN, "op": "run", "id": i}); http("/api/tasks", {"pin": PIN, "op": "remove", "id": i}); return i
if PIN and "errands" in part:
    do("keep", name="Proba", url=f"{U}/mp3"); do("keep", name="Mute", url=f"{U}/silent"); do("volume", value=40)
    ok(errand("Proba"), "a station by the schedule"); ok(until(lambda s: s["kind"] == "radio" and s["at"] >= 1, 20), "it plays", state()); errand("volume 25"); ok(until(lambda s: s["volume"] == 25, 4), "volume by the schedule", state())
    errand("record"); ok(until(lambda s: s["rec"], 6), "the recording by the schedule"); errand("record stop"); ok(until(lambda s: not s["rec"], 6), "and its end")
    errand("stop"); time.sleep(3); ok(state()["kind"] == "radio", "it fades, not breaks off"); ok(until(lambda s: not s["kind"], 16), "and is silent in 12 s", state()); ok(state()["volume"] == 25, "the volume is as it was")
    errand("Mute"); t0 = time.time(); ok(until(lambda s: s["signal"], 45), f"a silent station: the signal instead", state()); print(f"      after {time.time() - t0:.0f} s"); do("stop")
i = info(); ok(i["uptime"] >= up0, "no restart on the way", i["uptime"]); print(f"internal memory free {i['freeInternalHeap']}, least {i['minFreeHeap']}; task stacks left {state()['stackAudio']}, {state()['stackNet']}")
print(f"twin_test: {checks} checks, {len(bad)} wrong"); sys.exit(bool(bad))
