#!/usr/bin/env python3
"""A Pelyr that is not there, for the twin (a build with AGENT_TEST_HOST asks it instead of api.pelyr.com).

    python3 tools/yr_fake_pelyr.py [answer.json]      https on 8797, any key that begins with pk_ but pk_no

With a recorded answer (never commit one: Pelyr's licence forbids passing the data on) it gives the vessels of it that are in the
box; without, sixty made-up ones to a box. As there, a third question within a minute is refused with 429."""
import http.server, json, math, pathlib, random, ssl, subprocess, sys, tempfile, time, urllib.parse
REC = json.loads(pathlib.Path(sys.argv[1]).read_text())["vessels"] if len(sys.argv) > 1 else None
asked = []


class H(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        key, q = self.headers.get("Authorization", ""), urllib.parse.parse_qs(urllib.parse.urlparse(self.path).query)
        now = time.time(); asked[:] = [t for t in asked if now - t < 60]
        if not key.startswith("Bearer pk_") or key.startswith("Bearer pk_no"): code, out = 401, {"error": {"code": "unauthorized"}}
        elif len(asked) >= 2: code, out = 429, {"error": {"code": "rate_limited"}}
        else:
            asked.append(now); w, s, e, n = map(float, q["bbox"][0].split(",")); code = 200
            if REC: v = [x for x in REC if w <= x["position"]["lon"] <= e and s <= x["position"]["lat"] <= n]
            else:
                r = random.Random(round(w * 1000))
                v = [{"mmsi": 200000000 + r.randrange(10 ** 8), "position": {"lat": r.uniform(s, n), "lon": r.uniform(w, e), "sog": r.choice([0, 0, 0, 2, 11]), "cog": r.uniform(0, 360)},
                      "static": {"name": "TEST %d" % i, "type": r.choice([36, 37, 60, 70]), "length": r.randrange(8, 90)}} for i in range(60)]
            v = v[:int(q["max"][0])]; out = {"count": len(v), "truncated": False, "vessels": v}
        b = json.dumps(out).encode()
        self.send_response(code); self.send_header("Content-Type", "application/json"); self.send_header("Content-Length", str(len(b))); self.end_headers(); self.wfile.write(b)
        print(time.strftime("%T"), code, self.path[:90], len(b), "B", flush=True)
    def log_message(self, *a): pass


d = tempfile.mkdtemp()
subprocess.run(["openssl", "req", "-x509", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:prime256v1", "-nodes", "-days", "2", "-subj", "/CN=twin", "-keyout", d + "/k", "-out", d + "/c"], check=True, capture_output=True)
s = http.server.ThreadingHTTPServer(("0.0.0.0", 8797), H)
c = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); c.load_cert_chain(d + "/c", d + "/k"); s.socket = c.wrap_socket(s.socket, server_side=True)
s.serve_forever()
