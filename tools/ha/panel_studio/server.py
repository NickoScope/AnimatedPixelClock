#!/usr/bin/env python3
"""Panel Studio: pictures and screens for the LED panel, drawn by a browser engine.

A scene is a web page written in the panel's own points (128 x 64 CSS px by default): HTML, CSS, SVG, canvas, any
typeface of the system, photographs of the library. It is drawn SCALE times finer and averaged down, which is what
gives letters and curves their soft edge on a coarse panel.

  GET  /health                 {"ok": true, ...}
  GET  /fonts                  the families there are
  POST /render                 {"html", "width", "height", "scale", "frames", "fps"} -> {"frames": [png base64, ...]}
  POST /screen                 {"name", "html", "frames", "fps", "holiday": "MM-DD HH:MM", "show": true}
                               -> the scene as a screen of the panel (a Lua file), uploaded to it
  POST /festive                the screen of the panel's page /holidays, made here: {"title", "month", "day", "hour",
                               "minute", "c1", "c2", "a1", "a2", "b1", "b2", "corner", "photo", "zoom", "panx", "pany"}
  GET  /photos                 the library;  POST /photos?name=...  (the body is the picture);  DELETE /photos/<name>
  GET  /photos/<name>          a picture of it; a scene may use it as <img src="/photos/<name>">
"""
import asyncio, base64, io, json, os, pathlib, re, time
from aiohttp import web, ClientSession, FormData
from PIL import Image
from playwright.async_api import async_playwright

APP = pathlib.Path(__file__).resolve().parent
DATA = pathlib.Path(os.environ.get("STUDIO_DATA", "/data"))
PHOTOS = DATA / "photos"
PORT = int(os.environ.get("STUDIO_PORT", "8765"))
A64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_"
NAME = re.compile(r"[a-z0-9_]{2,31}")
PHOTO = re.compile(r"[A-Za-z0-9_.-]{1,60}")
MAX_FRAMES, MAX_LUA, CHUNK = 48, 500 * 1024, 4

def options():
    try: return json.loads(pathlib.Path("/data/options.json").read_text())
    except Exception: return {}
def panel(): return os.environ.get("STUDIO_PANEL") or options().get("panel") or "http://192.168.4.107"

# Every animation of the scene is stopped and set to the time --studio-t: a frame is a still picture of that moment.
FREEZE = "<style>*,*::before,*::after{animation-play-state:paused!important;animation-delay:calc(var(--studio-t,0)*-1s)!important;transition:none!important}</style>"

class Studio:
    def __init__(self): self.pw = self.browser = None; self.lock = asyncio.Lock()
    async def start(self):
        self.pw = await async_playwright().start()
        exe = os.environ.get("STUDIO_CHROMIUM", "/usr/bin/chromium")
        self.browser = await self.pw.chromium.launch(executable_path=exe if os.path.exists(exe) else None,
                                                     args=["--no-sandbox", "--disable-gpu", "--disable-dev-shm-usage", "--font-render-hinting=none", "--force-color-profile=srgb"])
    async def page(self, w, h, scale):
        if not self.browser or not self.browser.is_connected(): await self.start()
        ctx = await self.browser.new_context(viewport={"width": w, "height": h}, device_scale_factor=scale)
        return ctx, await ctx.new_page()
    async def render(self, html, w=128, h=64, scale=8, frames=1, fps=10):
        """Once more with a fresh engine, if the first try did not answer: its first picture after a start sometimes does not come."""
        async with self.lock:
            try: return await self._render(html, w, h, scale, frames, fps)
            except Exception as e:
                print("render: again with a fresh engine after", repr(e)[:120], flush=True)
                try: await self.browser.close()
                except Exception: pass
                await self.start()
                return await self._render(html, w, h, scale, frames, fps)
    async def _render(self, html, w, h, scale, frames, fps):
        """The scene's frames as PIL images, w x h. A frame k is the page at the time k/fps: its CSS animations are held
        at that moment (FREEZE), and window.frame(t, k), if the scene has one, is called first."""
        if True:
            out, errs = [], []
            # The engine in a container stops answering after some seven captures of one page (seen 1 Jan 2027, static
            # scenes too), so a page gives CHUNK pictures and the next ones come from a fresh one.
            for k0 in range(0, frames, CHUNK):
                ctx, p = await self.page(w, h, scale)
                try:
                    p.on("pageerror", lambda e: errs.append(str(e)) if str(e) not in errs else None)
                    await self._set(p, html, w, h)
                    await p.evaluate("document.fonts.ready")
                    cdp = await ctx.new_cdp_session(p)
                    for k in range(k0, min(frames, k0 + CHUNK)):
                        t = k / fps
                        await p.evaluate("([t,k])=>{document.documentElement.style.setProperty('--studio-t',t);if(typeof window.frame=='function')window.frame(t,k)}", [t, k])
                        shot = await asyncio.wait_for(cdp.send("Page.captureScreenshot", {"format": "png", "clip": {"x": 0, "y": 0, "width": w, "height": h, "scale": 1}}), 25)
                        out.append(Image.open(io.BytesIO(base64.b64decode(shot["data"]))).convert("RGB").resize((w, h), Image.BOX))
                finally:
                    await ctx.close()
            return out, errs
    async def _set(self, p, html, w, h):
        doc = html if "<html" in html.lower() else ("<!doctype html><html><head><meta charset='utf-8'><style>html,body{margin:0;width:%dpx;height:%dpx;overflow:hidden;background:#000}</style></head><body>%s</body></html>" % (w, h, html))
        doc = doc.replace("</body>", FREEZE + "</body>", 1) if "</body>" in doc else doc + FREEZE
        await p.goto("http://127.0.0.1:%d/blank" % PORT)            # so that /photos/... of the library resolves
        await p.set_content(doc, wait_until="load")
    async def festive(self, q):
        """The panel's own page /holidays, run here: the same drawing, so the same screen."""
        async with self.lock:
            ctx, p = await self.page(900, 1400, 1)
            try:
                await p.goto("http://127.0.0.1:%d/festive.html" % PORT, wait_until="load")
                return await p.evaluate("""async q=>{
                    const set=(i,v)=>{if(v!=null)document.getElementById(i).value=v};
                    set('who',q.title);set('day',q.day);set('mon',q.month);set('at',String(q.hour??10).padStart(2,'0')+':'+String(q.minute??0).padStart(2,'0'));
                    for(const k of['c1','c2','a1','a2','b1','b2'])set(k,q[k]);
                    const c=({'bottom-right':0,'bottom-left':1,'top-right':2,'top-left':3})[q.corner||'bottom-right']??0;right=c%2==0;top_=c>1;
                    if(q.photo){const i=new Image();i.src='/photos/'+q.photo;await i.decode();img=i;zoom=q.zoom||1;panX=q.panx??.5;panY=q.pany??.35}
                    paint();return{name:stem(),lua:file()}}""", q)
            finally:
                await ctx.close()

S = Studio()

def e24(px): r, g, b = px; n = r << 16 | g << 8 | b; return A64[n >> 18] + A64[n >> 12 & 63] + A64[n >> 6 & 63] + A64[n & 63]
def rows(name, im, box=None):
    x0, y0, x1, y1 = box or (0, 0, im.width, im.height)
    px = im.load()
    return "local %s = {\n%s}\n" % (name, "".join('  "' + "".join(e24(px[x, y]) for x in range(x0, x1)) + '",\n' for y in range(y0, y1)))
def diff_box(a, b):
    pa, pb = a.load(), b.load(); xs, ys = [], []
    for y in range(a.height):
        for x in range(a.width):
            if pa[x, y] != pb[x, y]: xs.append(x); ys.append(y)
    return (min(xs), min(ys), max(xs) + 1, max(ys) + 1) if xs else None

def lua_of(frames, fps, holiday=None, title=""):
    """A screen: the first picture whole, every later one as the patch that differs from the one before it."""
    head = "-- @upload-only\n" + ("-- @holiday %s\n" % holiday if holiday else "") + "-- %s\n-- Drawn by Panel Studio: a scene of a browser engine, averaged down to the panel.\n\nPERIOD = %s\nFPS = %d\n\n" % (
        title.replace("\n", " ")[:80] or "a picture", max(1.0, round(len(frames) / fps, 2)), fps if len(frames) > 1 else 2)
    body = rows("F1", frames[0])
    patches = []
    for k in range(1, len(frames) + (1 if len(frames) > 1 else 0)):
        a, b = frames[k - 1], frames[k % len(frames)]              # the last patch leads back to the first picture
        box = diff_box(a, b)
        if box: body += rows("P%d" % k, b, box)
        patches.append((k, box))
    body += "local PATCH = {%s}\n" % ", ".join("{P%d, %d, %d, %d}" % (k, b[0], b[1], b[2] - b[0]) if b else "false" for k, b in patches)
    return head + body + (APP / "screen.lua").read_text(encoding="utf-8")

async def to_panel(name, lua, show, to=None):
    """to: the panel that asked (its own address), else the one of the options."""
    base = to or panel()
    data = lua.encode()
    async with ClientSession() as s:
        f = FormData(); f.add_field("script", data, filename=name + ".lua", content_type="text/plain")
        async def up():
            async with s.post("%s/api/lua/upload?name=%s&bytes=%d" % (base, name, len(data)), data=f, timeout=90) as r:
                return r.status, await r.json(content_type=None)
        st, j = await up()
        if st != 200 and re.search("aside|in use", str(j.get("error", ""))):      # it is on the screen: move off it, then again
            await s.post(base + "/api/lua", json={"show": 0}); await asyncio.sleep(2.5)
            f = FormData(); f.add_field("script", data, filename=name + ".lua", content_type="text/plain")
            st, j = await up()
        if st == 200 and show and "index" in j:
            await s.post(base + "/api/lua", json={"show": j["index"]})
        return st, j

@web.middleware
async def whole(req, handler):
    try: return await handler(req)
    except web.HTTPException: raise
    except Exception as e:
        print("error:", req.path, repr(e), flush=True)
        return web.json_response({"ok": False, "error": str(e)[:300]}, status=500)

def asker(req): return "http://%s" % req.remote if req.headers.get("X-From-Panel") and req.remote else None

def bad(msg, code=400): return web.json_response({"ok": False, "error": msg}, status=code)
async def body(req):
    try: return await req.json()
    except Exception: return None

async def h_health(req): return web.json_response({"ok": True, "version": "0.3.0", "panel": panel(), "photos": len(list(PHOTOS.glob("*")))})
async def h_fonts(req):
    lang = req.query.get("lang", "")                       # /fonts?lang=ru: the families that have that language's letters
    p = await asyncio.create_subprocess_exec("fc-list", ":lang=" + lang if re.fullmatch(r"[a-z]{2,3}", lang) else ":", "family", stdout=asyncio.subprocess.PIPE)
    out, _ = await p.communicate()
    return web.json_response({"ok": True, "fonts": sorted({l.split(",")[0].strip() for l in out.decode().splitlines() if l.strip()})})
def scene(q):
    w, h = int(q.get("width", 128)), int(q.get("height", 64)); sc = int(q.get("scale", 8)); n = int(q.get("frames", 1)); fps = int(q.get("fps", 10))
    if not isinstance(q.get("html"), str) or not q["html"].strip(): raise ValueError("html: the scene, as a page or as the inside of its body")
    if not (8 <= w <= 512 and 8 <= h <= 512 and 1 <= sc <= 12 and 1 <= n <= MAX_FRAMES and 1 <= fps <= 20): raise ValueError("width and height 8..512, scale 1..12, frames 1..%d, fps 1..20" % MAX_FRAMES)
    return w, h, sc, n, fps
async def h_render(req):
    q = await body(req)
    if q is None: return bad("not JSON")
    try: w, h, sc, n, fps = scene(q)
    except ValueError as e: return bad(str(e))
    t0 = time.time(); frames, errs = await S.render(q["html"], w, h, sc, n, fps)
    out = []
    for f in frames:
        b = io.BytesIO(); f.save(b, "PNG"); out.append(base64.b64encode(b.getvalue()).decode())
    return web.json_response({"ok": True, "width": w, "height": h, "frames": out, "errors": errs, "ms": int((time.time() - t0) * 1000)})
async def h_screen(req):
    q = await body(req)
    if q is None: return bad("not JSON")
    name = str(q.get("name", ""))
    if not NAME.fullmatch(name): return bad("name: 2..31 of a-z, 0-9 and _")
    hol = q.get("holiday")
    if hol is not None and not re.fullmatch(r"(0[1-9]|1[0-2])-(0[1-9]|[12]\d|3[01]) ([01]\d|2[0-3]):[0-5]\d", str(hol)): return bad("holiday: MM-DD HH:MM")
    q["width"], q["height"] = 128, 64
    try: w, h, sc, n, fps = scene(q)
    except ValueError as e: return bad(str(e))
    frames, errs = await S.render(q["html"], w, h, sc, n, fps)
    lua = lua_of(frames, fps, hol, str(q.get("title", name)))
    if len(lua.encode()) > MAX_LUA: return bad("the screen is %d B, the panel takes %d: fewer frames, or less of the picture moving" % (len(lua.encode()), MAX_LUA), 413)
    if q.get("dry"): return web.json_response({"ok": True, "bytes": len(lua.encode()), "errors": errs, "lua": lua if q.get("lua") else None})
    st, j = await to_panel(name, lua, q.get("show", True), asker(req))
    return web.json_response({"ok": st == 200 and bool(j.get("success")), "bytes": len(lua.encode()), "errors": errs, "panel": j}, status=200 if st == 200 else 502)
async def h_festive(req):
    q = await body(req)
    if q is None: return bad("not JSON")
    try:
        if not str(q.get("title", "")).strip(): raise ValueError("title: the holiday's name")
        if not (1 <= int(q["month"]) <= 12 and 1 <= int(q["day"]) <= 31 and 0 <= int(q.get("hour", 10)) <= 23 and 0 <= int(q.get("minute", 0)) <= 59): raise ValueError("month 1..12, day 1..31, hour 0..23, minute 0..59")
        if q.get("photo") and not (PHOTO.fullmatch(str(q["photo"])) and (PHOTOS / q["photo"]).is_file()): raise ValueError("photo: no such picture in the library")
    except (KeyError, TypeError, ValueError) as e: return bad(str(e) if isinstance(e, ValueError) and str(e)[:1].isalpha() else "month and day are needed, as numbers")
    r = await S.festive(q)
    if not NAME.fullmatch(r["name"]) or len(r["name"]) < 10: return bad("title: it needs letters or digits")
    if q.get("dry"): return web.json_response({"ok": True, "name": r["name"], "bytes": len(r["lua"].encode())})
    st, j = await to_panel(r["name"], r["lua"], q.get("show", False), asker(req))
    return web.json_response({"ok": st == 200 and bool(j.get("success")), "name": r["name"], "bytes": len(r["lua"].encode()), "panel": j}, status=200 if st == 200 else 502)
async def h_photos(req): return web.json_response({"ok": True, "photos": [{"name": p.name, "bytes": p.stat().st_size} for p in sorted(PHOTOS.glob("*")) if p.is_file()]})
async def h_photo_put(req):
    name = req.query.get("name", "")
    if not PHOTO.fullmatch(name) or name.startswith("."): return bad("name: letters, digits, dot, dash, underscore; 60 at most")
    data = await req.read()
    if not data or len(data) > 20 * 1024 * 1024: return bad("a picture of 20 MB at most")
    try:
        im = Image.open(io.BytesIO(data)); im.load()
        if max(im.size) > 2400: im.thumbnail((2400, 2400))
        b = io.BytesIO(); im.convert("RGB").save(b, "JPEG", quality=92); data = b.getvalue()
    except Exception: return bad("this is not a picture the studio can read")
    (PHOTOS / name).write_bytes(data)
    return web.json_response({"ok": True, "name": name, "bytes": len(data), "size": list(im.size)})
async def h_photo_get(req):
    p = PHOTOS / req.match_info["name"]
    if not PHOTO.fullmatch(req.match_info["name"]) or not p.is_file(): return bad("no such picture", 404)
    return web.Response(body=p.read_bytes(), content_type="image/jpeg")
async def h_photo_del(req):
    p = PHOTOS / req.match_info["name"]
    if not PHOTO.fullmatch(req.match_info["name"]) or not p.is_file(): return bad("no such picture", 404)
    p.unlink(); return web.json_response({"ok": True})
async def h_file(req):
    n = req.match_info["name"]
    if n not in ("festive.html",): return bad("no such page", 404)
    return web.Response(text=(APP / n).read_text(encoding="utf-8"), content_type="text/html")
async def h_blank(req): return web.Response(text="<!doctype html><title>studio</title>", content_type="text/html")
async def h_index(req): return web.Response(text="<!doctype html><meta charset=utf-8><title>Panel Studio</title><body style='font:16px system-ui;margin:2em;background:#120828;color:#efe9ff'><h1>Panel Studio 0.3.0</h1><p>Pictures and screens for the LED panel, drawn by a browser engine. The API is described at the top of server.py.</p>", content_type="text/html")

async def main():
    PHOTOS.mkdir(parents=True, exist_ok=True)
    app = web.Application(client_max_size=24 * 1024 * 1024, middlewares=[whole])
    app.add_routes([web.get("/", h_index), web.get("/health", h_health), web.get("/fonts", h_fonts), web.get("/blank", h_blank),
                    web.post("/render", h_render), web.post("/screen", h_screen), web.post("/festive", h_festive),
                    web.get("/photos", h_photos), web.post("/photos", h_photo_put), web.get("/photos/{name}", h_photo_get), web.delete("/photos/{name}", h_photo_del),
                    web.get("/{name}", h_file)])
    await S.start()
    try: await asyncio.wait_for(S.render("<b>warm</b>", 16, 16, 2), 90)      # the first picture, before anybody waits for one
    except Exception as e: print("warm-up:", repr(e)[:120], flush=True)
    r = web.AppRunner(app); await r.setup(); await web.TCPSite(r, "0.0.0.0", PORT).start()
    print("Panel Studio on %d, the panel at %s" % (PORT, panel()), flush=True)
    await asyncio.Event().wait()

if __name__ == "__main__": asyncio.run(main())
