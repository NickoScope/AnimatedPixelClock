#!/usr/bin/env python3
"""The two languages of the web pages.

    python3 tools/lang/lang.py strings [en|ru]     what the pages and the panel's answers say, one a line, and has no translation yet
    python3 tools/lang/lang.py gen [--check]       src/web/lang_js.h from src/web/lang/*.tsv
    python3 tools/lang/lang.py check               every string has its pair, none is doubled; for run_tests.sh

A page is written in one language, <html lang="en"> or "ru", and loads /lang.js. That finds each text of the page in the dictionary
and shows it in the reader's language, also what the page's script writes later and what the panel answers. A dictionary line is
English, a tab, Russian; # begins a comment. A text put together by a script ("On the panel " + n + ", in play " + m) is
translated by its pieces, so a piece is a line of its own, without the spaces at its ends."""
import gzip, pathlib, re, sys
from html.parser import HTMLParser
R = pathlib.Path(__file__).resolve().parents[2]; W = R / "src/web"; D = W / "lang"; OUT = W / "lang_js.h"
OWN = ["src/agent/page.html", "src/agent/tasks.html", "src/agent/links.html", "src/sound/sound.html", "src/link/sense.html", "src/sdfiles/sd.html", "src/transit/transit.html", "src/home/home.html", "src/holiday/holidays.html", "src/itelex/telex.html"]
PORTAL = ["src/web/web_pages.h", "src/web/web_panel_page.h", "src/web/web_panel_js.h", "src/fx3d/fx3d_page.h"]
ANSWERS = ["src/sound/sound.cpp", "src/sound/voice_in.cpp", "src/sound/speakers.cpp", "src/link/sense.cpp", "src/link/link.cpp", "src/sdfiles/sd_files.cpp", "src/agent/errands.cpp", "src/agent/links.cpp", "src/agent/agent.cpp", "src/agent/panel/tasks.cpp",
           "src/agent/panel/tasks_words.cpp", "src/agent/panel/links.cpp", "src/transit/transitions.cpp", "src/transit/tr_lua.cpp", "src/transit/shader.cpp", "src/home/home.cpp", "src/itelex/telex.cpp", "src/night/night_clock.cpp", "src/chimes/chimes_score.h", "src/sound/signals.h"]
ENGLISH = ["src/web/web_panel.cpp", "src/web/web.cpp", "src/lua/lua_store.cpp", "src/lua/lua_effects.cpp", "src/sdfiles/sd_files.cpp", "src/agent/agent.cpp", "src/link/sense.cpp", "src/transit/transitions.cpp", "src/home/home.cpp"]      # their refusals are English
CYR = re.compile("[А-Яа-яЁё]"); LAT = re.compile("[A-Za-z]{2}")
norm = lambda s: re.sub(r"\s+", " ", s).strip()
def unesc(s): return re.sub(r"\\(u[0-9a-fA-F]{4}|x[0-9a-fA-F]{2}|.)", lambda m: chr(int(m[1][1:], 16)) if m[1][0] in "ux" and len(m[1]) > 1 else {"n": "\n", "t": "\t"}.get(m[1], m[1]), s)

class Texts(HTMLParser):
    def __init__(self): super().__init__(convert_charrefs=True); self.out = []; self.skip = 0; self.code = []
    def handle_starttag(self, tag, a):
        if tag in ("script", "style", "code", "pre", "svg", "textarea"): self.skip += tag != "script"; self.js = tag == "script"
        a = dict(a)
        for k in ("placeholder", "title", "aria-label", "alt", "data-tip", "data-hint"):
            if a.get(k): self.out.append(a[k])
    def handle_endtag(self, tag):
        if tag in ("style", "code", "pre", "svg", "textarea"): self.skip = max(0, self.skip - 1)
        if tag == "script": self.js = False
    js = False
    def handle_data(self, d):
        if self.js: self.code.append(d)
        elif not self.skip: self.out.append(d)
def literals(js):
    """String literals of a script, comments and regular expressions passed over; `a ${b} c` gives a and c."""
    out = []; i = 0; n = len(js); last = ""
    while i < n:
        c = js[i]
        if c == "/" and js[i:i + 2] == "//": i = js.find("\n", i) % (n + 1); continue
        if c == "/" and js[i:i + 2] == "/*": i = js.find("*/", i) + 2; continue
        if c == "/" and last in "(,=:[!&|?{};\n" and last:
            j = i + 1; br = False
            while j < n and (js[j] != "/" or br):
                if js[j] == "\\": j += 1
                elif js[j] == "[": br = True
                elif js[j] == "]": br = False
                elif js[j] == "\n": break
                j += 1
            i = j + 1; last = ")"; continue
        if c in "'\"":
            j = i + 1
            while j < n and js[j] != c: j += 2 if js[j] == "\\" else 1
            out.append(unesc(js[i + 1:j])); i = j + 1; last = ")"; continue
        if c == "`":
            j = i + 1; buf = ""
            while j < n and js[j] != "`":
                if js[j] == "\\": buf += js[j:j + 2]; j += 2; continue
                if js[j:j + 2] == "${":
                    out.append(unesc(buf)); buf = ""; d = 1; k = j + 2
                    while k < n and d: d += (js[k] == "{") - (js[k] == "}"); k += 1
                    out += literals(js[j + 2:k - 1]); j = k; continue
                buf += js[j]; j += 1
            out.append(unesc(buf)); i = j + 1; last = ")"; continue
        if not c.isspace(): last = c
        i += 1
    return out
def split_html(s):
    """A literal that is markup: its texts and hints."""
    if "<" not in s: return [s]
    p = Texts(); p.feed(s); return [HTML + y for y in p.out] + p.code
HTML = "\x01"                                  # before what stood between tags: a lone word there is for a reader
def prose(s):                                  # is an English literal for a reader, or for the machine
    if s.startswith(HTML): x = norm(s[1:]); return bool(LAT.search(x)) and (" " in x or not re.search(r"^[#./]|^https?:|[{}<>=]|^&", x)) and not re.search(r'="|">', x)
    if re.fullmatch(r" [a-z]{2,}[,:]? ?|[a-z]{2,}[,:]? ", s): return True      # a piece between two values
    s = norm(s)
    if not LAT.search(s) or re.search(r"^[#./]|^https?:|[{}<>=]|^\w+\(|^[a-z0-9_-]+$|^[a-z]+[A-Z]\w*$|^[A-Z0-9_]+_[A-Z0-9_]+$|^\[|^--\w|px\b.*;|^M\d", s): return False
    return " " in s or s[0].isupper()
def page(path):
    t = (R / path).read_text(encoding="utf-8"); raw = re.findall(r'R"(\w*)\((.*?)\)\1"', t, re.S)
    out = []
    for x in ([b for _, b in raw] if raw else [t]):
        if x.lstrip()[:1] == "<" or "<html" in x:
            p = Texts(); p.feed(x); out += [HTML + y for y in p.out]; js = "\n".join(p.code)
        else: js = x
        for s in literals(js): out += split_html(s)
    return out
def answers(path):
    t = re.sub(r"//[^\n]*", "", (R / path).read_text(encoding="utf-8")); out = []
    t = re.sub(r"static const char s?_?\w*(draw|prompt|SHIM)\w*\[\].*?;\n", "", t, flags=re.S)
    for m in re.finditer(r'"((?:[^"\\\n]|\\.)*)"(?:\s*\n\s*"((?:[^"\\\n]|\\.)*)")*', t):
        s = "".join(unesc(x) for x in re.findall(r'"((?:[^"\\\n]|\\.)*)"', m[0]))
        if len(s) < 400: out.append(s)
    return out
def tables():
    """Names the panel hands to the portal from its own tables: colours, time zones, the choices of a setting."""
    web = (R / "src/web/web.cpp").read_text(encoding="utf-8"); zones = (R / "src/timezones.cpp").read_text(encoding="utf-8")
    return re.findall(r'\{COL_\w+, *-?\d+, *"([^"]+)"', web) + re.findall(r'^\s*\{"([^"]+)", *"', zones, re.M)
def refusals(path):
    t = (R / path).read_text(encoding="utf-8"); out = []
    for m in re.finditer(r'(?:refuse\w*\(\s*\d+\s*,\s*|\["(?:error|message|warning|note)"\]\s*=\s*|[eE]rr(?:or)?\s*=\s*|snprintf\([^,]*(?:err|Msg|why)[^,]*,\s*[^,]+,\s*|\\"error\\":\\")((?:"(?:[^"\\\n]|\\.)*"\s*)+)', t):
        s = "".join(unesc(x) for x in re.findall(r'"((?:[^"\\\n]|\\.)*)"', m[1]))
        if re.search("[a-z]{3}", s) and not CYR.search(s): out += re.split(r"%[-+0-9.]*[a-zA-Z]+|\n", s)
    return out
def wanted():
    ru, en = {}, {}
    for f in OWN + ANSWERS:
        for s in (page(f) if f in OWN else answers(f)):
            for x in re.split(r"%[-+0-9.]*[a-zA-Z]+|\n", s) if f in ANSWERS else [s]:
                x = norm(x.replace(HTML, ""))
                if CYR.search(x): ru.setdefault(x, f)
    for f in PORTAL:
        if not (R / f).exists(): continue
        for s in page(f):
            x = norm(s.replace(HTML, ""))
            if prose(s): en.setdefault(x, f)
    for s in tables(): en.setdefault(norm(s), "src/web/web.cpp, src/timezones.cpp")
    for f in ENGLISH:
        for s in refusals(f):
            x = norm(s)
            if re.search("[a-z]{3}", x): en.setdefault(x, f)
    return en, ru
def lines():
    out = []
    for f in sorted(D.glob("*.tsv"), key=lambda f: (not f.name.startswith(("portal", "refusals")), f.name)):      # texts written in English first: of two Russians for one, theirs is taken
        for k, l in enumerate(f.read_text(encoding="utf-8").splitlines(), 1):
            if not l.strip() or l.startswith("#"): continue
            p = l.split("\t")
            if len(p) != 2 or not p[0].strip() or not p[1].strip(): sys.exit(f"{f.name}:{k}: not English, a tab, Russian")
            out.append((norm(p[0]), norm(p[1]), f"{f.name}:{k}"))
    return out
def keep(): return {norm(l) for f in D.glob("same*.txt") for l in f.read_text(encoding="utf-8").splitlines() if l.strip() and not l.startswith("#")}      # not for a reader, or the same in both
def missing():
    en, ru = wanted(); d = lines(); same = keep(); a = {x[0] for x in d} | same; b = {x[1] for x in d} | same
    return {s: f for s, f in en.items() if s not in a}, {s: f for s, f in ru.items() if s not in b}
def script():
    pairs = {}
    for e, r, _ in lines(): pairs[(e, r)] = 1
    q = lambda s: s.replace("\\", "\\\\").replace("`", "\\`").replace("${", "\\${")
    return (D / "lang.js").read_text(encoding="utf-8").replace("%PAIRS%", q("\n".join(f"{e}\t{r}" for e, r in list(pairs) + [(k, k) for k in sorted(keep()) if not CYR.search(k) and re.search("[A-Z][a-z]|[a-z][.][a-z]", k) and k not in {p[0] for p in pairs}])))
def main():
    a = sys.argv[1:]
    if a[:1] == ["strings"]:
        en, ru = missing()
        for which, d in (("en", en), ("ru", ru)):
            if len(a) > 1 and a[1] != which: continue
            last = ""
            for s, f in d.items():
                if f != last: print("#", f); last = f
                print(s)
        print(f"# without a pair: {len(en)} English, {len(ru)} Russian", file=sys.stderr); return
    if a[:1] == ["gen"]:
        js = script().encode(); had = OUT.read_text(encoding="utf-8") if OUT.exists() else ""
        old = bytes(int(x, 16) for x in re.findall(r"0x([0-9a-f]{2})", had))
        try: same = gzip.decompress(old) == js
        except Exception: same = False
        if "--check" in a:
            if not same: sys.exit("lang_js.h is stale: python3 tools/lang/lang.py gen")
            return
        if same: return
        z = gzip.compress(js, 9, mtime=0); import hashlib
        rows = ",\n".join("  " + ",".join(f"0x{b:02x}" for b in z[i:i + 24]) for i in range(0, len(z), 24))
        OUT.write_text(f'#pragma once\n// GENERATED by tools/lang/lang.py from src/web/lang. {len(js)} B of script, gzip.\n#include <stddef.h>\n#include <stdint.h>\n#define LANG_VER "{hashlib.sha256(js).hexdigest()[:10]}"\nstatic const uint8_t kLangJs[] = {{\n{rows}\n}};\n', encoding="utf-8")
        print(f"lang_js.h: {len(js)} B, {len(z)} B packed"); return
    if a[:1] == ["check"]:
        bad = []; en, ru = missing(); seen = {}, {}
        for e, r, at in lines():
            for k, s, o in ((0, e, r), (1, r, e)):
                if (k == 0) != at.startswith(("portal", "refusals")): continue      # only the side a page is written in has to be plain
                if seen[k].get(s, o) != o: bad.append(f"{at}: “{s[:60]}” has two translations: “{seen[k][s][:50]}” and “{o[:50]}”")
                seen[k].setdefault(s, o)
            if CYR.search(re.sub("А-Я", "", e)): bad.append(f"{at}: Russian letters in the English: {e[:60]}")
        bad += [f"no Russian for ({f}): {s[:100]}" for s, f in en.items()] + [f"no English for ({f}): {s[:100]}" for s, f in ru.items()]
        print("\n".join(bad[:40]) or f"lang: {len(lines())} pairs, every text of {len(OWN) + len(PORTAL)} pages and {len(ANSWERS) + len(ENGLISH)} sources has both"); sys.exit(bool(bad))
    sys.exit(__doc__)
main()
