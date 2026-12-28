#!/usr/bin/env python3
"""The panel's life, watched from another computer day and night, and a report of it in Markdown.

    matrix_monitor.py run       for ever: a look a minute, the report anew every ten minutes (systemd: matrix-monitor.service)
    matrix_monitor.py test start "what" | test stop    Claude tries something: that time is counted apart from the owner's own
    matrix_monitor.py report [hours]    print the report of the last 24 hours (or so many)

Reads only: /api/info, /api/sense, /api/log, /api/panel, /api/knob, /api/ir and, every two minutes, every part of the panel (rounds()), all open on the home network, and pings the panel and the router, so that a bad
network can be told from a bad panel. Everything is kept in ~/matrix-monitor:
    data/<day>.jsonl[.gz]   every look, whole            log/<day>.txt[.gz]   the panel's own log
    use/<day>.jsonl[.gz]    which screen was on, a glance every half a minute, and by whose hand
    events.jsonl            what happened                 days.jsonl           a line a day, for ever
    notes.md                words by hand, put into the report as they are
    NickoScope-Matrix-Report.md, reports/<day>.md
With the agent's PIN in the file `pin` (typed there by the owner, mode 600) the report also goes to the panel's card, /reports,
at 9, 15 and 21 h. A PIN that is refused is not tried again until the file changes. Only the standard library."""
import collections, gzip, json, os, pathlib, re, statistics, subprocess, sys, time, urllib.error, urllib.parse, urllib.request

HOME = pathlib.Path(os.environ.get("MATRIX_MONITOR", pathlib.Path.home() / "matrix-monitor"))
PANEL = os.environ.get("MATRIX_PANEL", "192.168.4.107")
NAME = "NickoScope-Matrix-Report.md"
WHY = {0: "неизвестно", 1: "включили питание", 2: "внешний сброс", 3: "перезапуск программой (обновление или команда)", 4: "крах программы", 5: "ВОЧДОГ прерываний: зависание",
       6: "ВОЧДОГ задач: зависание", 7: "другой вочдог", 8: "сон", 9: "просадка питания", 10: "SDIO"}
CALLER = {0: "погода", 1: "мировые часы", 2: "поезда", 3: "рейсы", 4: "яхты"}
STATE = {0: "нет", 1: "работает", 2: "НЕИСПРАВНО"}
TROUBLE = re.compile(r"error|fail|refus|hang|crash|abort|lost|silent|stuck|timeout|broken|no memory|watchdog|stood|FAULT|\[E\]|не ", re.I)


def get(path, timeout=12):
    t = time.time()
    b = urllib.request.urlopen("http://%s%s" % (PANEL, path), timeout=timeout)
    return b.read(), b.headers, (time.time() - t) * 1000
def js(b): return json.loads("".join(c for c in b.decode(errors="replace") if ord(c) > 31))
def ping(host, n):
    """loss in %, mean and worst in ms"""
    r = subprocess.run(["ping", "-c", str(n), "-i", "0.3", "-W", "2", host], capture_output=True, text=True).stdout
    loss = re.search(r"([\d.]+)% packet loss", r); ms = re.search(r"= [\d.]+/([\d.]+)/([\d.]+)", r)
    return [float(loss[1]) if loss else 100.0, float(ms[1]) if ms else None, float(ms[2]) if ms else None]
def gateway():
    r = subprocess.run(["ip", "route", "show", "default"], capture_output=True, text=True).stdout.split()
    return r[r.index("via") + 1] if "via" in r else None
def put(name, o):
    with open(HOME / name, "a", encoding="utf-8") as f: f.write(json.dumps(o, ensure_ascii=False, separators=(",", ":")) + "\n")
def lines(folder, ext, since):
    """the days from `since` on, packed or not"""
    for f in sorted((HOME / folder).glob("*" + ext + "*")):
        if f.name[:10] < time.strftime("%Y-%m-%d", time.localtime(since)): continue
        with (gzip.open if f.suffix == ".gz" else open)(f, "rt", encoding="utf-8", errors="replace") as h: yield from h


class Watch:
    def __init__(self):
        try: self.s = json.loads((HOME / "state.json").read_text())
        except (OSError, ValueError): self.s = {"seq": 0, "last": None, "bad": 0, "badSince": 0}
        self.gw = gateway(); self.sense = None; self.n = 0

    def event(self, kind, text, t=None): put("events.jsonl", {"t": int(t or time.time()), "k": kind, "x": text}); print(time.strftime("%F %T"), kind, text, flush=True)

    def look(self):
        t = time.time(); row = {"t": int(t), "ping": ping(PANEL, 5), "gw": ping(self.gw, 3) if self.gw else None}
        try:
            b, _, ms = get("/api/info"); d = js(b); row["ms"] = round(ms); row["info"] = d
            if self.s["bad"]:
                self.event("back", "панель снова отвечает, молчала %d мин %d с (%d опросов)" % (*divmod(int(t - self.s["badSince"]), 60), self.s["bad"])); self.s["bad"] = 0
            self.compare(self.s["last"], d, t); self.log(d)
            self.s["last"] = {k: d.get(k) for k in ("version", "uptime", "resetReason", "allocFails", "allocFailTask", "webRefused", "linkRecoveries", "lastHang", "wifi", "ota")}
            self.s["last"].update(at=t, link={k: d.get("link", {}).get(k) for k in ("up", "fw", "xiaoUpS", "downs", "bad")}, nb=d.get("netBroker", {}), crash=d.get("lastCrash", {}).get("bootTime"))
        except Exception as e:                       # whatever it is, it is what the panel did
            row["err"] = "%s %s" % (type(e).__name__, str(e)[:80])
            if not self.s["bad"]: self.s["badSince"] = t
            self.s["bad"] += 1
            if self.s["bad"] == 2: self.event("silent", "панель не отвечает: %s; пинг панели: потеряно %d%%, роутера: %s" % (row["err"], row["ping"][0], "потеряно %d%%" % row["gw"][0] if row["gw"] else "?"), self.s["badSince"])
        if self.n % 5 == 0 and "info" in row:
            try: row["parts"] = p = {x["name"]: [x["state"], x["note"]] for x in js(get("/api/sense")[0]).get("parts", [])}
            except Exception: p = None
            if p and self.sense:
                for k, (st, note) in p.items():
                    was = self.sense.get(k, [None])[0]
                    if was is not None and was != st: self.event("part", "часть Sense «%s»: %s → %s %s" % (k, STATE.get(was, was), STATE.get(st, st), note))
            self.sense = p or self.sense
        self.n += 1
        put("data/%s.jsonl" % time.strftime("%Y-%m-%d", time.localtime(t)), row)
        (HOME / "state.json").write_text(json.dumps(self.s))

    def compare(self, a, d, t):
        if not a: return self.event("start", "наблюдение началось: прошивка %s, работает %d мин" % (d["version"], d["uptime"] // 60))
        fresh = d["uptime"] < a["uptime"]
        if d["version"] != a["version"]: self.event("firmware", "прошивка %s → %s" % (a["version"], d["version"]))
        if fresh:
            why = d.get("resetReason"); self.event("restart", "панель перезапустилась: %s; до этого работала %.1f ч%s" % (WHY.get(why, why), (a["uptime"] + (t - a["at"]) - d["uptime"]) / 3600, "; " + d["lastHang"] if d.get("lastHang") else ""), t - d["uptime"])
            c = d.get("lastCrash", {})
            if c.get("thisBoot"): self.event("crash", "крах: задача %s, %s, адреса %s" % (c.get("task"), c.get("causeName"), " ".join(c.get("backtrace", [])[:10])))
            a = dict(a, allocFails=0, webRefused=0, linkRecoveries=0, link=dict(a["link"], downs=0), nb={}, wifi=None)
        l, la = d.get("link", {}), a.get("link", {})
        if la.get("fw") and l.get("fw") and l["fw"] != la["fw"]: self.event("firmware", "Sense %s → %s" % (la["fw"], l["fw"]))
        if l.get("xiaoUpS") is not None and la.get("xiaoUpS") is not None and l["xiaoUpS"] + 5 < la["xiaoUpS"]: self.event("sense", "Sense перезапустился, работал %.1f ч" % (la["xiaoUpS"] / 3600))
        if la.get("up") and not l.get("up"): self.event("sense", "Sense пропал с провода")
        if (l.get("downs") or 0) > (la.get("downs") or 0): self.event("sense", "провод к Sense обрывался: %d" % (l["downs"] - (la.get("downs") or 0)))
        for k, x in (("allocFails", "отказы внутренней памяти"), ("linkRecoveries", "Wi-Fi панели перезапускался сам")):
            if (d.get(k) or 0) > (a.get(k) or 0): self.event("memory" if k[0] == "a" else "wifi", "%s: +%d%s" % (x, d[k] - (a.get(k) or 0), " (задача %s, %s Б)" % (d.get("allocFailTask"), d.get("allocFailBytes")) if k[0] == "a" else ""))
        w, wa = d.get("wifi"), a.get("wifi")
        if w and wa:
            if w["ap"] != wa["ap"]: self.event("wifi", "точка доступа %s (канал %s) → %s (канал %s)" % (wa["ap"], wa["channel"], w["ap"], w["channel"]))
            if w["drops"] > wa["drops"]: self.event("wifi", "обрывы Wi-Fi: +%d, код причины %s" % (w["drops"] - wa["drops"], w["dropWhy"]))

    def rounds(self, whole=True):
        """Every part that can be judged by reading alone, every other minute; whole: the heavy ones too, once in ten. Bad twice running: an event; well again: another."""
        J = lambda p: js(get(p)[0]); s = self.__dict__.setdefault("ck", {"seen": {}, "old": {}}); old = s["old"]; R = []
        def check(name, *what):
            """what: functions giving (good?, words); a question that is not answered is bad too"""
            for w in what:
                try: good, words = w()
                except Exception as e: good, words = False, "не отвечает: " + type(e).__name__
                R.append((name, bool(good), str(words))); time.sleep(.5)
        def least(key, n):                              # must not grow less than it has been
            most = max(n, old.get(key, 0)); old[key] = most; return n >= most, "%d" % n + ("" if n >= most else ", было %d" % most)
        def grows(key, n, most):                        # may not grow faster than so many in a round
            was = old.get(key, n); old[key] = n; return n - was <= most, "с прошлой проверки +%d" % max(0, n - was)
        def clock():
            d = J("/api/worldclock")["utc"] - time.time(); return abs(d) < 6, "расхождение %d с" % round(d)
        def screen():
            d = J("/api/status"); return d["displayOn"] or d["scheduledOff"] or d["forcedOff"], "горит" if d["displayOn"] else "выключен по расписанию" if d["scheduledOff"] else "выключен рукой" if d["forcedOff"] else "ПОГАС"
        def pages():
            p = J("/api/panel"); return least("pages", len(p["pages"]))
        def card():
            c = J("/api/clips")["card"]; return c["mounted"] and c["freeKB"] > 500000, "свободно %.1f ГБ" % (c["freeKB"] / 1048576) if c["mounted"] else "не подключена"
        def sound():
            d = J("/api/sound")["state"]; old["snd"] = d; return not d["codecMissing"], "микросхема отвечает" if not d["codecMissing"] else "микросхема не отвечает"
        def bank(): return old["snd"].get("recorded"), "в памяти" if old["snd"].get("recorded") else "нет, тембры считаются"
        def gaps(): return grows("gaps", old["snd"].get("gaps") or 0, 20)
        def ma():
            m = old["snd"].get("ma") or {}; return m.get("up") or not m.get("on"), "на связи" if m.get("up") else "выключен" if not m.get("on") else "нет связи"
        def agent():
            a = J("/api/agent"); bad = [x for x, k in (("нет ключа", "key"), ("нет PIN", "pin"), ("не загружен", "loaded")) if not a.get(k)]
            return not bad, ", ".join(bad) or "готов, вопросов сегодня %s из %s, $%.2f" % (a["asks"], a["asksMax"], a["usd"])
        def bridge(p):
            def one(): d = J(p); return d["bridge"] == "online", "мост " + ("на связи" if d["bridge"] == "online" else str(d["bridge"]))
            return one
        def fails(p):
            def one(): d = J(p)["direct"]; g, w = grows(p, d["fails"], 3); return g and d["built"], "отказов " + w
            return one
        def home():
            d = J("/api/home"); b, c = d["bus"], d["climate"]; old["clim"] = c; return b["up"] or not b["set"], "MQTT на связи" if b["up"] else "MQTT нет связи"
        def climate():
            c = old["clim"]; return c.get("there"), "%s °C, %s %%" % (c.get("t"), c.get("rh")) if c.get("there") else "датчик не отвечает"
        def ir(): d = J("/api/ir"); return d["receiver"] == "listening" or not d["enabled"], d["receiver"]
        def lua(): return least("lua", len(J("/api/lua")["effects"]))
        def transit(): return least("transit", len(J("/api/transit")["list"]))
        def sites():
            bad = []
            for u in ("/", "/agent", "/sound", "/sd", "/tasks", "/links", "/transit", "/home", "/sense"):
                try:
                    if len(get(u)[0]) < 500: bad.append(u)
                except Exception: bad.append(u)
                time.sleep(.5)
            return not bad, "все 9 открываются" if not bad else "не открываются: " + " ".join(bad)
        check("Часы: точное время", clock); check("Экран", screen); check("Страниц на панели", pages); check("SD-карта", card)
        check("Звук", sound); check("Живые инструменты", bank); check("Разрывы звука", gaps); check("Music Assistant", ma); check("Агент", agent)
        check("Биржа", bridge("/api/market")); check("Медиаплеер", bridge("/api/media")); check("Поезда", fails("/api/railboard")); check("Рейсы", fails("/api/flightboard"))
        check("Яхты", lambda: (J("/api/yachtradar")["keyPresent"], "ключ на месте")); check("Дом и MQTT", home); check("Датчик климата", climate); check("ИК-пульт", ir)
        
        if whole: check("Экраны Lua", lua); check("Смены экранов", transit); check("Страницы в браузере", sites)
        now = int(time.time()); seen = s["seen"]
        for name, good, words in R:
            c = seen.setdefault(name, {"bad": 0, "told": False, "since": now})
            if good:
                if c["told"]: self.event("check", "%s: снова в порядке (%s)" % (name, words)); c["since"] = now
                c["bad"] = 0; c["told"] = False
            else:
                c["bad"] += 1
                if c["bad"] == 1: c["first"] = now
                if c["bad"] == 2 and not c["told"]: c["told"] = True; c["since"] = c["first"]; self.event("check", "%s: НЕ В ПОРЯДКЕ, %s" % (name, words))
            c["words"] = words
        (HOME / "checks.json").write_text(json.dumps({"t": now, "rows": [[n, "НЕТ" if seen[n]["told"] else "проверяю" if seen[n]["bad"] else "да", seen[n]["words"], seen[n]["since"]] for n in seen]}, ensure_ascii=False), encoding="utf-8")

    def night(self):
        """The night's clock and the instruments: twice the panel stood all night on another page (27 and 28 Dec 2026)."""
        n = js(get("/api/night")[0]); m = time.localtime(); m = m.tm_hour * 60 + m.tm_min
        a, b = (int(x[:2]) * 60 + int(x[3:]) for x in (n["from"], n["to"])); inside = n["on"] and (a <= m < b if a < b else m >= a or m < b)
        s = self.__dict__.setdefault("nt", {"off": None, "told": False, "was": None, "rec": None, "recOff": 0})
        if inside and not n["now"]:
            s["off"] = s["off"] or time.time()
            if time.time() - s["off"] > 420 and not s["told"]:
                k = js(get("/api/knob")[0]).get("stats", {}); p = js(get("/api/panel")[0]).get("now", {}); touched = (k.get("agoMs") or 0) / 60000
                if touched > 6: s["told"] = True; self.event("night", "ночных часов нет уже %d мин, на экране %s, ручку не трогали %d мин" % ((time.time() - s["off"]) / 60, p.get("name"), touched))
        else:
            if s["told"]: self.event("night", "ночные часы вернулись" if inside else "ночь кончилась, часы так и не вернулись")
            s["off"] = None; s["told"] = False
        if s["was"] is not None and n["now"] != s["was"] and abs((m - (a if n["now"] else b) + 720) % 1440 - 720) <= 3: self.event("night", "ночные часы на экране" if n["now"] else "утро: ночные часы ушли с экрана")
        s["was"] = n["now"]
        rec = js(get("/api/sound")[0])["state"].get("recorded"); s["recOff"] = 0 if rec else s["recOff"] + 1
        if s["recOff"] == 3: self.event("sound", "живых инструментов в памяти панели нет: синтезатор считает тембры сам")
        if rec and s["rec"] is False: self.event("sound", "живые инструменты снова в памяти панели")
        if rec or s["recOff"] >= 3: s["rec"] = bool(rec)

    def use(self):
        """Which screen, and who put it there: the knob and the remote have counters, the carousel waits (holdS) after any hand."""
        t = time.time()
        try: d = js(get("/api/panel")[0]); k = js(get("/api/knob")[0]).get("stats", {}); i = js(get("/api/ir")[0])
        except Exception: return
        n, c = d["now"], d.get("carousel", {}); knob = sum(k.get(x) or 0 for x in ("cw", "ccw", "click", "long")); ir = i.get("frames") or 0; u = self.s.get("use") or {}
        by = "ручка" if u and knob > u["knob"] else "пульт" if u and ir > u["ir"] else None
        if u and not by and n["name"] != u["name"]: by = "карусель" if c.get("enabled") and not c.get("holdS") else "портал, агент или команда"
        test = (HOME / "testing").read_text(encoding="utf-8") if (HOME / "testing").exists() else ""
        o = {"t": int(t), "s": "часы: " + n.get("styleName", "?") if n["key"] == "clock" else n["name"], "mode": n.get("mode"), "off": bool(n.get("off")), "hand": bool(n.get("entered") or c.get("holdS"))}
        if by and (n["name"] != u.get("name") or by in ("ручка", "пульт")): o["by"] = by; o["new"] = n["name"] != u.get("name")
        if test: o["test"] = test
        put("use/%s.jsonl" % time.strftime("%Y-%m-%d", time.localtime(t)), o); self.s["use"] = {"knob": knob, "ir": ir, "name": n["name"]}

    def log(self, d):
        if d.get("logSeq", 0) < self.s["seq"]: self.s["seq"] = 0
        out = []
        for _ in range(40):
            b, h, _ = get("/api/log?since=%d" % self.s["seq"])
            if not b: break
            start = int(h.get("X-Log-From", self.s["seq"]))
            if start > self.s["seq"] and self.s["seq"]: out.append("\n… пропущено %d байт\n" % (start - self.s["seq"]))
            out.append(b.decode(errors="replace")); self.s["seq"] = start + len(b)
        if out:
            now = time.localtime(); text = self.s.get("tail", "") + "".join(out); cut = text.rfind("\n") + 1; self.s["tail"] = text[cut:][:500]
            with open(HOME / "log" / time.strftime("%Y-%m-%d.txt", now), "a", encoding="utf-8") as f: f.writelines(time.strftime("%s\t", now) + x + "\n" for x in text[:cut].split("\n") if x.strip())


# ---------------------------------------------------------------- the report
def table(head, rows): return "\n".join(["| " + " | ".join(head) + " |", "|" + "---|" * len(head)] + ["| " + " | ".join(str(c) for c in r) + " |" for r in rows]) + "\n"
def low(v): v = [x for x in v if x is not None]; return min(v) if v else "–"
def top(v): v = [x for x in v if x is not None]; return max(v) if v else "–"
def mean(v, d=0): v = [x for x in v if x is not None]; return round(statistics.fmean(v), d) if v and d else round(statistics.fmean(v)) if v else "–"
def grown(rows, *path):
    """how much a counter grew, restarts and all"""
    n, was = 0, None
    for r in rows:
        v = r.get("info")
        for p in path: v = v.get(p) if isinstance(v, dict) else None
        if v is None: continue
        if was is not None: n += v - was if v >= was else v
        was = v
    return n


def summary(rows, ev):
    ok = [r["info"] for r in rows if "info" in r]
    return {"looks": len(rows), "answered": round(100 * len(ok) / len(rows), 2) if rows else 0, "restarts": sum(e["k"] == "restart" for e in ev), "hangs": sum(e["k"] == "restart" and "ВОЧДОГ" in e["x"] for e in ev),
            "crashes": sum(e["k"] == "crash" for e in ev), "senseRestarts": sum("Sense перезапустился" in e["x"] for e in ev), "refusals": grown(rows, "allocFails"), "dmaMin": low([i.get("dmaMin") for i in ok]), "dmaMean": mean([i.get("dmaFree") for i in ok]),
            "rssi": mean([i.get("rssi") for i in ok]), "pingLoss": mean([r["ping"][0] for r in rows], 1), "pingMs": mean([r["ping"][1] for r in rows]), "gwLoss": mean([r["gw"][0] for r in rows if r.get("gw")], 1),
            "wifiDrops": grown(rows, "wifi", "drops"), "wifiMoves": grown(rows, "wifi", "moves"), "netServed": grown(rows, "netBroker", "served"), "netFailed": grown(rows, "netBroker", "failed"), "versions": list(dict.fromkeys(i.get("version") for i in ok))}


def used(since, now, ev, clock):
    U = [u for u in (json.loads(l) for l in lines("use", ".jsonl", since) if l.strip()) if since <= u["t"] <= now]
    if not U: return "## Как панелью пользовались\n\nДанных ещё нет.\n"
    mine = [u for u in U if not u.get("test")]; on = [u for u in mine if not u["off"]]; H = lambda v: "%.1f ч" % (len(v) / 120)
    screens = collections.Counter(u["s"] for u in on); hand = collections.Counter(u["s"] for u in on if u["hand"]); chosen = collections.Counter(u["s"] for u in mine if u.get("new") and u.get("by") in ("ручка", "пульт", "портал, агент или команда")); by = collections.Counter(u["by"] for u in mine if u.get("by"))
    o = "## Как панелью пользовались\n\nВзгляд раз в полминуты: короткое показывается приблизительно. Мои испытания сюда не входят, они отдельной строкой.\n\n"
    o += table(["Показатель", "Значение"], [["Экран светился", H(on)], ["Экран был выключен", H([u for u in mine if u["off"]])], ["Выбирали руками", H([u for u in on if u["hand"]])], ["Шло само", H([u for u in on if not u["hand"]])],
        ["Кто менял", ", ".join("%s: %d" % x for x in by.most_common()) or "–"], ["Испытания Claude", H([u for u in U if u.get("test")])], ["Обновления прошивок", sum(e["k"] == "firmware" for e in ev)]])
    o += "\n### Экраны, которые показывались дольше всего\n\n" + table(["Экран", "Минут", "Из них выбран руками, мин", "Раз выбрали"], [[s, round(n / 2), round(hand[s] / 2), chosen[s] or "–"] for s, n in screens.most_common(20)])
    fav = [s for s, _ in chosen.most_common(8)]
    if fav: o += "\nЧаще всего выбирали сами: " + ", ".join("%s (%d)" % (s, chosen[s]) for s in fav) + ".\n"
    T = [e for e in ev if e["k"] == "test"]
    if T: o += "\n### Испытания Claude\n\n" + "\n".join("- %s %s" % (clock(e["t"]), e["x"]) for e in T) + "\n"
    return o


def report(hours=24, now=None):
    now = now or time.time(); since = now - hours * 3600; load = lambda it: [x for x in (json.loads(l) for l in it if l.strip()) if since <= x["t"] <= now]
    rows = load(lines("data", ".jsonl", since)); f = HOME / "events.jsonl"; ev = load(open(f, encoding="utf-8")) if f.exists() else []
    if not rows: return "# NickoScope-Matrix: отчёт\n\nДанных ещё нет.\n"
    ok = [r for r in rows if "info" in r]; S = summary(rows, ev); clock = lambda t: time.strftime("%d.%m %H:%M", time.localtime(t)); o = []
    o.append("# NickoScope-Matrix: отчёт за %d ч\n\nПериод: %s – %s. Собрано на %s, опрос раз в минуту. Опросов %d.\n" % (hours, clock(rows[0]["t"]), clock(rows[-1]["t"]), os.uname().nodename, len(rows)))
    warn = []
    for bad, text in ((S["hangs"], "зависаний с вочдогом: %s" % S["hangs"]), (S["crashes"], "крахов: %s" % S["crashes"]), (S["answered"] < 99, "панель отвечала только на %s%% опросов" % S["answered"]), (S["refusals"], "отказов внутренней памяти: %s" % S["refusals"]),
                      (isinstance(S["dmaMin"], int) and S["dmaMin"] < 2000, "свободной памяти для Wi-Fi оставалось всего %s Б" % S["dmaMin"]), (S["wifiDrops"], "обрывов Wi-Fi: %s" % S["wifiDrops"]), (S["senseRestarts"], "перезапусков Sense: %s" % S["senseRestarts"]),
                      (S["netServed"] and S["netFailed"] / S["netServed"] > .05, "неудачных сетевых запросов: %s из %s" % (S["netFailed"], S["netServed"])), (isinstance(S["pingLoss"], float) and S["pingLoss"] > 3, "потери пинга до панели: %s%% (до роутера %s%%)" % (S["pingLoss"], S["gwLoss"]))):
        if bad: warn.append("- **" + text + "**")
    K = None
    try: K = json.loads((HOME / "checks.json").read_text(encoding="utf-8"))
    except Exception: pass
    if K: warn += ["- **%s: %s, с %s**" % (n, w, clock(t)) for n, g, w, t in K["rows"] if g == "НЕТ"]
    o.append("## На что смотреть\n\n" + ("\n".join(warn) if warn else "Всё в порядке: ни зависаний, ни отказов, ни обрывов.") + "\n")
    last = ok[-1]["info"] if ok else {}
    up = sum(r["info"]["uptime"] < 86400 * 30 for r in ok)
    o.append("## Коротко\n\n" + table(["Показатель", "Значение"], [["Прошивки за период", " → ".join(map(str, S["versions"]))], ["Работает без перезапуска", "%.1f ч" % (last.get("uptime", 0) / 3600)], ["Отвечала", "%s%% опросов" % S["answered"]], ["Перезапусков", S["restarts"]], ["Сигнал Wi-Fi, средний", "%s дБм" % S["rssi"]],
             ["Пинг панели, средний", "%s мс, потери %s%%" % (S["pingMs"], S["pingLoss"])], ["Память для Wi-Fi", "в среднем %s Б, в худший миг %s Б" % (S["dmaMean"], S["dmaMin"])], ["Отказов памяти", S["refusals"]], ["Сетевых запросов", "%s, из них неудачных %s" % (S["netServed"], S["netFailed"])], ["Прошивка Sense", last.get("link", {}).get("fw")], ["Sense работает", "%.1f ч" % ((last.get("link", {}).get("xiaoUpS") or 0) / 3600)]]))
    if K: o.append("## Проверка всего, %s\n\n" % clock(K["t"]) + table(["Что", "В порядке", "Подробно"], [[n, g, w] for n, g, w, t in K["rows"]]))
    o.append("## События\n\n" + (table(["Когда", "Что"], [[clock(e["t"]), e["x"].replace("|", "/")] for e in ev[-150:]]) if ev else "Не было.\n"))
    H = collections.OrderedDict()
    for r in rows: H.setdefault(time.strftime("%d.%m %H", time.localtime(r["t"])), []).append(r)
    I = lambda R, k: [r["info"].get(k) for r in R if "info" in r]
    o.append("## По часам\n\n" + table(["Час", "Ответила", "Пинг мс, худший", "Потери % (роутер)", "Сигнал сред./худш.", "Память сред./худш. Б", "Отказы", "Запросы/неудачи", "Самый долгий оборот, мс"],
             [[h, "%d/%d" % (sum("info" in r for r in R), len(R)), "%s, %s" % (mean([r["ping"][1] for r in R]), mean([top([r["ping"][2]]) if r["ping"][2] else None for r in R])), "%s (%s)" % (mean([r["ping"][0] for r in R], 1), mean([r["gw"][0] for r in R if r.get("gw")], 1)),
               "%s / %s" % (mean(I(R, "rssi")), low(I(R, "rssi"))), "%s / %s" % (mean(I(R, "dmaFree")), low(I(R, "dmaFree"))), grown(R, "allocFails"), "%s/%s" % (grown(R, "netBroker", "served"), grown(R, "netBroker", "failed")), top(I(R, "loopMaxMs"))] for h, R in H.items()]))
    o.append(used(since, now, ev, clock))
    A = collections.Counter(); C = {}
    for r in ok:
        w = r["info"].get("wifi")
        if w: A[w["ap"]] += 1; C.setdefault(w["ap"], [set(), []]); C[w["ap"]][0].add(w["channel"]); C[w["ap"]][1].append(r["info"].get("rssi"))
    o.append("## Точки доступа Wi-Fi\n\n" + (table(["Точка (конец адреса)", "Канал", "Минут", "Сигнал сред./худш."], [[a, ", ".join(map(str, sorted(C[a][0]))), n, "%s / %s" % (mean(C[a][1]), low(C[a][1]))] for a, n in A.most_common()]) + "\nПереключений: %s, обрывов: %s.\n" % (S["wifiMoves"], S["wifiDrops"]) if A else "Прошивка до 2.26.0 точку доступа не называет.\n"))
    N = collections.defaultdict(list); T = collections.Counter(); first = {}; slow = collections.Counter(); ask = []
    for l in lines("log", ".txt", since):
        t, _, x = l.rstrip("\n").partition("\t")
        if not t.isdigit() or not since <= int(t) <= now: continue
        m = re.match(r"\[nb\] (\d+): code (-?\d+), (\d+) B in (\d+) ms", x)
        if m: N[int(m[1])].append(tuple(map(int, m.groups()[1:]))); continue
        m = re.match(r"\[loop\] (.+) took (\d+) ms", x)
        if m: slow[m[1]] = max(slow[m[1]], int(m[2])); continue
        if x.startswith("[agent] question"): ask.append((int(t), x))
        if TROUBLE.search(x): k = re.sub(r"\d+", "N", x)[:150]; T[k] += 1; first.setdefault(k, x[:170])
    o.append("## Службы: сетевые запросы\n\n" + (table(["Служба", "Запросов", "Удачных", "Коды неудач", "Обычно мс", "Худшее мс", "Обычно КБ"], [[CALLER.get(k, k), len(v), sum(c == 200 for c, _, _ in v), ", ".join("%s×%d" % c for c in collections.Counter(c for c, _, _ in v if c != 200).most_common(5)) or "–", round(statistics.median(m for _, _, m in v)), max(m for _, _, m in v), round(statistics.median(b for _, b, _ in v) / 1024, 1)] for k, v in sorted(N.items())]) if N else "В журнале их нет: он выключен или ещё пуст.\n"))
    if ask: o.append("### Вопросы агенту: %d\n\n" % len(ask) + "\n".join("- %s `%s`" % (clock(t), x) for t, x in ask[-20:]) + "\n")
    P = next((r["parts"] for r in reversed(ok) if r.get("parts")), None)
    if P: o.append("## Части Sense сейчас\n\n" + table(["Часть", "Состояние", "Что говорит"], [[k, STATE.get(s, s), n] for k, (s, n) in P.items()]))
    if slow: o.append("## Долгие обороты программы\n\n" + table(["Где", "Худшее, мс"], slow.most_common(12)))
    o.append("## Тревожные строки журнала панели\n\n" + (table(["Раз", "Строка (первая такая)"], [[n, "`" + first[k].replace("|", "/").replace("`", "'") + "`"] for k, n in T.most_common(30)]) if T else "Не было.\n"))
    f = HOME / "days.jsonl"
    if f.exists():
        D = [json.loads(l) for l in open(f, encoding="utf-8")][-60:]
        o.append("## По дням\n\n" + table(["День", "Прошивки", "Ответила %", "Перезапуски (зависания)", "Отказы памяти", "Память, худш. Б", "Сигнал", "Потери %", "Обрывы Wi-Fi", "Неудачи/запросы"], [[d["day"], " → ".join(map(str, d["versions"])), d["answered"], "%s (%s)" % (d["restarts"], d["hangs"]), d["refusals"], d["dmaMin"], d["rssi"], d["pingLoss"], d["wifiDrops"], "%s/%s" % (d["netFailed"], d["netServed"])] for d in D]))
    f = HOME / "notes.md"
    if f.exists(): o.append("## Заметки и выводы\n\n" + f.read_text(encoding="utf-8").strip() + "\n")
    return "\n".join(o)


def to_card(text):
    """/reports on the panel's card, in pieces of 32 KB. True: it is there."""
    f = HOME / "pin"
    if not f.exists(): return None
    mark = HOME / "pin.refused"
    if mark.exists() and mark.stat().st_mtime >= f.stat().st_mtime: return None
    pin = f.read_text().strip(); b = text.encode()
    try: urllib.request.urlopen(urllib.request.Request("http://%s/api/sd" % PANEL, json.dumps({"op": "mkdir", "path": "/reports", "pin": pin}).encode(), {"Content-Type": "application/json"}), timeout=20).read()
    except urllib.error.HTTPError as e:              # 409: it is there already
        if e.code in (401, 403, 429): mark.touch(); print("card:", e.code, flush=True); return False
    for name in (NAME, time.strftime("%Y-%m-%d.md")):
        for at in range(0, len(b), 32768):
            part = b[at:at + 32768]; body = b'--mm\r\nContent-Disposition: form-data; name="file"; filename="r"\r\nContent-Type: application/octet-stream\r\n\r\n' + part + b"\r\n--mm--\r\n"
            q = urllib.parse.urlencode({"path": "/reports/" + name, "from": at, "last": int(at + 32768 >= len(b))})
            try: urllib.request.urlopen(urllib.request.Request("http://%s/api/sd/file?%s" % (PANEL, q), body, {"X-Agent-Pin": pin, "Content-Type": "multipart/form-data; boundary=mm"}), timeout=30).read()
            except urllib.error.HTTPError as e:
                if e.code in (401, 403, 429): mark.touch()
                print("card:", e.code, e.read()[:120].decode(errors="replace"), flush=True); return False
    return True


def housekeeping(day):
    """yesterday is over: its line for ever, its files packed"""
    t0 = time.mktime(time.strptime(day, "%Y-%m-%d")); t1 = t0 + 86400 - 1
    rows = [r for r in (json.loads(l) for l in lines("data", ".jsonl", t0)) if t0 <= r["t"] <= t1]; f = HOME / "events.jsonl"
    ev = [e for e in (json.loads(l) for l in open(f, encoding="utf-8")) if t0 <= e["t"] <= t1] if f.exists() else []
    if rows: put("days.jsonl", dict(summary(rows, ev), day=day)); (HOME / "reports" / (day + ".md")).write_text(report(24, t1), encoding="utf-8")
    for g in [*(HOME / "data").glob("*.jsonl"), *(HOME / "use").glob("*.jsonl"), *(HOME / "log").glob("*.txt")]:
        if g.name[:10] <= day:
            with open(g, "rb") as a, gzip.open(str(g) + ".gz", "wb") as b: b.write(a.read())
            g.unlink()


def run():
    for d in ("data", "log", "use", "reports"): (HOME / d).mkdir(parents=True, exist_ok=True)
    w = Watch(); day = time.strftime("%Y-%m-%d"); sent = None
    while True:
        t = time.time()
        try:
            w.look(); w.use()
            try: w.night() if not w.s["bad"] else None
            except Exception as e: print(time.strftime("%F %T"), "night:", repr(e), flush=True)
            if w.n % 2 == 0 and not w.s["bad"]: w.rounds(w.n % 10 == 6)
            if w.n % 10 == 1: (HOME / NAME).write_text(report(), encoding="utf-8")
            if time.strftime("%Y-%m-%d") != day: housekeeping(day); day = time.strftime("%Y-%m-%d")
            h = time.strftime("%F %H")
            if h[-2:] in ("09", "15", "21") and h != sent and not w.s["bad"]:
                r = to_card((HOME / NAME).read_text(encoding="utf-8")); sent = h
                if r is not None: w.event("report", "отчёт на карте панели" if r else "отчёт на карту не записался")
        except Exception as e: print(time.strftime("%F %T"), "the monitor itself:", repr(e), flush=True)
        time.sleep(max(2, 30 - (time.time() - t))); w.use()
        time.sleep(max(2, 60 - (time.time() - t)))


if __name__ == "__main__":
    if sys.argv[1:2] == ["run"]: run()
    elif sys.argv[1:2] == ["report"]: print(report(float(sys.argv[2]) if len(sys.argv) > 2 else 24))
    elif sys.argv[1:3] == ["test", "start"]:
        what = " ".join(sys.argv[3:]) or "испытание"; (HOME / "testing").write_text(what, encoding="utf-8"); put("events.jsonl", {"t": int(time.time()), "k": "test", "x": "начало: " + what})
    elif sys.argv[1:3] == ["test", "stop"]:
        (HOME / "testing").unlink(missing_ok=True); put("events.jsonl", {"t": int(time.time()), "k": "test", "x": "конец испытаний"})
    elif sys.argv[1:2] == ["card"]: print(to_card(report()))
    else: sys.exit(__doc__)
