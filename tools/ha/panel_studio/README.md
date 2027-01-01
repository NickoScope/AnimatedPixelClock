# Panel Studio

A Home Assistant app (a local one: `/addons/panel_studio`) that draws pictures and whole screens for the LED panel
with a real browser engine. A scene is a web page in the panel's own points, 128 x 64 CSS px: HTML, CSS, SVG, canvas,
any typeface of the image (`GET /fonts`), photographs of its library. It is drawn 8 times finer and averaged down:
that is what gives letters and curves their soft edge on a coarse panel. CSS animations are held at each frame's
moment, so a frame is a still picture of that moment; `window.frame(t, k)` of a scene is called before each.

`server.py` has the API at its top: `/render` (pictures), `/screen` (a scene as a screen of the panel, uploaded to
it, with `holiday` it takes the panel on its day), `/festive` (the panel's own page /holidays run here, so the same
screen), `/photos` (the library, in the app's `/data`: it stays in Home Assistant).

`festive.html` is a copy of `src/holiday/holidays.html`: copy it again when the page changes.

Install or change: copy the folder to `/addons/panel_studio` (over SSH, with sudo), reload the app store, install or
rebuild `local_panel_studio`, start it. Port 8765. Option `panel`: the panel's address.

Seen on 1 Jan 2027, x86_64: the engine needs `--disable-dev-shm-usage` in a container; it stops answering after some
seven captures of one page, so a page gives four; the first picture after a start may not come, so the app warms up
and tries once more with a fresh engine.
