#!/usr/bin/env python3
"""Every piece of music in the agent's guide (PANEL.md, `t84 #1 ...`) is played on this computer: it must be good notes, and
its parts must be equally long. guide_notes_test.py RENDER, the program that build.sh makes; tools/sound/synth_test.sh calls it."""
import pathlib, re, subprocess, sys, wave, os, tempfile
guide = (pathlib.Path(__file__).resolve().parents[2] / "src/agent/panel/PANEL.md").read_text(encoding="utf-8")
pieces = [p for p in re.findall(r"`(t\d+ #1 [^`]+)`", guide)]; bad = 0
def beats(part):                                  # of one channel's text, as mml.cpp counts
    part = re.sub(r"[MXBR]\d+(>\d+:\d+\.*)?|[SGHW]\d+|[!@otvqpz]\d*|k-?\d+(?=\s)", " ", part); length = 8; dots = 0
    def run(s):
        nonlocal length, dots
        out = 0; i = 0
        while i < len(s):
            c = s[i]
            if c == "[":
                d = 1; j = i + 1
                while d: d += {"[": 1, "]": -1}.get(s[j], 0); j += 1
                m = re.match(r"\d*", s[j:]); out += run(s[i + 1:j - 1]) * int(m[0] or 2); i = j + len(m[0]); continue
            if c == "l": m = re.match(r"l(\d+)(\.*)", s[i:]); length, dots = int(m[1]), len(m[2]); i += len(m[0]); continue
            m = re.match(r"(\{[^}]*\}|n\d+,?|[a-z][+-]*)(\d*)(\.*)((?:&\d+\.*)*)", s[i:])
            if not m: i += 1; continue
            n = lambda l, k: 4 / l * (2 - .5 ** k)
            out += n(int(m[2]), len(m[3])) if m[2] else n(length, dots + len(m[3])); out += sum(n(int(a), len(b)) for a, b in re.findall(r"&(\d+)(\.*)", m[4])); i += len(m[0])
        return out
    return run(part)
for p in pieces:
    parts = re.split(r"#(\d+) ", p)[1:]; long = {k: beats(v) for k, v in zip(parts[::2], parts[1::2])}
    with tempfile.TemporaryDirectory() as d: r = subprocess.run([sys.argv[1], d + "/x.wav", "3", "--notes", p], capture_output=True, text=True)
    ok = r.returncode == 0 and max(long.values()) - min(long.values()) < .01
    if not ok: bad += 1; print("FAIL", p[:50], long, r.stderr.strip()[-90:])
print(f"music in the guide: {len(pieces)} pieces, {bad} wrong"); sys.exit(bad != 0 or len(pieces) < 2)
