#!/usr/bin/env python3
"""The gallery of screen transitions, as gallery/ is for the screens: a script, a moving preview and a line in the README each.

    python3 tools/transit/gallery.py build DIR                     all of them into DIR (transitions/)
    python3 tools/transit/gallery.py publish [--dry-run]           the same into gallery/transitions of the main branch, one commit, pushed
    python3 tools/transit/gallery.py publish --add my.lua       one of your own beside them

The pictures go from one public screen of the gallery (AQUARIUM) to another (AUTUMN): never a photograph of people. Needs Pillow
with WebP and tools/luasim/fxhost."""
import concurrent.futures as cf, json, pathlib, re, subprocess, sys, tempfile
from PIL import Image
R = pathlib.Path(__file__).resolve().parents[2]
S = R / "tools/transit/scripts"
def read(p):
    x = p.read_text(encoding="utf-8"); g = lambda k, d="": (re.search(k, x, re.M) or [0, d])[1]
    return {"name": p.stem, "ru": g(r"^-- @ru (.*)$", p.stem).strip(), "en": g(r"^-- @en (.*)$", p.stem).strip(), "ms": int(float(g(r"^PERIOD = ([\d.]+)", "1.5")) * 1000), "plain": "-- @plain" in x, "kind": "scene" if "tr.run(" not in x else g(r'kind = "(\w+)"'), "path": p}
def tool(t):
    subprocess.run(["sh", R / "tools/transit/build.sh"], check=True)
    for n in ("aquarium", "autumn"):
        (t / f"{n}.lua").write_bytes(subprocess.run(["git", "-C", R, "show", f"origin/main:gallery/{n}.lua"], check=True, capture_output=True).stdout)
        subprocess.run([R / "tools/transit/trhost", t / f"{n}.lua", "60", t / f"{n}.all", "--start", "12:34"], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        raw = (t / f"{n}.all").read_bytes(); (t / f"{n}.raw").write_bytes(raw[-24576:])
def leds(raw): return Image.frombytes("RGB", (128, 64), raw).resize((256, 128), 0)      # plain points: a grid between them made the files four times as big
def preview(t, r, dst):
    n = max(12, min(34, r["ms"] // 85)); o = t / (r["name"] + ".raw")
    p = subprocess.run([R / "tools/transit/trhost", r["path"], str(n), o, "--old", t / "aquarium.raw", "--new", t / "autumn.raw", "--panel-limits"], capture_output=True, text=True)
    if p.returncode: sys.exit(f"{r['name']}: {p.stderr.strip().splitlines()[0]}")
    raw = o.read_bytes(); o.unlink()
    a, b = ((t / f"{k}.raw").read_bytes() for k in ("aquarium", "autumn"))
    pics = [leds(a)] + [leds(raw[i * 24576:(i + 1) * 24576]) for i in range(n)] + [leds(b)]
    pics[0].save(dst, save_all=True, append_images=pics[1:], duration=[500] + [85] * n + [900], loop=0, quality=40, method=4)
ORDER = {"scene": 0, "pieces": 1, "mask": 2, "mosaic": 3, "morph": 3, "warp": 4, "fold": 5, "cube": 5}
TITLES = ["Little scenes · Сценки", "Pieces, dust, sand · Кусочки, пыль, песок", "Fire, light, water · Огонь, свет, вода", "Magic · Волшебство", "The picture bends · Гнётся сам экран", "Paper and cube · Бумага и куб"]
def build(out, extra=()):
    out = pathlib.Path(out); (out / "preview").mkdir(parents=True, exist_ok=True)
    all_ = sorted((read(p) for p in {**{p.stem: p for p in extra}, **{p.stem: p for p in S.glob("*.lua")}}.values()), key=lambda r: (ORDER[r["kind"]], r["name"]))
    with tempfile.TemporaryDirectory() as t:
        t = pathlib.Path(t); tool(t)
        with cf.ThreadPoolExecutor(6) as ex: list(ex.map(lambda r: preview(t, r, out / "preview" / (r["name"] + ".webp")), all_))
    for r in all_:
        if r["path"].parent != out: (out / (r["name"] + ".lua")).write_bytes(r["path"].read_bytes())
    (out / "index.json").write_text(json.dumps({"transitions": [{"name": r["name"], "ru": r["ru"], "en": r["en"], "ms": r["ms"], "file": r["name"] + ".lua", "preview": f"preview/{r['name']}.webp"} for r in all_]}, ensure_ascii=False, indent=1) + "\n", encoding="utf-8")
    guide = (R / "src/agent/panel/PANEL.md").read_text(encoding="utf-8"); i = guide.index("## 11.10 "); words = guide[guide.index("\n", i):].split("\n## ")[0].strip()
    t = f"""# Gallery of screen transitions

How one screen of the panel turns into the next: {len(all_)} of them, each a Lua file, as the screens are. The panel takes one by chance
and never repeats it until all have been shown. A transition knows nothing of screens: it is given two pictures, the old and the new,
so any of them works between any two screens. Its sound and its light on the LED strip come from the two pictures.

*Как один экран превращается в другой. Каждая смена это файл .lua, как экран. Она ничего не знает об экранах: ей дают две картинки,
старую и новую, поэтому любая смена работает между любыми экранами. Панель берёт их наугад и не повторяет, пока не показаны все.*

**Onto the panel, without flashing:** the page `/transit` of the panel lists this gallery; press "Поставить" or "Поставить все", and
"Удалить" to take one off. The panel tries a script first and refuses one with an error. Needs firmware 2.30.0, not released yet.

**Your own:** "Код" on that page opens any of them; change it and save it under a new name. Or ask the panel's agent: "invent a
transition as if the screen freezes over".

<details><summary>How to write one · Как написать свою</summary>

{words}

</details>

"""
    cell, group = [], -1
    def flush():
        nonlocal t
        for i in range(0, len(cell), 3):
            row = cell[i:i + 3] + [("", "")] * (3 - len(cell[i:i + 3]))
            t += "| " + " | ".join(c[0] for c in row) + " |\n" + ("|---|---|---|\n" if i == 0 else "") + "| " + " | ".join(c[1] for c in row) + " |\n"
        cell.clear()
    for r in all_:
        if ORDER[r["kind"]] != group: flush(); group = ORDER[r["kind"]]; t += f"\n## {TITLES[group]}\n\n"
        cell.append((f"![{r['name']}](preview/{r['name']}.webp)", f"[`{r['name']}`]({r['name']}.lua)<br>{r['en']}<br>*{r['ru']}*"))
    flush(); (out / "README.md").write_text(t, encoding="utf-8"); return all_
def main():
    a = sys.argv[1:]
    if len(a) == 2 and a[0] == "build": print(len(build(a[1])), "built"); return
    if not a or a[0] != "publish": sys.exit(__doc__)
    extra = [pathlib.Path(a[a.index("--add") + 1])] if "--add" in a else []; dry = "--dry-run" in a
    git = lambda cwd, *x: subprocess.run(["git", "-C", str(cwd), *x], check=True, capture_output=True, text=True).stdout.strip()
    git(R, "fetch", "-q", "origin", "main")
    with tempfile.TemporaryDirectory() as t:
        wt = pathlib.Path(t) / "wt"; git(R, "worktree", "add", "-q", "--detach", wt, "origin/main")
        try:
            g = wt / "gallery/transitions"
            for p in list(g.glob("*.json")): p.unlink()                      # the first gallery was of recipes
            others = [p for p in g.glob("*.lua") if not (S / p.name).exists()] if g.exists() else []      # what others added stays
            n = len(build(g, others + extra)); r = wt / "gallery/README.md"; x = r.read_text(encoding="utf-8")
            if "transitions/README.md" not in x: r.write_text(x.replace("\n---\n", f"\n**How one screen turns into the next** has a gallery of its own: [transitions](transitions/README.md).\n\n---\n", 1), encoding="utf-8")
            git(wt, "add", "-A", "gallery/transitions", "gallery/README.md"); st = git(wt, "status", "--short"); bad = [l for l in st.splitlines() if " gallery/" not in l]
            if bad: sys.exit(f"touches more than the gallery: {bad}")
            if not st: print("nothing new"); return
            subprocess.run(["git", "-C", str(wt), "commit", "-q", "-F", "-"], input=f"gallery: {n} screen transitions\n\nCo-Authored-By: Claude Opus 5.6 <noreply@anthropic.com>\n", text=True, check=True)
            print(git(wt, "show", "--stat", "--oneline", "HEAD").splitlines()[-1])
            if dry: print("dry run: not pushed"); return
            p = subprocess.run(["git", "-C", str(wt), "-c", "http.postBuffer=33554432", "push", "origin", "HEAD:main"], capture_output=True, text=True)
            if p.returncode: sys.exit("not pushed: " + (p.stdout + p.stderr).strip()[-600:])
            print("pushed", git(wt, "rev-parse", "--short", "HEAD"))
        finally: git(R, "worktree", "remove", "--force", wt)
main()
