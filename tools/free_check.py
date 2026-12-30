#!/usr/bin/env python3
"""Everything that can be tested for free, in one run, with a report at the end.

Free means: no question to Claude, no key, no paid service. The checks are the
ones the repository already has - host tests of the firmware's own code, the
Home Assistant bridges against stand-ins, the portal's scripts without a
browser, the guides against the code - run one after another, timed, and
written up. With --panel it also looks at a live panel, and only looks: GET
requests, nothing changed, no PIN, no music started, no page switched.

    python3 tools/free_check.py                      # the host checks, report in reports/
    python3 tools/free_check.py --panel 192.168.1.50 # and a look at that panel
    python3 tools/free_check.py --list               # what it would run
    python3 tools/free_check.py --only media,agent   # by part of a name
    python3 tools/free_check.py --jobs 3             # three at a time
    python3 tools/free_check.py --lang en            # the report in English
    python3 tools/free_check.py --python ~/venv/bin/python   # a Python that has the modules

A check that stops on a Python module this computer does not have (Pillow,
numpy, mcp, littlefs-python) is not a failure of the panel: it is counted as
skipped, and the report names the module to install. Without --python the
checks run with $PANEL_CHECK_PYTHON, else with ~/.panel-checks-venv/bin/python
if it is there, else with python3. To make that one:

    python3 -m venv ~/.panel-checks-venv
    ~/.panel-checks-venv/bin/pip install 'mcp<2' littlefs-python Pillow numpy

(tools/agent/mcp_server.py is written for mcp 1.x: 2.x renamed FastMCP.)

What it leaves out, and says so in the report: anything that needs a running
twin (tools/sound/twin_test.py, slim_test.py, tools/twin/flasher/check_flasher.py),
the chain with live outside data (tools/claude_agent/test/e2e.sh), anything that
changes a panel (tools/agent/health.py without --read-only), and every real
question to Claude.

The Anthropic variables are taken out of the environment of every check, so a
check cannot spend money even by mistake. Exit code 1 if anything failed.
"""
import argparse, concurrent.futures as cf, datetime, json, os, pathlib, re, subprocess, sys, time, urllib.request

ROOT = pathlib.Path(__file__).resolve().parents[1]
PAID_ENV = ("ANTHROPIC_API_KEY", "ANTHROPIC_AUTH_TOKEN", "ANTHROPIC_PROFILE", "AGENT_BASE_URL")

# (name, group, command from the repository's root, seconds allowed)
CHECKS = [
    ("agent: core, tools, guide, SDK, language", "agent", "sh tools/claude_agent/test/run_tests.sh", 900),
    ("agent tools: effect walk", "agent", "python3 tools/agent/tests/test_effect_walk.py", 120),
    ("agent tools: update flow", "agent", "python3 tools/agent/tests/test_update_flow.py", 120),
    ("agent tools: gallery publish", "agent", "python3 tools/agent/tests/test_gallery_publish.py", 180),
    ("agent tools: bring-up without HA", "agent", "python3 tools/agent/tests/test_bringup_no_ha.py", 120),
    ("media: bridge to Home Assistant", "media", "python3 -m unittest -q tools/media/appdaemon/test_matrix_media.py", 180),
    ("media: player model", "media", "python3 tools/media/check_media.py", 300),
    ("music clips: clip maker", "media", "python3 tools/oscmusic/test_clip_maker.py", 180),
    ("market: reference, app, payloads", "boards", "python3 tools/market/check_market.py", 300),
    ("market: panel side", "boards", "python3 tools/market/panel/check_market_panel.py", 300),
    ("flight board: layout", "boards", "python3 tools/fb_check.py", 120),
    ("flight board: AeroAPI", "boards", "python3 tools/flightboard/check_aero.py", 300),
    ("flight board: portal script", "boards", "python3 tools/flightboard/check_portal_js.py", 180),
    ("rail board: direct fetch", "boards", "python3 tools/railboard/check_direct.py", 300),
    ("rail board: portal script", "boards", "python3 tools/railboard/check_portal_js.py", 180),
    ("rail board: client and app", "boards", "python3 tools/railboard/check_rtt_client.py", 180),
    ("rail board: UK time", "boards", "python3 tools/railboard/check_uk_time.py", 180),
    ("climate: sensor arithmetic", "panel", "python3 tools/climate/check_climate.py", 180),
    ("climate: weather screen", "panel", "python3 tools/climate/check_weather_screen.py", 300),
    ("fonts: system font", "panel", "python3 tools/fonts/check_sysfont.py", 300),
    ("fonts: UTF-8", "panel", "python3 tools/fonts/check_utf8.py", 180),
    ("3D effects", "panel", "python3 tools/fx3d/check_fx3d.py", 300),
    ("infrared remote", "panel", "python3 tools/ir/check_ir.py", 180),
    ("presence radar", "panel", "python3 tools/presence/check_presence.py", 180),
    ("Sense image", "panel", "sh tools/link/sense_image_test.sh", 180),
    ("uploaded scripts: the checks", "panel", "python3 tools/luasim/store_test.py", 300),
    ("log ring", "system", "python3 tools/dbglog/check_dbg_ring.py", 120),
    ("network broker queue", "system", "python3 tools/netbroker/check_nb.py", 120),
    ("portal: back-off rule", "system", "python3 tools/webheap/check_web_heap.py", 120),
    ("portal: effects card", "system", "python3 tools/web/check_effects_ui.py", 180),
    ("flash: repartition", "system", "python3 -m unittest -q tools/flash/test_repartition_32mb.py", 120),
    ("twin: sync", "system", "python3 -m unittest -q tools/twin/test_sync.py", 180),
    ("twin: engine and calibration", "system", "python3 -m unittest -q tools/twin/test_twin.py", 180),
]

LEFT_OUT = [
    ("tools/sound/twin_test.py, tools/sound/slim_test.py", "twin"),
    ("tools/twin/flasher/check_flasher.py", "twin"),
    ("tools/claude_agent/test/e2e.sh", "outside"),
    ("tools/agent/health.py", "changes"),
    ("Claude", "paid"),
]

T = {
    "ru": {
        "title": "Проверка бесплатного функционала", "when": "Когда", "commit": "Коммит", "source": "Версия в исходниках",
        "took": "Заняло", "sum": "Итог", "host": "Проверки на компьютере", "live": "Живая панель (только чтение)",
        "ok": "прошло", "fail": "не прошло", "timeout": "не уложилось во время", "warn": "замечание", "skip": "пропущено",
        "check": "Проверка", "res": "Результат", "sec": "с", "said": "Что сказано", "fails": "Что не прошло",
        "log": "Полный вывод", "left": "Что сюда не входит", "nopanel": "Панель не названа (--panel), живая часть пропущена.",
        "twin": "нужна запущенная копия панели", "outside": "ходит за живыми данными наружу",
        "changes": "без --read-only меняет яркость и страницы панели", "paid": "настоящие вопросы стоят денег",
        "nopaid": "Переменные Anthropic убраны из окружения проверок: платных запросов не было.",
        "skipped": "Что пропущено", "skipwhy": "На этом компьютере нет модуля Python, нужного проверке. Это не отказ панели; с --python можно назвать Python, где модули есть.",
        "unreach": "панель не отвечает", "all": "всего", "dirty": "есть незакоммиченные правки",
        "groups": {"agent": "Агент", "media": "Музыка", "boards": "Табло", "panel": "Панель", "system": "Система"},
    },
    "en": {
        "title": "Check of the free functions", "when": "When", "commit": "Commit", "source": "Version in the source",
        "took": "Took", "sum": "Result", "host": "Checks on this computer", "live": "Live panel (read only)",
        "ok": "passed", "fail": "failed", "timeout": "ran out of time", "warn": "note", "skip": "skipped",
        "check": "Check", "res": "Result", "sec": "s", "said": "What it said", "fails": "What failed",
        "log": "Whole output", "left": "What is not in here", "nopanel": "No panel named (--panel), the live part was skipped.",
        "twin": "needs a running twin", "outside": "fetches live outside data",
        "changes": "without --read-only it changes brightness and pages", "paid": "real questions cost money",
        "nopaid": "The Anthropic variables were taken out of the checks' environment: no paid request was made.",
        "skipped": "What was skipped", "skipwhy": "This computer lacks a Python module the check needs. Not a failure of the panel; --python names a Python that has the modules.",
        "unreach": "the panel does not answer", "all": "in all", "dirty": "there are uncommitted changes",
        "groups": {"agent": "Agent", "media": "Music", "boards": "Boards", "panel": "Panel", "system": "System"},
    },
}


def clean_env():
    env = {k: v for k, v in os.environ.items() if k not in PAID_ENV}
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    return env


def last_line(text):
    """The line a reader wants: the last one that says something."""
    lines = [l.strip() for l in text.splitlines() if l.strip()]
    return re.sub(r"\s+", " ", lines[-1])[:110].replace("|", "/") if lines else ""


def run_check(check, logs, python=None):
    name, group, cmd, limit = check
    if python and cmd.startswith("python3 "):
        cmd = '"%s" %s' % (python, cmd[8:])
    t0 = time.time()
    try:
        p = subprocess.run(cmd, shell=True, cwd=ROOT, env=clean_env(), stdin=subprocess.DEVNULL,
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=limit)
        out, state = p.stdout.decode("utf-8", "replace"), ("ok" if p.returncode == 0 else "fail")
    except subprocess.TimeoutExpired as e:
        out, state = (e.stdout or b"").decode("utf-8", "replace"), "timeout"
    need = re.search(r"ModuleNotFoundError: No module named '([\w.]+)'", out)
    said = last_line(out)
    if state == "fail" and need:
        state, said = "skip", "no Python module: " + need.group(1)
    log = logs / (re.sub(r"[^a-z0-9]+", "-", name.lower()).strip("-") + ".log")
    log.write_text("$ " + cmd + "\n" + out, encoding="utf-8")
    return {"name": name, "group": group, "cmd": cmd, "state": state, "secs": time.time() - t0,
            "said": said, "tail": "\n".join(out.splitlines()[-25:]), "log": log}


def get_json(base, path, timeout=8):
    t0 = time.time()
    with urllib.request.urlopen(base + path, timeout=timeout) as r:
        return json.loads(r.read().decode("utf-8", "replace")), time.time() - t0


def source_version():
    m = re.search(r'"(\d+\.\d+\.\d+)"', (ROOT / "src/config/config.h").read_text(errors="replace"))
    return m.group(1) if m else "?"


def look_at_panel(addr, lang):
    """Read-only: three GETs and the portal's first page. Only chosen fields reach the report."""
    ru = lang == "ru"
    base = addr if addr.startswith("http") else "http://" + addr
    rows = []

    def row(what, value, state="ok"):
        rows.append((what, str(value), state))
    try:
        info, dt = get_json(base, "/api/info")
    except Exception as e:
        row("/api/info", type(e).__name__, "fail")
        return rows
    row("Ответ /api/info" if ru else "Answer of /api/info", "%.2f %s" % (dt, "с" if ru else "s"), "ok" if dt < 3 else "warn")
    ver, src = info.get("version", "?"), source_version()
    row("Версия прошивки" if ru else "Firmware version", ver if ver == src else "%s (%s %s)" % (ver, "в исходниках" if ru else "source has", src),
        "ok" if ver == src else "warn")
    up = int(info.get("uptime", 0))
    row("Работает без перезагрузки" if ru else "Up since the last boot", "%d:%02d:%02d" % (up // 3600, up % 3600 // 60, up % 60))
    fails = info.get("allocFails", 0)
    row("Отказы в памяти" if ru else "Failed allocations", fails, "ok" if not fails else "fail")
    low = info.get("minFreeHeap")
    if low is not None:
        row("Минимум свободной внутренней памяти" if ru else "Lowest free internal memory", "%.1f KB" % (low / 1024),
            "ok" if low >= 10240 else "warn" if low >= 6144 else "fail")
    if "freeInternalHeap" in info:
        row("Свободно сейчас" if ru else "Free now", "%.1f KB" % (info["freeInternalHeap"] / 1024))
    if "rssi" in info:
        row("Wi-Fi", "%s dBm" % info["rssi"], "ok" if info["rssi"] > -75 else "warn")
    ota = (info.get("ota") or {}).get("state")
    if ota:
        row("Прошивка подтверждена" if ru else "Firmware image", ota, "ok" if ota == "valid" else "warn")
    clim = (info.get("climate") or {}).get("state")
    if clim:
        row("Датчик климата" if ru else "Climate sensor", clim, "ok" if clim == "ok" else "warn")
    for path, what in (("/api/status", "/api/status"), ("/api/media", "/api/media")):
        try:
            d, dt = get_json(base, path)
            if path == "/api/media":
                row("Музыка: плееров / избранного / плейлистов" if ru else "Music: players / favourites / playlists",
                    "%d / %d / %d" % (len((d.get("players") or {}).get("list") or []), len((d.get("favs") or {}).get("list") or []),
                                      len(d.get("mixes") or [])))
            else:
                row(what, "%.2f %s" % (dt, "с" if ru else "s"))
        except Exception as e:
            row(what, type(e).__name__, "warn")
    try:
        t0 = time.time()
        with urllib.request.urlopen(base + "/", timeout=15) as r:
            size = len(r.read())
        row("Веб-страница панели" if ru else "The portal's page", "%d B, %.2f %s" % (size, time.time() - t0, "с" if ru else "s"),
            "ok" if size > 1000 else "warn")
    except Exception as e:
        row("Веб-страница панели" if ru else "The portal's page", type(e).__name__, "warn")
    return rows


def git(*a):
    try:
        return subprocess.run(("git",) + a, cwd=ROOT, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL).stdout.decode().strip()
    except Exception:
        return ""


def write_report(path, results, panel_rows, lang, took, panel):
    t, mark = T[lang], {"ok": "✅", "fail": "❌", "timeout": "⏱", "warn": "⚠️", "skip": "➖"}
    n = {s: sum(r["state"] == s for r in results) for s in ("ok", "fail", "timeout", "skip")}
    o = ["# %s" % t["title"], ""]
    o += ["- %s: %s" % (t["when"], datetime.datetime.now().strftime("%Y-%m-%d %H:%M")),
          "- %s: `%s` %s%s" % (t["commit"], git("rev-parse", "--short", "HEAD") or "?", git("rev-parse", "--abbrev-ref", "HEAD"),
                               ", " + t["dirty"] if git("status", "--porcelain") else ""),
          "- %s: %s" % (t["source"], source_version()),
          "- %s: %d %s" % (t["took"], took, t["sec"]), ""]
    o += ["## %s" % t["sum"], "",
          "%s: %d %s %d. %s: %d, %s: %d, %s: %d." % (t["host"], n["ok"], "из" if lang == "ru" else "of", len(results),
                                                     t["fail"].capitalize(), n["fail"], t["timeout"], n["timeout"], t["skip"], n["skip"])]
    if panel_rows:
        bad = [r for r in panel_rows if r[2] != "ok"]
        o += ["%s: %d %s, %d %s." % (t["live"], len(panel_rows) - len(bad), t["ok"], len(bad), t["warn"] + "/" + t["fail"])]
    else:
        o += [t["nopanel"]]
    o += [t["nopaid"], ""]
    if panel_rows:
        o += ["## %s" % t["live"], "", "`%s`" % panel, "", "| %s | | %s |" % (t["check"], t["res"]), "|---|---|---|"]
        o += ["| %s | %s | %s |" % (w, mark.get(s, s), v) for w, v, s in panel_rows] + [""]
    o += ["## %s" % t["host"], ""]
    for g in dict.fromkeys(r["group"] for r in results):
        o += ["### %s" % t["groups"].get(g, g), "", "| %s | | %s | %s |" % (t["check"], t["sec"], t["said"]), "|---|---|---|---|"]
        o += ["| %s | %s | %.0f | %s |" % (r["name"], mark[r["state"]], r["secs"], r["said"]) for r in results if r["group"] == g] + [""]
    skipped = [r for r in results if r["state"] == "skip"]
    if skipped:
        o += ["## %s" % t["skipped"], "", t["skipwhy"], ""] + ["- %s: %s" % (r["name"], r["said"]) for r in skipped] + [""]
    bad = [r for r in results if r["state"] not in ("ok", "skip")]
    if bad:
        o += ["## %s" % t["fails"], ""]
        for r in bad:
            o += ["### %s (%s)" % (r["name"], t[r["state"]]), "", "`%s`" % r["cmd"], "", "```", r["tail"], "```", "",
                  "%s: `%s`" % (t["log"], os.path.relpath(r["log"], path.parent)), ""]
    o += ["## %s" % t["left"], ""] + ["- %s: %s" % (w, t[why]) for w, why in LEFT_OUT] + [""]
    path.write_text("\n".join(o), encoding="utf-8")


def main():
    ap = argparse.ArgumentParser(description="Everything that can be tested for free, with a report.")
    ap.add_argument("--panel", help="address of a live panel to look at, read only")
    ap.add_argument("--only", help="run the checks whose name or group has one of these, comma separated")
    ap.add_argument("--jobs", type=int, default=1, help="how many checks at a time (default 1)")
    ap.add_argument("--lang", choices=("ru", "en"), default="ru", help="language of the report (default ru)")
    ap.add_argument("--out", help="folder for the report (default reports/ in the repository)")
    ap.add_argument("--python", help="the Python to run the python3 checks with (one that has Pillow, numpy, mcp, littlefs)")
    ap.add_argument("--list", action="store_true", help="say what would run, run nothing")
    a = ap.parse_args()

    home = pathlib.Path.home() / ".panel-checks-venv/bin/python"
    python = a.python or os.environ.get("PANEL_CHECK_PYTHON") or (str(home) if home.exists() else None)
    python = python and os.path.expanduser(python)
    checks = CHECKS
    if a.only:
        want = [w.strip().lower() for w in a.only.split(",") if w.strip()]
        checks = [c for c in CHECKS if any(w in c[0].lower() or w == c[1] for w in want)]
    if a.list:
        for name, group, cmd, _ in checks:
            print("%-8s %-44s %s" % (group, name, cmd))
        return 0
    if not checks and not a.panel:
        print("nothing to run"); return 2

    stamp = datetime.datetime.now().strftime("%Y%m%d-%H%M")
    out = pathlib.Path(a.out) if a.out else ROOT / "reports"
    logs = out / ("free-check-%s-logs" % stamp)
    logs.mkdir(parents=True, exist_ok=True)
    t0, results = time.time(), []

    panel_rows = look_at_panel(a.panel, a.lang) if a.panel else []
    for w, v, s in panel_rows:
        print("%-7s %s: %s" % (s.upper(), w, v), flush=True)

    with cf.ThreadPoolExecutor(max(1, a.jobs)) as pool:
        for r in pool.map(lambda c: run_check(c, logs, python), checks):
            results.append(r)
            print("%-7s %5.0f s  %s" % (r["state"].upper(), r["secs"], r["name"]), flush=True)

    report = out / ("free-check-%s.md" % stamp)
    write_report(report, results, panel_rows, a.lang, time.time() - t0, a.panel)
    bad = sum(r["state"] in ("fail", "timeout") for r in results) + sum(s == "fail" for _, _, s in panel_rows)
    print("\n%d of %d passed, %d skipped, report: %s" % (sum(r["state"] == "ok" for r in results), len(results),
                                                         sum(r["state"] == "skip" for r in results), report))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
