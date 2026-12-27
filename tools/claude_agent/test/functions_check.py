#!/usr/bin/env python3
"""FUNCTIONS.md, the list of everything the panel does, against the code: every module of src and of the Sense, every clock
and visualizer style, every built-in page, every face of the radio and every page of the owner's has its place in it."""
import pathlib, re, sys
ROOT = pathlib.Path(__file__).resolve().parents[3]
read = lambda p: (ROOT / p).read_text(encoding="utf-8")
doc = read("FUNCTIONS.md"); low = doc.lower(); bad = []; n = {}
def need(kind, names, text=low):
    names = sorted(set(names)); n[kind] = len(names)
    if not names: bad.append(f"{kind}: nothing found in the code, the check itself is out of date")
    bad.extend(f"{kind} {x}: not in FUNCTIONS.md" for x in names if not re.search(r"(?<![\w])" + re.escape(x.lower()) + r"(?![\w])", text))
where = low[low.index("## где это в коде"):]
need("module", [d.name for d in (ROOT / "src").iterdir() if d.is_dir()], where)
need("Sense module", [f.stem for f in (ROOT / "xiao/src").glob("*.cpp")], where)
page = read("src/web/web_pages.h")
def options(of):
    i = page.index(f'name="{of}"')
    return re.findall(r"<option[^>]*>([^<]+)</option>", page[i:page.index("</select>", i)])
need("visualizer", options("vizStyle"))
short = lambda s: re.sub(r"\s*(Animation|Clock|Runner)$", "", s).strip()
need("clock style", [short(s) for s in options("clockStyle")])
need("page", ["FLIGHTS", "TRAINS", "MARKETS", "TICKER", "PORTFOLIO", "HOLDINGS", "YACHTS", "MEDIA", "AGENT", "PHOTO", "CAMERA", "WORLD CLOCK"])
need("radio face", re.findall(r'^ \{"([^"]+)",\s*\{', read("tools/luasim/scripts/radio.lua"), re.M))
need("card's folder", {"/" + p for f in (ROOT / "src/agent").glob("*.cpp") for p in re.findall(r'"/(music|records|photos|video|skills|journal|climate|backup|scenes)\b', f.read_text(encoding="utf-8"))})
chapters = re.findall(r"^### (\d+)\.", doc, re.M)
if [int(c) for c in chapters] != list(range(1, len(chapters) + 1)): bad.append("the chapters are not numbered in a row")
parts = re.split(r"^### ", doc, flags=re.M)[1:]
bad += [f"chapter {p.splitlines()[0]}: says nothing of the agent" for p in parts if "Агент" not in p.split("\n---")[0] and "агент" not in p.split("\n---")[0]]
print("\n".join(bad) or f"functions_check: {len(chapters)} chapters; " + ", ".join(f"{v} {k}s" for k, v in n.items()) + ", all told")
sys.exit(bool(bad))
