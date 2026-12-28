#!/usr/bin/env python3
"""An adsb.fi that is not there, for the twin (a build with AGENT_TEST_HOST asks it instead of opendata.adsb.fi).

    python3 tools/sky/fake_adsbfi.py [answer.json]        https on 8798

The aircraft fly on from question to question. As there, no Content-Length. What it does next is read from the file `mode` beside
the certificate, whose place is printed: ok, 500, cut (half of the answer), empty, sos (one of them squawks 7700)."""
import http.server, json, math, pathlib, ssl, subprocess, sys, tempfile, time
T0 = time.time()
MADE = [dict(hex=h, flight=f, r=r, t=t, category=c, dbFlags=m, lat=43.55 + n / 111.2, lon=7.01 + e / 80.7, track=tr, gs=gs, alt_baro=alt, baro_rate=v, squawk="1000", emergency="none", seen_pos=0.4)
        for h, f, r, t, c, m, n, e, tr, gs, alt, v in (
            ("3944ef", "AFR61TB ", "F-GKXS", "A320", "A3", 0, 12, -30, 80, 300, 9000, -900), ("440047", "EJU95TB ", "OE-ICW", "A320", "A3", 0, -25, 20, 330, 280, 6000, 1500),
            ("3b0001", "DRAGO06 ", "F-ZBQS", "EC45", "A7", 0, 4, 5, 200, 90, 1200, 0), ("3b0002", "CHOUC06 ", "F-MJBK", "EC45", "A7", 1, 8, -9, 45, 100, 2000, 0),
            ("391234", "FHABC   ", "F-HABC", "C172", "A1", 0, -6, -4, 120, 95, 2500, 0), ("3b7777", "CTM1234 ", "", "A400", "A5", 1, 40, 35, 250, 350, 21000, 0),
            ("48c131", "RYR950H ", "SP-RKS", "B738", "A3", 0, -50, -40, 60, 440, 37000, 0), ("391235", "", "F-GXYZ", "EC30", "A7", 0, 2, -2, 10, 60, 800, 0))]
REC = MADE
if len(sys.argv) > 1: d = json.loads(pathlib.Path(sys.argv[1]).read_text()); REC = d.get("ac") or d["aircraft"]
D = pathlib.Path(tempfile.mkdtemp()); MODE = D / "mode"; MODE.write_text("ok")


class H(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        mode, s, out = MODE.read_text().strip(), (time.time() - T0) % 300, []
        for i, x in enumerate(REC):
            if "lat" not in x: continue
            km, a = x.get("gs", 0) * 1.852 * s / 3600, math.radians(x.get("track", 0)); y = dict(x, lat=x["lat"] + km * math.cos(a) / 111.2, lon=x["lon"] + km * math.sin(a) / 80.7)
            if mode == "sos" and i == 0: y.update(squawk="7700", emergency="general")
            out.append(y)
        b = json.dumps({"ac": [] if mode == "empty" else out, "now": time.time(), "total": len(out)}).encode()
        if mode == "cut": b = b[:len(b) // 2]
        self.send_response(500 if mode == "500" else 200); self.send_header("Content-Type", "application/json"); self.end_headers(); self.wfile.write(b)
        print(time.strftime("%T"), mode, self.path, len(b), "B", flush=True)
    def log_message(self, *a): pass


subprocess.run(["openssl", "req", "-x509", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:prime256v1", "-nodes", "-days", "2", "-subj", "/CN=twin", "-keyout", D / "k", "-out", D / "c"], check=True, capture_output=True)
s = http.server.ThreadingHTTPServer(("0.0.0.0", 8798), H)
c = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); c.load_cert_chain(D / "c", D / "k"); s.socket = c.wrap_socket(s.socket, server_side=True)
print("mode:", MODE, flush=True); s.serve_forever()
