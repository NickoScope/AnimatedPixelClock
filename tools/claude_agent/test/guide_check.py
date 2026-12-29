#!/usr/bin/env python3
"""src/agent/panel/PANEL.md, the agent's guide to the panel, against what the panel has: every action of every tool, every
page of the owner's and every face of the radio is named in it, and nothing is named that is not there. Its shape: sixteen
sections in a row, a full card for every chapter of FUNCTIONS.md, no chapter longer than an answer of a tool can hold, the
core short enough to stand in every request, and no line twice (guide_merge.h tells lines apart by their text)."""
import pathlib, re, sys
ROOT = pathlib.Path(__file__).resolve().parents[3]
guide = (ROOT / "src/agent/panel/PANEL.md").read_text(encoding="utf-8")
code = re.sub(r'"\s*\n\s*"', "", (ROOT / "src/agent/panel/panel_tools.cpp").read_text(encoding="utf-8"))
bad, n = [], 0
rus = guide[:guide.index("## 11.1 ")] + guide[guide.index("## 11.7 "):guide.index("## 11.8 ")] + guide[guide.index("## 12. "):]
own = guide[:guide.index("## 11.1 ")] + guide[guide.index("## 11.5 "):]           # the drawing chapters are sdk_check.py's
for tool in ("panel", "sound", "memory", "settings", "nearby"):
    m = re.search(r'\{ "' + tool + r'", "(?:[^"\\]|\\.)*",\s*"((?:[^"\\]|\\.)*)"', code)
    acts = re.findall(r'\\"(\w+)\\"', re.search(r'\\"(?:action|what)\\":\{[^}]*?\\"enum\\":\[(.*?)\]', m[1])[1])
    n += len(acts)
    bad += [f"{tool} {a}: not in the guide" for a in acts if not re.search(r"\b" + a + r"\b", own)]
    bad += [f"{tool} {a}: no such action" for a in re.findall(r"\b" + tool + r" ([a-z_]{3,})\b", rus) if a not in acts]
faces = re.findall(r'^ \{"([^"]+)",\s*\{', (ROOT / "tools/luasim/scripts/radio.lua").read_text(encoding="utf-8"), re.M)
bad += [f"the radio's face {f}: not in the guide" for f in faces if f not in guide]
pages = {p for f in (ROOT / "src").rglob("*.cpp") for p in re.findall(r'server\.on\("(/(?:agent|tasks|links|sound|sense|sd))", HTTP_GET', f.read_text(encoding="utf-8"))}
bad += [f"the page {p}: not in the guide" for p in pages if p + " " not in guide]
# the shape
a, b = guide.index("# Часть А"), guide.index("# Часть Б")
core = len(guide[a:b].encode())
if core > 9000: bad.append(f"the core is {core} bytes: it stands in every request, 9000 at the most")
heads = re.findall(r"^## (\d+(?:\.\d+)?)\.? (.+)", guide, re.M)
sections = list(dict.fromkeys(int(h.split(".")[0]) for h, _ in heads))
if sections != list(range(1, 17)): bad.append(f"the sections are {sections}, not 1 to 16")
chapters = {h: x for h, x in ((re.match(r"\d+(?:\.\d+)?", x)[0], x) for x in re.split(r"^## ", guide[b:], flags=re.M)[1:])}
for h, x in chapters.items():
    if len(x.encode()) + 3 > 5900 and h not in ("11.1", "11.2", "11.3", "11.4"): bad.append(f"chapter {h}: {len(x.encode())} bytes, an answer holds 5900")
fields = ["Зачем", "Когда", "Команда", "Нужно", "Пределы", "Проверка", "Если нет", "У хозяина"]
functions = (ROOT / "FUNCTIONS.md").read_text(encoding="utf-8")
cards = 0
for k, title in re.findall(r"^### (\d+)\. (.+)", functions, re.M):
    if title == "Виртуальный двойник": continue                                      # a tool of the workshop, not of the panel
    x = chapters.get("10." + k)
    if x is None: bad.append(f"no card 10.{k} for {title}"); continue
    cards += 1
    got = re.findall(r"^- \*\*([^:*]+):\*\* \S", x, re.M)
    if got != fields: bad.append(f"card 10.{k}: its fields are {got}")
core_text = guide[a:b]
bad += [f"chapter {h}: not on the map in the core" for h in chapters if h.startswith("10.") and not re.search(re.escape(h) + r" ", core_text)]
lines = [l.rstrip() for l in guide.split("\n") if l.strip()]
bad += [f"twice: {l[:80]}" for l in sorted({l for l in lines if lines.count(l) > 1 and l != "---"})]
size = len(guide.encode())
if size > 100000: bad.append(f"{size} bytes: 100000 at the most")
print("\n".join(bad) or f"guide_check: {n} actions, {len(faces)} faces, {len(pages)} pages, {cards} cards, {len(chapters)} chapters, core {core} bytes, {size} in all")
sys.exit(bool(bad))
