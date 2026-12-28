#!/usr/bin/env python3
"""The transitions of the gallery and the tools they stand on: every script runs under the panel's budgets, begins near the old picture,
ends near the new, moves between; wrong ones are told why; formulas made of anything do no harm (address and undefined sanitizers)."""
import concurrent.futures as cf, os, pathlib, random, re, subprocess, sys, tempfile
R = pathlib.Path(__file__).resolve().parents[2]; S = R / "tools/transit/scripts"; bad = []; F = 14
with tempfile.TemporaryDirectory() as t:
    t = pathlib.Path(t); H = t / "h"
    p = subprocess.run(["sh", R / "tools/transit/build.sh", H], env={**os.environ, "SAN": "san", "SANFLAGS": "-fsanitize=address,undefined -fno-sanitize-recover=undefined"}, capture_output=True, text=True)
    if p.returncode or "warning:" in p.stderr: sys.exit(p.stderr[-1500:])
    pic = lambda f: bytes(f(x, y, c) & 255 for y in range(64) for x in range(128) for c in range(3))
    a, b = pic(lambda x, y, c: 40 + x + y // 2 * (c == 1)), pic(lambda x, y, c: 220 - y * 2 - x // 2 * (c == 2)); (t / "a").write_bytes(a); (t / "b").write_bytes(b)
    def run(src, name, frames=F):
        s = t / (name + ".lua"); s.write_text(src, encoding="utf-8"); o = t / (name + ".raw")
        p = subprocess.run([H, s, str(frames), o, "--old", t / "a", "--new", t / "b", "--panel-limits"], capture_output=True, text=True, env={**os.environ, "ASAN_OPTIONS": "use_sigaltstack=0"})
        if "Sanitizer" in p.stderr or "runtime error" in p.stderr or p.returncode < 0: return None, p.stderr[:700]
        return (o.read_bytes() if not p.returncode else b""), p.stderr
    far = lambda p, q: sum(abs(x - y) for x, y in zip(p[::7], q[::7])) / len(p[::7])
    def one(f):
        x = f.read_text(encoding="utf-8"); raw, e = run(x, f.stem); out = []
        if not re.match(r"-- @name " + f.stem + r"\n-- @ru \S.*\n-- @en [A-Z]", x): out.append("its head is not @name, @ru, @en")
        if not raw: return [f"{f.stem}: {e[:300]}"]
        fr = [raw[i * 24576:(i + 1) * 24576] for i in range(F)]
        if far(fr[0], a) > 100: out.append(f"begins far from the old picture ({far(fr[0], a):.0f})")
        if far(fr[-1], b) > 100: out.append(f"ends far from the new one ({far(fr[-1], b):.0f})")
        if len(set(fr)) < 4: out.append("hardly moves")
        return [f"{f.stem}: {x}" for x in out]
    files = sorted(S.glob("*.lua"))
    with cf.ThreadPoolExecutor(6) as ex: bad += [y for x in ex.map(one, files) for y in x]
    W = {"kind": 'local c = {kind = "fire"} function draw() tr.run(c) end', "cut": 'local c = {kind = "pieces", cut = "grid"} function draw() tr.run(c) end', "new table": 'function draw() tr.run{kind = "cube"} end',
         "no out": 'function draw() tr.field("a = 1") end', "unknown": 'function draw() tr.field("out = foo(x)") end', "number out": 'function draw() tr.field("out = x") end', "unclosed": 'function draw() tr.field("out = rgb(1, (2, 3)") end',
         "heavy": 'local s = "a = noise(x, y)\\n" for i = 1, 300 do s = s .. "a = sin(a)\\n" end function draw() tr.field(s .. "out = rgb(a, a, a)") end', "deep": 'function draw() tr.field("out = " .. ("("):rep(90) .. "old(x, y)" .. (")"):rep(90)) end', "which": 'function draw() tr.card("third", {}) end'}
    for n, s in W.items():
        raw, e = run(s, "w", 3)
        if raw is None: bad.append(f"wrong script '{n}' does harm: {e}")
        elif raw: bad.append(f"wrong script '{n}' was taken")
    rnd = random.Random(5); atom = ["x", "y", "t", "u", "v", "r", "ang", "seed", "0", "1", "3.7", "1e30", "-5", "K", "noise(x, y)", "rnd(x)"]; fn = ["sin", "cos", "abs", "floor", "fract", "sqrt", "exp"]; f2 = ["min", "max", "pow", "hypot", "atan", "step", "noise"]; f3 = ["clamp", "mix", "smooth"]
    def ex_(d): return rnd.choice(atom) if d < 1 or rnd.random() < .2 else rnd.choice([lambda: f"({ex_(d-1)} {rnd.choice('+-*/%<>')} {ex_(d-1)})", lambda: f"{rnd.choice(fn)}({ex_(d-1)})", lambda: f"{rnd.choice(f2)}({ex_(d-1)}, {ex_(d-1)})", lambda: f"{rnd.choice(f3)}({ex_(d-1)}, {ex_(d-1)}, {ex_(d-1)})", lambda: f"({ex_(d-1)} ? {ex_(d-1)} : {ex_(d-1)})"])()
    took = 0
    def fuzz(k):
        body = codes[k]; raw, e = run(f'function draw() tr.field([[{body}]], {{K = {rnd.choice(["0", "1/0", "-3", "0/0"])}}}) end', f"z{k}", 2); return raw, e, body
    codes = ["\n".join(f"{q} = {ex_(3)}" for q in "abcd") + f"\nout = {rnd.choice(['rgb(a, b, c)', 'hsv(a, b, c) * d', 'mix(old(a, b), new(c, d), d)', 'pick(a, b, c) + mono(old(x, d)) * rgb(1, a, b)', 'a < b ? new(x, y) : old(d, c)'])}" for _ in range(160)] + ["".join(rnd.choice("xyt()+-*/=,.;?:abc123 \n<>&|!") for _ in range(60)) for _ in range(60)]
    with cf.ThreadPoolExecutor(6) as ex:
        for raw, e, body in ex.map(fuzz, range(len(codes))):
            if raw is None: bad.append(f"a formula does harm: {body!r}: {e}")
            took += bool(raw)
    if not took: bad.append("no formula of chance was taken: the test tests nothing")
print("\n".join(bad) or f"transit: {len(files)} scripts, {len(W)} wrong ones refused, {len(codes)} formulas of chance ({took} drawn): ok"); sys.exit(bool(bad))
