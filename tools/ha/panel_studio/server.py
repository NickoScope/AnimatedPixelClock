#!/usr/bin/env python3
"""Panel Studio: pictures and screens for the LED panel, drawn by a browser engine.

A scene is a web page written in the panel's own points (128 x 64 CSS px by default): HTML, CSS, SVG, canvas, any
typeface of the system, photographs of the library. It is drawn SCALE times finer and averaged down, which is what
gives letters and curves their soft edge on a coarse panel.

  GET  /health                 {"ok": true, ...}
  GET  /fonts                  the families there are
  POST /render                 {"html", "width", "height", "scale", "frames", "fps"} -> {"frames": [png base64, ...]}
  POST /screen                 {"name", "html", "frames", "fps", "holiday": "MM-DD HH:MM", "show": true,
                                "clock": {"x", "y", "h", "color", "outline", "align", "sec"}: the panel writes the living time over the picture}
                               -> the scene as a screen of the panel (a Lua file), uploaded to it
  POST /festive                the screen of the panel's page /holidays, made here: {"title", "month", "day", "hour",
                               "minute", "c1", "c2", "a1", "a2", "b1", "b2", "corner", "photo", "zoom", "panx", "pany"}
  POST /picture                {"name", "prompt", "title"?, "html"?, "holiday"?, "show"?} -> a picture of the GX10 (Qwen Image)
                               by the words of "prompt", kept in the library as <name>.jpg and made a screen of the panel:
                               the picture whole with "title" over it, or the scene "html" that uses /photos/<name>.jpg
  POST /clip                   {"name", "prompt"? | "photo"?, "motion"} -> five seconds of the GX10's video model (Wan 2.2)
                               from that picture, moving as "motion" says and ending where it began; a clip of the panel
  GET  /jobs                   how those two are going: they take from half a minute to two, and answer at once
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
def gx10(): return (os.environ.get("STUDIO_GX10") or options().get("gx10") or "http://192.168.4.75:8188").rstrip("/")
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

def e24(px):
    r, g, b = px
    if r < 8 and g < 4 and b < 8: g = 4                       # never quite black: a sprite of the panel takes black for a hole
    n = r << 16 | g << 8 | b; return A64[n >> 18] + A64[n >> 12 & 63] + A64[n >> 6 & 63] + A64[n & 63]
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

def diff_tiles(a, b, t=8):
    """The changed tiles of t x t, joined along a row and then down where the spans agree: [(x0, y0, x1, y1)]."""
    pa, pb = a.load(), b.load(); out = []
    for ty in range(0, a.height, t):
        run = None
        for tx in range(0, a.width + t, t):
            ch = tx < a.width and any(pa[x, y] != pb[x, y] for y in range(ty, min(ty + t, a.height)) for x in range(tx, min(tx + t, a.width)))
            if ch and run is None: run = tx
            if not ch and run is not None:
                r = [run, ty, min(tx, a.width), min(ty + t, a.height)]; run = None
                for o in out:
                    if o[0] == r[0] and o[2] == r[2] and o[3] == r[1]: o[3] = r[3]; break
                else: out.append(r)
    return out
def clock_of(c):
    """{"x","y","h","color","outline","align","sec"} of a scene's clock -> the Lua table the panel's template reads, or ""."""
    if not isinstance(c, dict): return ""
    def rgb(v, d):
        m = re.fullmatch(r"#?([0-9a-fA-F]{6})", str(v or "")); h = m.group(1) if m else d
        return int(h[0:2], 16), int(h[2:4], 16), int(h[4:6], 16)
    x, y, h = max(0, min(127, int(c.get("x", 64)))), max(0, min(63, int(c.get("y", 20)))), max(10, min(48, int(c.get("h", 24))))
    a = str(c.get("align") or "c").strip().lower()[:1]                  # "left" as well as "l"
    a = a if a in "lcr" else "c"
    wide = 5.3 if c.get("sec") else 3.3                                  # of its height: the time is never cut by the edge
    h = min(h, int(126 / wide)); w = int(h * wide)
    x = max(1, min(127 - w, x)) if a == "l" else max(w, min(127, x)) if a == "r" else max(w // 2 + 1, min(127 - w // 2, x))
    y = min(y, 63 - h)
    return "CLOCK = {x = %d, y = %d, h = %d, c = {%d, %d, %d}, o = {%d, %d, %d}, align = \"%s\", sec = %s}\n" % (x, y, h, *rgb(c.get("color"), "ffffff"), *rgb(c.get("outline"), "000000"), a, "true" if c.get("sec") else "false")
def lua_of(frames, fps, holiday=None, title="", clock=None):
    """A screen: the first picture whole, every later one as the patch that differs from the one before it."""
    head = "-- @upload-only\n" + ("-- @holiday %s\n" % holiday if holiday else "") + "-- %s\n-- Drawn by Panel Studio: a scene of a browser engine, averaged down to the panel.\n\nPERIOD = %s\nFPS = %d\n\n" % (
        title.replace("\n", " ")[:80] or "a picture", max(1.0, round(len(frames) / fps, 2)), fps if len(frames) > 1 else 2)
    body = clock_of(clock) + rows("F1", frames[0])
    patches = []
    # Every later picture as the tiles that differ from the one before: things that move far apart cost only themselves,
    # not the whole rectangle around them (one rectangle made a full frame of six figures at work: 34 KB and 240 ms each).
    body += "local Q = {}\n"
    n = 0
    for k in range(1, len(frames) + (1 if len(frames) > 1 else 0)):
        a, b = frames[k - 1], frames[k % len(frames)]              # the last patch leads back to the first picture
        one = []
        for x0, y0, x1, y1 in diff_tiles(a, b):
            n += 1
            body += rows("Q[%d]" % n, b, (x0, y0, x1, y1)).replace("local Q[", "Q[", 1)
            one.append("{%d, %d, %d, %d}" % (n, x0, y0, x1 - x0))
        patches.append("{%s}" % ", ".join(one) if one else "false")
    body += "local PATCH = {%s}\n" % ", ".join(patches)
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

# ---- the family's GX10: pictures by Qwen Image, five seconds of video by Wan 2.2, both through its gateway's ComfyUI
# origin with the owner's own saved workflows (the 4-step Lightning and LightX2V LoRAs). Its rules: nothing but that
# origin; a model it will not load is not worked around. The two models do not fit its budget together, so the one
# used before is asked to unload (POST /free: our own model, not the guard).
NEG_PIC = "低分辨率，低画质，肢体畸形，手指畸形，画面过饱和，蜡像感，人脸无细节，过度光滑，画面具有AI感。构图混乱。文字模糊，扭曲"
NEG_VID = "色调艳丽，过曝，静态，细节模糊不清，字幕，风格，作品，画作，画面，静止，整体发灰，最差质量，低质量，JPEG压缩残留，丑陋的，残缺的，多余的手指，画得不好的手部，画得不好的脸部，畸形的，毁容的，形态畸形的肢体，手指融合，静止不动的画面，杂乱的背景，三条腿，背景人很多，倒着走"
GX = {"last": None}
async def gx_run(s, wf, most):
    """A workflow to its pictures (PNG bytes). Raises with the GX10's own words when it refuses."""
    async with s.get(gx10() + "/", timeout=60) as r: await r.read()                  # an asleep ComfyUI wakes at its page
    for _ in range(20):
        async with s.get(gx10() + "/system_stats", timeout=15) as r:
            if r.status == 200: break
        await asyncio.sleep(2)
    async with s.post(gx10() + "/prompt", json={"prompt": wf, "client_id": "panel-studio"}, timeout=60) as r:
        j = await r.json(content_type=None)
    if "prompt_id" not in j: raise RuntimeError("GX10: " + json.dumps(j, ensure_ascii=False)[:200])
    pid, t0 = j["prompt_id"], time.time()
    while time.time() - t0 < most:
        await asyncio.sleep(3)
        async with s.get(gx10() + "/history/" + pid, timeout=30) as r: h = await r.json(content_type=None)
        if pid not in h: continue
        ims = [im for o in h[pid].get("outputs", {}).values() for im in o.get("images", [])]
        if not ims:
            why = [m[1].get("exception_message", "") for m in h[pid].get("status", {}).get("messages", []) if m[0] == "execution_error"]
            raise RuntimeError("GX10: " + (why[0].strip()[:200] if why else "no picture came"))
        out = []
        for im in ims:
            async with s.get(gx10() + "/view", params={"filename": im["filename"], "subfolder": im.get("subfolder", ""), "type": im["type"]}, timeout=60) as r: out.append(await r.read())
        return out
    raise RuntimeError("GX10: no answer in %d s" % most)
async def gx_free(s):
    """Unloads what ComfyUI holds, if nobody's work is in its queue. False: somebody is at it, leave it."""
    async with s.get(gx10() + "/queue", timeout=20) as r: q = await r.json(content_type=None)
    if q.get("queue_running") or q.get("queue_pending"): return False
    async with s.post(gx10() + "/free", json={"unload_models": True, "free_memory": True}, timeout=30) as r: await r.read()
    await asyncio.sleep(14)
    return True
async def gx_fits(s, what, wf, most):
    """The other model may still be there, ours or another's from an hour ago: the guard then says so. One free, one more try."""
    if GX["last"] and GX["last"] != what: await gx_free(s)
    GX["last"] = what
    try: return await gx_run(s, wf, most)
    except RuntimeError as e:
        if "reservation_budget_exceeded" not in str(e) or not await gx_free(s): raise
    return await gx_run(s, wf, most)
async def gx_picture(s, prompt, seed):
    wf = {"1": {"class_type": "UNETLoader", "inputs": {"unet_name": "qwen_image_2512_fp8_e4m3fn.safetensors", "weight_dtype": "default"}},
          "2": {"class_type": "CLIPLoader", "inputs": {"clip_name": "qwen_2.5_vl_7b_fp8_scaled.safetensors", "type": "qwen_image", "device": "default"}},
          "3": {"class_type": "VAELoader", "inputs": {"vae_name": "qwen_image_vae.safetensors"}},
          "4": {"class_type": "LoraLoaderModelOnly", "inputs": {"model": ["1", 0], "lora_name": "Qwen-Image-2512-Lightning-4steps-V1.0-fp32.safetensors", "strength_model": 1}},
          "5": {"class_type": "ModelSamplingAuraFlow", "inputs": {"model": ["4", 0], "shift": 3.1}},
          "6": {"class_type": "CLIPTextEncode", "inputs": {"clip": ["2", 0], "text": prompt}},
          "7": {"class_type": "CLIPTextEncode", "inputs": {"clip": ["2", 0], "text": NEG_PIC}},
          "8": {"class_type": "EmptySD3LatentImage", "inputs": {"width": 1280, "height": 640, "batch_size": 1}},
          "9": {"class_type": "KSampler", "inputs": {"model": ["5", 0], "positive": ["6", 0], "negative": ["7", 0], "latent_image": ["8", 0], "seed": seed, "steps": 4, "cfg": 1, "sampler_name": "euler", "scheduler": "simple", "denoise": 1}},
          "10": {"class_type": "VAEDecode", "inputs": {"samples": ["9", 0], "vae": ["3", 0]}},
          "11": {"class_type": "SaveImage", "inputs": {"images": ["10", 0], "filename_prefix": "panel-studio"}}}
    return Image.open(io.BytesIO((await gx_fits(s, "picture", wf, 240))[0])).convert("RGB")
def two_to_one(im, w, h):
    k = max(w / im.width, h / im.height); r = im.resize((max(w, round(im.width * k)), max(h, round(im.height * k))), Image.LANCZOS)
    x, y = (r.width - w) // 2, (r.height - h) // 2
    return r.crop((x, y, x + w, y + h))
async def gx_video(s, start, motion, seed):
    """start: a picture; 81 frames of 640 x 320 that end where they begin."""
    b = io.BytesIO(); two_to_one(start, 640, 320).save(b, "PNG")
    f = FormData(); f.add_field("image", b.getvalue(), filename="panel_studio_start.png", content_type="image/png"); f.add_field("overwrite", "true")
    async with s.post(gx10() + "/upload/image", data=f, timeout=60) as r: name = (await r.json(content_type=None))["name"]
    wf = {"1": {"class_type": "CLIPLoader", "inputs": {"clip_name": "umt5_xxl_fp8_e4m3fn_scaled.safetensors", "type": "wan", "device": "default"}},
          "2": {"class_type": "VAELoader", "inputs": {"vae_name": "wan_2.1_vae.safetensors"}},
          "3": {"class_type": "UNETLoader", "inputs": {"unet_name": "wan2.2_i2v_high_noise_14B_fp8_scaled.safetensors", "weight_dtype": "default"}},
          "4": {"class_type": "UNETLoader", "inputs": {"unet_name": "wan2.2_i2v_low_noise_14B_fp8_scaled.safetensors", "weight_dtype": "default"}},
          "5": {"class_type": "LoraLoaderModelOnly", "inputs": {"model": ["3", 0], "lora_name": "wan2.2_i2v_lightx2v_4steps_lora_v1_high_noise.safetensors", "strength_model": 1}},
          "6": {"class_type": "LoraLoaderModelOnly", "inputs": {"model": ["4", 0], "lora_name": "wan2.2_i2v_lightx2v_4steps_lora_v1_low_noise.safetensors", "strength_model": 1}},
          "7": {"class_type": "ModelSamplingSD3", "inputs": {"model": ["5", 0], "shift": 5}},
          "8": {"class_type": "ModelSamplingSD3", "inputs": {"model": ["6", 0], "shift": 5}},
          "9": {"class_type": "CLIPTextEncode", "inputs": {"clip": ["1", 0], "text": motion}},
          "10": {"class_type": "CLIPTextEncode", "inputs": {"clip": ["1", 0], "text": NEG_VID}},
          "11": {"class_type": "LoadImage", "inputs": {"image": name}},
          "12": {"class_type": "WanFirstLastFrameToVideo", "inputs": {"positive": ["9", 0], "negative": ["10", 0], "vae": ["2", 0], "start_image": ["11", 0], "end_image": ["11", 0], "width": 640, "height": 320, "length": 81, "batch_size": 1}},
          "13": {"class_type": "KSamplerAdvanced", "inputs": {"model": ["7", 0], "positive": ["12", 0], "negative": ["12", 1], "latent_image": ["12", 2], "add_noise": "enable", "noise_seed": seed, "steps": 4, "cfg": 1, "sampler_name": "euler", "scheduler": "simple", "start_at_step": 0, "end_at_step": 2, "return_with_leftover_noise": "enable"}},
          "14": {"class_type": "KSamplerAdvanced", "inputs": {"model": ["8", 0], "positive": ["12", 0], "negative": ["12", 1], "latent_image": ["13", 0], "add_noise": "disable", "noise_seed": 0, "steps": 4, "cfg": 1, "sampler_name": "euler", "scheduler": "simple", "start_at_step": 2, "end_at_step": 10000, "return_with_leftover_noise": "disable"}},
          "15": {"class_type": "VAEDecode", "inputs": {"samples": ["14", 0], "vae": ["2", 0]}},
          "16": {"class_type": "SaveImage", "inputs": {"images": ["15", 0], "filename_prefix": "panel-studio-wan"}}}
    return [Image.open(io.BytesIO(x)).convert("RGB") for x in await gx_fits(s, "video", wf, 600)]
BAYER = bytes(v * 2 for v in (0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5))
def pca_of(frames, ms=62):
    """The panel's clip (PCA1): 128 x 64, sixteen colours of one palette for the whole clip, a dither that stands still."""
    from PIL import ImageChops, ImageEnhance
    tile = Image.new("L", (128, 64)); tile.putdata([BAYER[(y % 4) * 4 + x % 4] for y in range(64) for x in range(128)])
    tile = Image.merge("RGB", (tile, tile, tile))
    small = [ImageChops.add(ImageEnhance.Color(f.resize((128, 64), Image.LANCZOS)).enhance(1.2), tile, 1, -15) for f in frames]
    strip = Image.new("RGB", (128, 64 * len(small[::4])))
    for k, f in enumerate(small[::4]): strip.paste(f, (0, 64 * k))
    pal = strip.quantize(16, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)
    rgb = pal.getpalette()[:48]
    out = bytearray(b"PCA1") + bytearray((len(small) & 255, len(small) >> 8, ms & 255, ms >> 8, 16, 1, 0, 0))
    for k in range(16):
        v = (rgb[k * 3] >> 3) << 11 | (rgb[k * 3 + 1] >> 2) << 5 | rgb[k * 3 + 2] >> 3; out += bytes((v & 255, v >> 8))
    out += bytes((ms & 255, ms >> 8)) * len(small)
    for f in small:
        ix = f.quantize(palette=pal, dither=Image.Dither.NONE).tobytes()
        out += bytes(ix[k] << 4 | ix[k + 1] for k in range(0, len(ix), 2))
    return bytes(out)
async def clip_to_panel(name, data, to=None):
    base = to or panel()
    async with ClientSession() as s:
        f = FormData(); f.add_field("anim", data, filename=name + ".pca", content_type="application/octet-stream")
        async with s.post("%s/api/anim/upload?name=%s" % (base, name), data=f, timeout=120) as r:
            j = await r.json(content_type=None)
            if r.status != 200 or not j.get("success"): raise RuntimeError("the panel did not take the clip: " + str(j)[:160])
        await s.post(base + "/api/panel", json={"show": {"page": 0}}); await asyncio.sleep(1.5)       # a clip shows on the clock's page only
        async with s.get("%s/api/anim/play?name=%s" % (base, name), timeout=20) as r: await r.read()

JOBS, BUSY = {}, asyncio.Lock()
def job(name, **kw): JOBS[name] = {**JOBS.get(name, {}), **kw, "at": int(time.time())}
async def do_picture(q, to):
    name = q["name"]
    try:
        async with BUSY:
            job(name, state="drawing")
            async with ClientSession() as s: im = await gx_picture(s, q["prompt"], int(q.get("seed", time.time())) % 2 ** 31)
            two_to_one(im, 768, 384).save(PHOTOS / (name + ".jpg"), "JPEG", quality=88)
            title = str(q.get("title", "")).strip()
            html = q.get("html") or ("<style>html,body{margin:0;width:128px;height:64px;overflow:hidden;background:#000}</style>"
                   "<img src=\"/photos/%s.jpg\" style=\"position:absolute;left:0;top:0;width:128px;height:64px;object-fit:cover;filter:saturate(1.25) contrast(1.1)\">" % name
                   + ("<div style=\"position:absolute;left:0;bottom:1px;width:128px;text-align:center;font:18px 'Marck Script';color:#fff;text-shadow:0 0 4px #000,0 1px 0 #000,0 0 7px #000\">%s</div>"
                      % title.replace("&", "&amp;").replace("<", "&lt;") if title else ""))
            job(name, state="making the screen")
            frames, errs = await S.render(html, 128, 64, 8, 1, 10)
            st, j = await to_panel(name, lua_of(frames, 10, q.get("holiday"), title or name, q.get("clock")), q.get("show", True), to)
            if st != 200 or not j.get("success"): raise RuntimeError("the panel did not take the screen: " + str(j)[:160])
            job(name, state="done", kind="picture")
    except Exception as e:
        print("picture:", name, repr(e), flush=True); job(name, state="failed", error=str(e)[:240])
async def do_clip(q, to):
    name = q["name"]
    try:
        async with BUSY:
            async with ClientSession() as s:
                if q.get("photo"): start = Image.open(PHOTOS / q["photo"]).convert("RGB")
                else:
                    job(name, state="drawing the first picture")
                    start = await gx_picture(s, q["prompt"], int(q.get("seed", time.time())) % 2 ** 31)
                    two_to_one(start, 768, 384).save(PHOTOS / (name + ".jpg"), "JPEG", quality=88)
                job(name, state="filming")
                frames = await gx_video(s, start, q["motion"], int(q.get("seed", time.time())) % 2 ** 31)
            job(name, state="to the panel")
            await clip_to_panel(name, pca_of(frames), to)
            job(name, state="done", kind="clip", frames=len(frames))
    except Exception as e:
        print("clip:", name, repr(e), flush=True); job(name, state="failed", error=str(e)[:240])
def begin(q, need):
    if not isinstance(q, dict): raise ValueError("a JSON object")
    q["name"] = re.sub(r"[\s-]+", "_", str(q.get("name", "")).strip().lower())      # "TEST STUDIO" is test_studio
    if not NAME.fullmatch(str(q.get("name", ""))): raise ValueError("name: small Latin letters, digits and _, 2 to 31")
    for k in need:
        if not str(q.get(k, "")).strip() or len(str(q[k])) > 1500: raise ValueError(k + ": in words, up to 1500 letters")
    if BUSY.locked(): raise ValueError("the studio is busy with another picture of the GX10: ask again in a minute (GET /jobs)")
async def h_picture(req):
    q = await body(req)
    try: begin(q, ["prompt"])
    except ValueError as e: return bad(str(e), 409 if "busy" in str(e) else 400)
    job(q["name"], state="queued", error=None); asyncio.ensure_future(do_picture(q, asker(req)))
    return web.json_response({"ok": True, "started": q["name"], "about_s": 45, "then": "the screen comes to the panel by itself; GET /jobs says how it goes"})
async def h_clip(req):
    q = await body(req)
    try:
        begin(q, ["motion"] + ([] if isinstance(q, dict) and q.get("photo") else ["prompt"]))
        if q.get("photo") and not (PHOTO.fullmatch(str(q["photo"])) and (PHOTOS / q["photo"]).is_file()): raise ValueError("photo: no such picture in the library")
    except ValueError as e: return bad(str(e), 409 if "busy" in str(e) else 400)
    job(q["name"], state="queued", error=None); asyncio.ensure_future(do_clip(q, asker(req)))
    return web.json_response({"ok": True, "started": q["name"], "about_s": 120, "then": "the clip comes to the panel and plays by itself; GET /jobs says how it goes"})
async def h_jobs(req): return web.json_response({"ok": True, "busy": BUSY.locked(), "jobs": JOBS})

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

async def h_health(req): return web.json_response({"ok": True, "version": "0.6.4", "gx10": gx10(), "panel": panel(), "photos": len(list(PHOTOS.glob("*")))})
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
    lua = lua_of(frames, fps, hol, str(q.get("title", name)), q.get("clock"))
    try:                                                           # the scene is kept: it can be drawn again or mended
        (DATA / "scenes").mkdir(exist_ok=True); (DATA / "scenes" / (name + ".json")).write_text(json.dumps(q, ensure_ascii=False))
    except Exception: pass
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
                    web.post("/render", h_render), web.post("/screen", h_screen), web.post("/festive", h_festive), web.post("/picture", h_picture), web.post("/clip", h_clip), web.get("/jobs", h_jobs),
                    web.get("/photos", h_photos), web.post("/photos", h_photo_put), web.get("/photos/{name}", h_photo_get), web.delete("/photos/{name}", h_photo_del),
                    web.get("/{name}", h_file)])
    await S.start()
    try: await asyncio.wait_for(S.render("<b>warm</b>", 16, 16, 2), 90)      # the first picture, before anybody waits for one
    except Exception as e: print("warm-up:", repr(e)[:120], flush=True)
    r = web.AppRunner(app); await r.setup(); await web.TCPSite(r, "0.0.0.0", PORT).start()
    print("Panel Studio on %d, the panel at %s" % (PORT, panel()), flush=True)
    await asyncio.Event().wait()

if __name__ == "__main__": asyncio.run(main())
