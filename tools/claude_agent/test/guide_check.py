#!/usr/bin/env python3
"""src/agent/panel/PANEL.md, the agent's guide to the panel, against what the panel has: every action of every tool, every
page of the owner's and every face of the radio is named in it, and nothing is named that is not there."""
import pathlib, re, sys
ROOT = pathlib.Path(__file__).resolve().parents[3]
guide = (ROOT / "src/agent/panel/PANEL.md").read_text(encoding="utf-8")
code = re.sub(r'"\s*\n\s*"', "", (ROOT / "src/agent/panel/panel_tools.cpp").read_text(encoding="utf-8"))
bad, n = [], 0
for tool in ("panel", "sound", "memory"):
    m = re.search(r'\{ "' + tool + r'", "(?:[^"\\]|\\.)*",\s*"((?:[^"\\]|\\.)*)"', code)
    acts = re.findall(r'\\"(\w+)\\"', re.search(r'\\"action\\":\{[^}]*?\\"enum\\":\[(.*?)\]', m[1])[1])
    n += len(acts)
    bad += [f"{tool} {a}: not in the guide" for a in acts if not re.search(r"\b" + a + r"\b", guide)]
    bad += [f"{tool} {a}: no such action" for a in re.findall(tool + r" ([a-z_]{3,})\b", guide) if a not in acts]
faces = re.findall(r'^ \{"([^"]+)",\s*\{', (ROOT / "tools/luasim/scripts/radio.lua").read_text(encoding="utf-8"), re.M)
bad += [f"the radio's face {f}: not in the guide" for f in faces if f not in guide]
pages = {p for f in (ROOT / "src").rglob("*.cpp") for p in re.findall(r'server\.on\("(/(?:agent|tasks|links|sound|sense|sd))", HTTP_GET', f.read_text(encoding="utf-8"))}
bad += [f"the page {p}: not in the guide" for p in pages if p + " " not in guide]
size = len(guide.encode())
if size > 12000: bad.append(f"{size} bytes: the agent reads it whole, 12000 at the most")
print("\n".join(bad) or f"guide_check: {n} actions, {len(faces)} faces, {len(pages)} pages, {size} bytes, all told")
sys.exit(bool(bad))
