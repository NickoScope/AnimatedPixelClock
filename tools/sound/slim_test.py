#!/usr/bin/env python3
"""The panel's player against a real SlimProto server (pip install aioslimproto): slim_test.py dir_with_files
    slim_test.py DIR http://127.0.0.1:8081 COMPUTER   the same with a twin: it is told where the server is, and is let go afterwards
A track, a second one straight after it, pause and on, volume, stop. The files: a.flac a.mp3 a.wav, any length over 6 s."""
import asyncio, json, os, pathlib, urllib.request, subprocess, sys, functools, http.server, threading
from aioslimproto import SlimServer
from aioslimproto.models import EventType
D = pathlib.Path(sys.argv[1]); HERE = pathlib.Path(__file__).resolve().parent
TWIN, ME = (sys.argv[2], sys.argv[3]) if len(sys.argv) > 3 else (None, "127.0.0.1")
def tell(**k):
    r = urllib.request.Request(TWIN + "/api/sound", json.dumps(k).encode(), {"Content-Type": "application/json"}); return json.loads(urllib.request.urlopen(r, timeout=20).read())
class Q(http.server.SimpleHTTPRequestHandler):
    extensions_map = {".flac": "audio/flac", ".mp3": "audio/mpeg", ".wav": "audio/wav;rate=44100;bitrate=16;channels=2", "": "x/y"}
    def log_message(self, *a): pass
web = http.server.ThreadingHTTPServer((ME, 8787), functools.partial(Q, directory=str(D)))
threading.Thread(target=web.serve_forever, daemon=True).start()
bad = []
def ok(c, what): print(("ok   " if c else "FAIL ") + what); c or bad.append(what)
async def main():
    s = SlimServer(ip_address=ME, cli_port=None, cli_port_json=None); await s.start(); ev = []
    s.subscribe(lambda e: ev.append((e.type, e.data)))
    if TWIN: await asyncio.to_thread(tell, op="stop"); await asyncio.to_thread(tell, op="set", ma=True, maHost=ME)
    else: p = await asyncio.create_subprocess_exec(str(HERE / "slim_host"), ME, "31", str(D / "slim.wav"))
    for _ in range(80):
        if s.players: break
        await asyncio.sleep(.5)
    await asyncio.sleep(1); c = s.players[0]
    ok(c.name.startswith("NickoScope"), "the name " + c.name); ok(set(c.supported_codecs) >= {"flc", "pcm", "mp3", "aac"}, "codecs " + ",".join(c.supported_codecs)); ok(int(c.max_sample_rate) == 48000, "48 kHz at the most")
    u = f"http://{ME}:8787/"; slow = 3 if TWIN else 1
    async def until(f, t=6):
        for _ in range(int(t * 20 * slow)):
            if f(): return True
            await asyncio.sleep(.05)
        return False
    await c.play_url(u + "a.flac", "audio/flac", stream_threshold=64); ok(await until(lambda: c.state.value == "playing"), "FLAC plays"); await asyncio.sleep(2.2); e = c.elapsed_seconds; ok((.8 if TWIN else 1.4) < e < 3.4, f"position {e:.1f} s")
    await c.play_url(u + "a.mp3", "audio/mpeg", enqueue=True); await c.volume_set(60)
    await c.pause(); ok(await until(lambda: c.state.value == "paused"), "paused"); a = c.elapsed_seconds; await asyncio.sleep(1.2); d = c.elapsed_seconds - a; ok(abs(d) < .3, f"stands still ({d:+.2f} s)"); await c.play(); ok(await until(lambda: c.state.value == "playing"), "goes on")
    ok(await until(lambda: c.current_url.endswith("a.mp3") and c.state.value == "playing", 14), "the next track by itself, MP3"); await asyncio.sleep(1.5)
    await c.stop(); ok(await until(lambda: c.state.value == "stopped"), "stopped"); await asyncio.sleep(.5)
    await c.play_url(u + "a.wav", "audio/wav;rate=44100;bitrate=16;channels=2", stream_threshold=64); ok(await until(lambda: c.state.value == "playing"), "PCM plays"); ok(await until(lambda: c.state.value == "stopped", 14), "and ends by itself")
    # a long pause: the stream is still there afterwards (it was let go after 4 s of silence, and Music Assistant began it anew)
    await c.play_url(u + "a.mp3", "audio/mpeg", stream_threshold=64); await until(lambda: c.state.value == "playing" and c.elapsed_seconds > .5)
    await c.pause(); await asyncio.sleep(.5); a = c.elapsed_seconds; await asyncio.sleep(9 * slow); await c.play()
    ok(await until(lambda: a + .3 < c.elapsed_seconds < a + 3, 3), "goes on after a long pause, from the same place")
    # a very long one (LONG=seconds, over two minutes of the panel's time): the task and the amplifier have gone, the track has not
    if os.environ.get("LONG") and TWIN:
        await c.pause(); await asyncio.sleep(.5); a = c.elapsed_seconds
        gone = False
        for _ in range(int(os.environ["LONG"]) // 5):
            await asyncio.sleep(5)
            try: gone = gone or json.loads(await asyncio.to_thread(lambda: urllib.request.urlopen(TWIN + "/api/sound", timeout=20).read()))["state"]["load"] == 0
            except OSError: pass
        ok(gone, "a very long pause: the sound task has gone"); await c.play()
        ok(await until(lambda: a + .3 < c.elapsed_seconds < a + 4, 6), "and it goes on from the same place")
    # held back: as Music Assistant 2.11.3 does it. The player says that enough has come, only then the server lets it go.
    await c.stop(); await until(lambda: c.state.value == "stopped"); ev.clear()
    await c.play_url(u + "a.mp3", "audio/mpeg", stream_threshold=64, autostart=False)
    ok(await until(lambda: any(t == EventType.PLAYER_BUFFER_READY for t, _ in ev), 10), "held back: it says when enough has come"); ok(c.state.value != "playing", "and does not begin by itself")
    await c.unpause_at(c.jiffies + 500); ok(await until(lambda: c.state.value == "playing" and c.elapsed_seconds > .3), "and begins at the server's word"); await c.stop()
    if TWIN: await asyncio.to_thread(tell, op="set", maHost="")
    else: await p.wait()
    await s.stop()
asyncio.run(main()); print("slim_test:", "failed" if bad else "all well"); sys.exit(bool(bad))
