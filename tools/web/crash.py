#!/usr/bin/env python3
"""What no browser sends, sent to a panel or a twin: it has to answer the next real question soon, and not restart.

    python3 tools/web/crash.py 192.168.4.107[:port]

Run it against your own panel only. Written after the crash tests of 2026-12-28 (src/web/whole_request.h)."""
import json, socket, sys, time, urllib.request
H, _, p = sys.argv[1].partition(":"); PORT = int(p or 80)
def info(t=40):
    a = time.time()
    while True:
        try:
            d = json.loads("".join(c for c in urllib.request.urlopen("http://%s:%d/api/info" % (H, PORT), timeout=40).read().decode(errors="replace") if ord(c) > 31)); return d["uptime"], time.time() - a, d
        except Exception:
            if time.time() - a > t: raise
            time.sleep(.5)
def raw(b, stay, drip=0):
    s = socket.create_connection((H, PORT), 8); s.settimeout(1)
    try:
        if drip:
            for c in b: s.sendall(bytes([c])); time.sleep(drip)
        else: s.sendall(b)
        time.sleep(stay)
    except OSError: pass
    return s
G = b"GET /api/info HTTP/1.1\r\nHost: x"; J = b"POST /api/panel HTTP/1.1\r\nContent-Type: application/json\r\nContent-Length: "
CASES = [("garbage", b"\x00\xff\x13garbage\r\n\r\n", .2, 0), ("https", b"\x16\x03\x01\x02\x00\x01\x00", .2, 0), ("path of 6000", b"GET /" + b"a" * 6000 + b" HTTP/1.1\r\n\r\n", 1, 0),
         ("headers broken off", G, 1, 0), ("body never comes", J + b"30\r\n\r\n{", 1, 0), ("a long body never comes", J + b"500000\r\n\r\n{", 1, 0), ("negative length", J + b"-5\r\n\r\n{}", 1, 0),
         ("a drop at a time", G + b"\r\n" * 2, 0, .15), ("form broken off", b"POST /update HTTP/1.1\r\nContent-Type: multipart/form-data; boundary=q\r\nContent-Length: 900000\r\n\r\n--q\r\nContent-Disp", 1, 0),
         ("form without its end", b"POST /update HTTP/1.1\r\nContent-Type: multipart/form-data; boundary=q\r\nContent-Length: 56\r\n\r\n--q\r\nContent-Disposition: form-data; name=\"a\"\r\n\r\nabcdef", 1, 0),
         ("a file broken off", b"POST /api/lua/upload?name=crash_test&bytes=90000 HTTP/1.1\r\nContent-Type: multipart/form-data; boundary=q\r\nContent-Length: 90200\r\n\r\n--q\r\nContent-Disposition: form-data; name=\"f\"; filename=\"x.lua\"\r\n\r\n" + b"-- x\n" * 900, 1, 0)]
up, _, d = info(); print("version", d["version"], "up", up); worst = 0; bad = 0
for name, b, stay, drip in CASES:
    s = raw(b, stay, drip); u, took, d = info(); s.close(); worst = max(worst, took); again = u < up; bad += again; up = u
    print("  %-26s then an answer in %4.1f s%s" % (name, took, "  RESTARTED: %s" % (d.get("lastCrash") or {}).get("causeName") if again else ""), flush=True)
# And what a browser does send, in pieces: headers and body apart, headers cut in two, a form line by line.
def pieces(ps):
    s = socket.create_connection((H, PORT), 8); s.settimeout(30)
    for p in ps: s.sendall(p); time.sleep(.12)
    r = b""
    try:
        while True:
            x = s.recv(4096)
            if not x: break
            r += x
    except OSError: pass
    s.close(); return r
F = b"--q\r\nContent-Disposition: form-data; name=\"f\"; filename=\"x.lua\"\r\n\r\n%%% not lua\r\n--q--\r\n"; FH = b"POST /api/lua/upload?name=crash_test&bytes=11 HTTP/1.1\r\nHost: x\r\nContent-Type: multipart/form-data; boundary=q\r\nContent-Length: %d\r\n\r\n" % len(F)
N = b'{"show":{"page":99999}}'; NH = J + b"%d\r\n\r\n" % len(N)
for name, ps, want in (("GET, headers in two", [G[:30], G[30:] + b"\r\n\r\n"], b" 200 "), ("JSON, body apart", [NH, N], b"out of range"), ("JSON, all in three", [NH[:40], NH[40:], N], b"out of range"),
                       ("form, body apart", [FH, F], b'"success":false'), ("form in small pieces", [FH] + [F[i:i + 25] for i in range(0, len(F), 25)], b'"success":false')):
    r = pieces(ps); ok = want in r; bad += not ok; print("  %-26s %s" % (name, "ok" if ok else "WRONG: %r" % r[:90]), flush=True)
S = [socket.create_connection((H, PORT), 8) for _ in range(4)]; u, took, d = info(); bad += u < up; worst = max(worst, took); [s.close() for s in S]
print("  %-26s then an answer in %4.1f s" % ("four that say nothing", took)); print("crash: %s, the longest wait %.1f s" % ("FAILED, %d" % bad if bad else "ok", worst)); sys.exit(bad > 0)
