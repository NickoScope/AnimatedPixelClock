#!/usr/bin/env python3
"""Two running panels write to each other. Only for test twins: it sets their numbers and books.

  twins.py A B [host for A, port of B's line, port of A's line]     twins.py 127.0.0.1:8181 127.0.0.1:8281 10.0.2.2 9234 9134"""
import json, sys, time, urllib.error, urllib.request as U
A, B = sys.argv[1:3]; HOST = sys.argv[3] if len(sys.argv) > 3 else "10.0.2.2"; PB, PA = (int(x) for x in (sys.argv[4:6] or (9234, 9134)))
if not all(x.startswith(("127.0.0.1:", "localhost:")) for x in (A, B)): sys.exit("twins.py: for twins on this computer only")
bad = []
def call(p, b=None):
    for k in range(6):
        try: return json.loads(U.urlopen(U.Request(f"http://{p}/api/telex", json.dumps(b).encode() if b else None, {"Content-Type": "application/json"}), timeout=10).read())
        except U.HTTPError as e:
            if e.code != 503: return json.loads(e.read())
        except OSError: pass
        time.sleep(1)
    sys.exit(f"{p} does not answer")
def ok(c, what): print(("ok   " if c else "FAIL ") + what, flush=True); c or bad.append(what)
def until(f, s):
    end = time.time() + s
    while time.time() < end:
        r = f()
        if r: return r
        time.sleep(.5)
def sent(p, text): return next((t for t in call(p)["box"] if t["mine"] and t["text"] == text), None)
def came(p, text): return next((t for t in call(p)["box"] if not t["mine"] and t["text"] == text), None)
stamp = time.strftime("%H%M%S")
for me, num, name, other, oname, port in ((A, 10101, "Кухня", 10201, "Сын", PB), (B, 10201, "Сын", 10101, "Кухня", PA)):
    call(me, {"op": "set", "number": num, "name": name, "on": True}); r = call(me, {"op": "book", "number": other, "name": oname, "host": HOST, "port": port})
    ok(r.get("success"), f"{num} knows {other}")
ok(until(lambda: call(A)["listens"] and call(B)["listens"], 15), "both listen")
def way(p, q, text, frm, s=45):
    t = time.time(); r = call(p, {"op": "send", "to": 10201 if p == A else 10101, "text": text}); up = text.upper().replace("Ё", "Е").replace("!", ".")
    ok(r.get("success"), "taken: " + text[:30]); d = until(lambda: (lambda x: x and x["word"] == "ДОСТАВЛЕНО" and x)(sent(p, up)), s); g = came(q, up)
    ok(d and g and g["number"] == frm and not g["cut"], f"delivered and signed in {time.time() - t:.0f} s: {text[:30]}" if d else f"delivered: {sent(p, up)}")
way(A, B, f"Ужин в 8, {stamp}. Ждём!", 10101); way(B, A, f"Скоро буду {stamp}", 10201)
x, y = f"Навстречу раз {stamp}", f"Навстречу два {stamp}"                    # both at once: one of them hears busy
call(A, {"op": "send", "to": 10201, "text": x}); call(B, {"op": "send", "to": 10101, "text": y})
ok(until(lambda: came(B, x.upper()) and came(A, y.upper()), 70), "two at the same moment, both come")
ok(call(A, {"op": "send", "to": 777, "text": "x"}).get("success") is False, "nobody of that number: refused")
print("twins:", "failed" if bad else "all well"); sys.exit(bool(bad))
