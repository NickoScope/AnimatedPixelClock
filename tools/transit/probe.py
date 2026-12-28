#!/usr/bin/env python3
"""tr.field on a panel against the same on this computer, every operation: probe.py http://PANEL [formula ...]

A script works a formula out, reads the canvas and says the numbers as an error, so the panel refuses it and keeps nothing. Made on
2026-12-28, when the compiler's -O3 took one number of a formula for another and only the panel showed it. Build trhost first."""
import json, pathlib, re, subprocess, sys, tempfile
import urllib.request as U
R = pathlib.Path(__file__).resolve().parents[2]
E = ['clamp(d, 0, 1)', 'clamp(1 - d / 17, 0, 1)', '1 - d / 17', 'd / 17', 'd < 0', 'd > 0', 'd <= 0', 'min(d, 1)', 'max(d, 0)', 'mix(.2, .8, d)', 'smooth(0, 9, d)', 'step(0, d)', 'abs(d) * .1',
     'd > 0 && d < 5', 'd < 0 || d > 5', '!(d > 0)', 'd < 0 ? .3 : .7', 'd < 0 ? .3 : d > 5 ? .5 : .7', 'floor(d) * .1', 'fract(d)', 'sqrt(d) * .3', 'sin(d) * .5 + .5', 'cos(d) * .5 + .5', 'pow(d, 2) * .01',
     'exp(d) * .01', 'hypot(d, 3) * .1', 'd % 3 / 3', 'atan(d, 3) + .5', '-d * .1', 'x / 128', 'r / 80', 'ang + .5']
def script(e):
    return ('function draw()\n tr.field([[\n d = x / 8 - 6 + .3\n k = %s\n out = rgb(k, k, k)\n]])\n local o = {}\n for x = 0, 127, 12 do o[#o + 1] = (px.get(x, 9)) end\n'
            ' error("V " .. table.concat(o, " "))\nend\n') % e
if len(sys.argv) < 2: sys.exit(__doc__)
bad = 0
with tempfile.TemporaryDirectory() as t:
    t = pathlib.Path(t); (t / "p").write_bytes(bytes(24576))
    for e in sys.argv[2:] or E:
        b = script(e); (t / "s.lua").write_text(b)
        try: r = json.loads(U.urlopen(U.Request(sys.argv[1] + '/api/transit', json.dumps({'op': 'put', 'name': 'probe', 'text': b}).encode(), {'Content-Type': 'application/json'}), timeout=20).read())
        except U.HTTPError as x: r = json.loads(x.read())
        h = subprocess.run([R / 'tools/transit/trhost', t / 's.lua', '1', t / 'o', '--old', t / 'p', '--new', t / 'p'], capture_output=True, text=True).stderr
        there, here = (re.search(r'V ([\d ]+)', x) for x in (r.get('error', ''), h))
        a, c = (x[1].split() if x else ['?'] for x in (there, here))
        if not (there and here and len(a) == len(c) and all(abs(int(p) - int(q)) <= 1 for p, q in zip(a, c))): bad += 1; print(e, '| the panel', *a, '| here', *c)
print('probe:', len(sys.argv[2:] or E), 'formulas,', bad, 'differ'); sys.exit(bad > 0)
