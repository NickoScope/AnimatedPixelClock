#!/usr/bin/env python3
"""A voice and a picture through real UDP on this computer, over a line that loses and delays: tools/itelex/media_udp.cpp twice.
    media_udp.py [percent lost] [ms of delay at the most]        default 5 and 40"""
import math, os, pathlib, random, socket, struct, subprocess, sys, tempfile, threading, time, wave
R = pathlib.Path(__file__).resolve().parents[2]; lose = int(sys.argv[1]) if len(sys.argv) > 1 else 5; late = int(sys.argv[2]) if len(sys.argv) > 2 else 40
with tempfile.TemporaryDirectory() as t:
    T = pathlib.Path(t); exe = T / "m"
    subprocess.run(["c++", "-std=gnu++11", "-O1", f"-I{R/'src/link'}", str(R / "tools/itelex/media_udp.cpp"), "-o", str(exe)], check=True)
    secs = 6; pcm = [int(9000 * (0.5 + 0.5 * math.sin(2 * math.pi * 3.1 * i / 16000)) * (math.sin(2 * math.pi * 200 * i / 16000) + 0.5 * math.sin(2 * math.pi * 900 * i / 16000))) for i in range(16000 * secs)]
    with wave.open(str(T / "in.wav"), "wb") as w: w.setnchannels(1); w.setsampwidth(2); w.setframerate(16000); w.writeframes(struct.pack("<%dh" % len(pcm), *pcm))
    pic = bytes(random.Random(1).randrange(256) for _ in range(3700)); (T / "pic").write_bytes(pic)
    a = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); a.bind(("127.0.0.1", 47001)); out = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); rnd = random.Random(2); stop = False
    def line():                                   # the bad line: 47001 -> 47002
        a.settimeout(0.5)
        while not stop:
            try: d = a.recv(2000)
            except OSError: continue
            if rnd.randrange(100) < lose: continue
            threading.Timer(rnd.randrange(late + 1) / 1000, out.sendto, (d, ("127.0.0.1", 47002))).start()
    threading.Thread(target=line, daemon=True).start()
    rx = subprocess.Popen([str(exe), "recv", "47002", str(T / "out.wav"), str(secs + 1)], stdout=subprocess.PIPE, text=True); time.sleep(0.3)
    tx = subprocess.run([str(exe), "send", str(T / "in.wav"), "127.0.0.1", "47001", str(T / "pic")], capture_output=True, text=True)
    said = rx.communicate()[0].strip(); stop = True
    with wave.open(str(T / "out.wav")) as w: got = struct.unpack("<%dh" % w.getnframes(), w.readframes(w.getnframes()))
    def like(lag, n=16000 * 4, step=7):           # how alike the two are, the heard one so many samples behind
        x = pcm[8000:8000 + n:step]; y = got[8000 + lag:8000 + lag + n:step]; sx = sum(v * v for v in x) ** .5; sy = sum(v * v for v in y) ** .5
        return sum(p * q for p, q in zip(x, y)) / (sx * sy + 1)
    best = max(range(0, 16000 * 400 // 1000, 80), key=like); c = like(best)
    whole = (T / "out.wav.pic").exists() and (T / "out.wav.pic").read_bytes() == pic
    print(tx.stdout.strip()); print(said); print("line: %d%% lost, up to %d ms late. The voice is %d ms behind and %.2f alike; the picture arrived whole: %s" % (lose, late, best * 1000 // 16000, c, whole))
    sys.exit(0 if c > (0.9 if lose == 0 else 0.6) and whole else 1)
