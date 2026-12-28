#!/usr/bin/env python3
"""The gallery of screen transitions, as gallery/ is for the screens: a recipe, a moving preview and a line in the README each.

    python3 tools/transit/gallery.py build DIR                     all of them into DIR (transitions/)
    python3 tools/transit/gallery.py publish [--dry-run]           the same into gallery/transitions of the main branch, one commit, pushed
    python3 tools/transit/gallery.py publish --add my.json --by nickol    one of your own beside them

The pictures go from one public screen of the gallery (AQUARIUM) to another (AUTUMN): never a photograph of people. Needs Pillow
with WebP and tools/luasim/fxhost."""
import concurrent.futures as cf, json, pathlib, re, subprocess, sys, tempfile
from PIL import Image
R = pathlib.Path(__file__).resolve().parents[2]
FAMILY = [("dragon", "Little scenes", "Сценки"), ("dust_wind", "Dust and sand", "Пыль и песок"), ("puzzle_fall", "Pieces", "Кусочки"),
          ("burn_corner", "Fire, light, water", "Огонь, свет, вода"), ("slide_left", "The picture bends", "Гнётся сам экран"), ("page_turn", "Paper, cube, magic", "Бумага, куб, волшебство")]
def book(): return [json.loads(x) for x in re.findall(r'^R"\((.*)\)",$', (R / "src/transit/transit_book.h").read_text(encoding="utf-8"), re.M)]
def tool(t):
    aj = sorted((R / ".pio/libdeps").glob("*/ArduinoJson/src"))[0]
    subprocess.run(["c++", "-std=c++17", "-O2", "-isystem", aj, R / "tools/transit/transit_host.cpp", R / "src/transit/transit.cpp", R / "src/transit/scenes.cpp", "-o", t / "h"], check=True)
    if not (R / "tools/luasim/fxhost").exists(): sys.exit("build tools/luasim/fxhost first")
    for n in ("aquarium", "autumn"):
        (t / f"{n}.lua").write_bytes(subprocess.run(["git", "-C", R, "show", f"origin/main:gallery/{n}.lua"], check=True, capture_output=True).stdout)
        subprocess.run([R / "tools/luasim/fxhost", t / f"{n}.lua", "60", t / f"{n}.all", "--start", "12:34"], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        raw = (t / f"{n}.all").read_bytes(); (t / f"{n}.raw").write_bytes(raw[-24576:])
def leds(raw): return Image.frombytes("RGB", (128, 64), raw).resize((256, 128), 0)      # plain points: a grid between them made the files four times as big
def preview(t, r, dst):
    n = max(12, min(34, r.get("ms", 1300) // 85)); f = t / (r["name"] + ".json"); f.write_text(json.dumps(r)); o = t / (r["name"] + ".raw")
    subprocess.run([t / "h", "strip", t / "aquarium.raw", t / "autumn.raw", o, f, str(n)], check=True); raw = o.read_bytes(); o.unlink()
    a, b = ((t / f"{k}.raw").read_bytes() for k in ("aquarium", "autumn"))
    pics = [leds(a)] + [leds(raw[i * 24576:(i + 1) * 24576]) for i in range(n)] + [leds(b)]
    pics[0].save(dst, save_all=True, append_images=pics[1:], duration=[500] + [85] * n + [900], loop=0, quality=40, method=4)
def build(out, extra=()):
    out = pathlib.Path(out); (out / "preview").mkdir(parents=True, exist_ok=True); all_ = book() + list(extra); names = [r["name"] for r in all_]
    assert len(set(names)) == len(names), "a name twice"
    with tempfile.TemporaryDirectory() as t:
        t = pathlib.Path(t); tool(t)
        with cf.ThreadPoolExecutor(6) as ex: list(ex.map(lambda r: preview(t, r, out / "preview" / (r["name"] + ".webp")), all_))
    for r in all_: (out / (r["name"] + ".json")).write_text(json.dumps(r, ensure_ascii=False, indent=1) + "\n", encoding="utf-8")
    (out / "index.json").write_text(json.dumps({"transitions": [{"name": r["name"], "ru": r["ru"], "ms": r["ms"], "kind": r["kind"], "file": r["name"] + ".json", "preview": f"preview/{r['name']}.webp"} for r in all_]}, ensure_ascii=False, indent=1) + "\n", encoding="utf-8")
    guide = (R / "src/agent/panel/PANEL.md").read_text(encoding="utf-8"); i = guide.index("\nРецепт: {", guide.index("## 10.35 ")); words = guide[i:guide.index("\n## ", i)].strip()
    t = f"""# Gallery of screen transitions

How one screen of the panel turns into the next: {len(all_)} of them. When the screen changes the panel takes one by chance and never
repeats it until all have been shown. Each has its own sound and its own light on the LED strip, made up from the two pictures.

*Как один экран превращается в другой. Панель берёт смену наугад и не повторяет, пока не показаны все. Звук и свет ленты
складываются сами, по смене и цветам обоих экранов.*

A transition is not a program but a recipe of a few lines of JSON. All of these come with the firmware from 2.29.0 on; the page
`/transit` of the panel switches them, shows them and takes new ones: press "Рецепт", change the numbers, save. Or ask the panel's
agent: "invent a transition as if the screen freezes over".

Firmware 2.29.0 is not released yet.

<details><summary>The words of a recipe · Слова рецепта</summary>

{words}

</details>

"""
    starts = {n: (en, ru) for n, en, ru in FAMILY}; starts[all_[0]["name"]] = starts.pop("dragon"); cell = []
    def flush():
        nonlocal t
        for i in range(0, len(cell), 3):
            row = cell[i:i + 3] + [("", "")] * (3 - len(cell[i:i + 3]))
            t += "| " + " | ".join(c[0] for c in row) + " |\n" + ("|---|---|---|\n" if i == 0 else "") + "| " + " | ".join(c[1] for c in row) + " |\n"
        cell.clear()
    for r in all_:
        if r["name"] in starts: flush(); t += f"\n## {starts[r['name']][0]} · {starts[r['name']][1]}\n\n"
        cell.append((f"![{r['name']}](preview/{r['name']}.webp)", f"[`{r['name']}`]({r['name']}.json)<br>{r['ru']}"))
    flush(); (out / "README.md").write_text(t, encoding="utf-8"); return all_
def main():
    a = sys.argv[1:]
    if len(a) == 2 and a[0] == "build": print(len(build(a[1])), "built"); return
    if not a or a[0] != "publish": sys.exit(__doc__)
    extra = [json.loads(pathlib.Path(a[a.index("--add") + 1]).read_text(encoding="utf-8"))] if "--add" in a else []; dry = "--dry-run" in a
    git = lambda cwd, *x: subprocess.run(["git", "-C", str(cwd), *x], check=True, capture_output=True, text=True).stdout.strip()
    git(R, "fetch", "-q", "origin", "main")
    with tempfile.TemporaryDirectory() as t:
        wt = pathlib.Path(t) / "wt"; git(R, "worktree", "add", "-q", "--detach", wt, "origin/main")
        try:
            g = wt / "gallery/transitions"
            mine = {r["name"] for r in book() + extra}                       # what others added stays
            others = [json.loads(p.read_text(encoding="utf-8")) for p in sorted(g.glob("*.json")) if p.name != "index.json" and p.stem not in mine] if g.exists() else []
            n = len(build(g, others + extra)); r = wt / "gallery/README.md"; x = r.read_text(encoding="utf-8")
            if "transitions/README.md" not in x: r.write_text(x.replace("\n---\n", f"\n**How one screen turns into the next** has a gallery of its own: [transitions](transitions/README.md).\n\n---\n", 1), encoding="utf-8")
            git(wt, "add", "gallery/transitions", "gallery/README.md"); st = git(wt, "status", "--short"); bad = [l for l in st.splitlines() if " gallery/" not in l]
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
