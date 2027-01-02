#!/usr/bin/env python3
"""The SDK the agent is told about (chapters 11.1-11.4 of src/agent/panel/PANEL.md) against the one the firmware has
(src/lua/lua_px.cpp): no function missing, none invented. And its example runs, whole, on the
firmware's own Lua under the panel's limits. An optional argument is a PNG to draw the example to."""
import pathlib, re, subprocess, sys, tempfile

ROOT = pathlib.Path(__file__).resolve().parents[3]
text = (ROOT / "src/agent/panel/PANEL.md").read_text(encoding="utf-8")
sdk = text[text.index("## 11.1 "):text.index("## 11.5 ")]
cpp = (ROOT / "src/lua/lua_px.cpp").read_text(encoding="utf-8")
has = {"px." + n for n in re.findall(r'\{"(\w+)", l_(?!snd)\w+\}', cpp)} | {"snd." + n for n in re.findall(r'\{"(\w+)", l_snd\w+\}', cpp)}
told = set(re.findall(r"\b((?:px|snd)\.\w+)", sdk))
if has - told or told - has:
    sys.exit(f"sdk_check: not told {sorted(has - told)}, invented {sorted(told - has)}")
# And every option a function reads from its table, every kind it knows, every field it gives
OWN = {"O2", "demo"}                                                # the compiler's
opts = {}
for f in [ROOT / "src/lua/lua_px.cpp", *sorted((ROOT / "src/lua").glob("px_*.h"))]:
    for n in re.findall(r'(?:getfield|setfield|opt\w*|num\w*|field\w*|integer\w*|flag\w*|str\w*|get\w*|req\w*|has\w*)\s*\([^()"]*"([A-Za-z]\w*)"', f.read_text(encoding="utf-8")):
        opts.setdefault(n, f.name)
for lst in re.findall(r'pxu_kinds\[\] = \{([^}]*)\}', (ROOT / "src/lua/px_remap.h").read_text(encoding="utf-8")):
    opts.update({n: "px_remap.h" for n in re.findall(r'"(\w+)"', lst)})
untold = sorted(f"{n} ({f})" for n, f in opts.items() if n not in OWN and not re.search(rf"(?<![A-Za-z_]){n}(?![A-Za-z_])", sdk))
if len(opts) < 90 or untold:
    sys.exit(f"sdk_check: options not told: {untold}, {len(opts)} read")
# The tables of the panel's own data, told in 11.7
tables = {"radar": "src/link/room_radar.cpp", "sky": "src/sky/sky_lua.cpp", "presence": "src/presence/presence_lua.cpp", "P": "src/panel_lua/panel_lua.cpp", "media": "src/media/media_lua.cpp"}      # P: the global `panel`
life = text[text.index("## 11.7 "):text.index("## 11.8 ")]
for tab, src in tables.items():
    bound = set(re.findall(r'\{"(\w+)", l_\w+\}', (ROOT / src).read_text(encoding="utf-8"))); named = set(re.findall(rf"\b{tab}\.(\w+)", text if tab == "media" else life))      # media: told in 10.16, with its player
    if not bound or bound != named:
        sys.exit(f"sdk_check: {tab}: not told {sorted(bound - named)}, invented {sorted(named - bound)}")
fields = set(re.findall(r'"(\w+)"', "".join(re.findall(r'(?:str|num|setfield)\(L, (?:-2, )?"\w+"', (ROOT / tables["sky"]).read_text(encoding="utf-8")))))
if [f for f in sorted(fields) if not re.search(rf"\b{f}\b", life)]:
    sys.exit(f"sdk_check: sky.planes(): not told {[f for f in sorted(fields) if not re.search(rf'{chr(92)}b{f}{chr(92)}b', life)]}")
# panel.get: every topic, and every field a topic is built with
src = (ROOT / tables["P"]).read_text(encoding="utf-8")
topics = re.findall(r'"(\w+)"', src[src.index("kTopic[TOPICS + 1]"):].split(";")[0])
body = src[src.index("bool build("):src.index("void post(")] + (ROOT / "src/agent/errands.cpp").read_text(encoding="utf-8").split("void errandsNext(")[1].split("void errandsBrief(")[0]
given = set(topics) | set(re.findall(r'\b[ox]\["(\w+)"\]', body)) | set(re.findall(r'put\(o, "(\w+)"', body)) | set(re.findall(r'clockOf\(x, "(\w+)"', body)) | {n for c in re.findall(r"\{((?:\"\w+\"(?:, )?)+)\}", body) for n in re.findall(r'"(\w+)"', c)}
untold = sorted(n for n in given if not re.search(rf"(?<![A-Za-z_]){n}(?![A-Za-z_])", life))
if len(topics) != 8 or len(given) < 45 or untold:
    sys.exit(f"sdk_check: panel.get: not told {untold}, {len(topics)} topics, {len(given)} fields")
tools = (ROOT / "src/agent/panel/panel_tools.cpp").read_text(encoding="utf-8")
shim = "".join(re.findall(r'^    "(.*)"', tools[tools.index("SHIM[]"):tools.index("static bool t_draw")], re.M))
lua = "PERIOD=8 FPS=20 " + shim + sdk[sdk.index("\n", sdk.index("EXAMPLE")) + 1:] + "\n"
with tempfile.TemporaryDirectory() as d:
    f = pathlib.Path(d) / "example.lua"
    f.write_text(lua, encoding="utf-8")
    r = subprocess.run([sys.executable, str(ROOT / "tools/claude_agent/host/scene_try.py"), str(f), *sys.argv[1:2]],
                       capture_output=True, text=True)
print(f"sdk_check: {len(has)} functions, {len(opts)} options, {len(tables)} tables, example {r.stdout.strip()}")
sys.exit(not r.stdout.startswith("OK"))
