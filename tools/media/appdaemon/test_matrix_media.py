#!/usr/bin/env python3
"""matrix_media.py against a fake Home Assistant and a fake broker.

AppDaemon and paho are replaced by stand-ins that record what the app asks of
them - the service calls, the publishes, the listeners and the timers - with
the call shapes the app uses (AppDaemon 4.5.13, paho-mqtt 2.1.0). Nothing here
talks to a network. The payloads the app publishes also go through the panel's
own parser (tools/media/probe.py), so the two ends are tested against each other.

  python3 tools/media/appdaemon/test_matrix_media.py
"""
import json
import pathlib
import sys
import tempfile
import threading
import time
import types
import unittest

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parent))

SECRET = "s3cr3t-broker-pass"


class FakeHass:
    def __init__(self, args, states):
        self.args = args
        self.states = states
        self.logs, self.calls, self.listens, self.timers, self.every = [], [], [], [], []
        self.results = {}

    def log(self, msg, level="INFO"):
        self.logs.append((level, msg))

    def get_state(self, entity_id=None, attribute=None, default=None, **kwargs):
        if entity_id == "media_player":
            if attribute:                             # as AppDaemon 4.5.13, state.py get_state
                raise ValueError("Querying a specific attribute is only possible for a single entity")
            return json.loads(json.dumps(self.states))
        s = self.states.get(entity_id)
        if s is None:
            return None
        if attribute == "all":
            return json.loads(json.dumps(s))
        if attribute:
            return s["attributes"].get(attribute)
        return s["state"]

    def listen_state(self, callback, entity_id, **kwargs):
        self.listens.append((entity_id, kwargs))
        return "handle"

    def run_in(self, callback, delay, *args, **kwargs):
        self.timers.append((callback, delay))
        return "timer"

    def run_every(self, callback, start=None, interval=0, *args, **kwargs):
        self.every.append((callback, start, interval))
        return "timer"

    def call_service(self, service, **data):
        self.calls.append((service, data))
        r = self.results.get(service)
        if isinstance(r, Exception):
            raise r
        return r if r is not None else {"success": True, "result": {}}


class FakeClient:
    def __init__(self, api_version, client_id=None):
        self.api_version, self.client_id = api_version, client_id
        self.published, self.subscribed, self.will, self.login = [], [], None, None

    def username_pw_set(self, username, password=None):
        self.login = (username, password)

    def will_set(self, topic, payload=None, qos=0, retain=False):
        self.will = (topic, payload, qos, retain)

    def connect_async(self, host, port, keepalive):
        self.target = (host, port, keepalive)

    def loop_start(self):
        pass

    def loop_stop(self):
        pass

    def disconnect(self):
        pass

    def publish(self, topic, payload=None, qos=0, retain=False):
        self.published.append((topic, payload, qos, retain))

    def subscribe(self, topics):
        self.subscribed.append(topics)


def install_fakes():
    for name in ("appdaemon", "appdaemon.plugins", "appdaemon.plugins.hass", "paho", "paho.mqtt"):
        sys.modules.setdefault(name, types.ModuleType(name))
    hassapi = types.ModuleType("appdaemon.plugins.hass.hassapi")
    hassapi.Hass = FakeHass
    sys.modules["appdaemon.plugins.hass.hassapi"] = hassapi
    client = types.ModuleType("paho.mqtt.client")
    client.Client = FakeClient
    client.CallbackAPIVersion = types.SimpleNamespace(VERSION2="VERSION2")
    sys.modules["paho.mqtt.client"] = client


install_fakes()
import matrix_media as mm  # noqa: E402

ROOT = "nickoscope_matrix/a1b2c3/media/"
NOW = int(time.time())


def iso(epoch):
    return time.strftime("%Y-%m-%dT%H:%M:%S.000000+00:00", time.gmtime(epoch))


def states():
    return {
        # attribute names and shapes as read live from the owner's Home Assistant, 2026-09-14
        "media_player.nickoscope32_audio_s3": {"state": "playing", "attributes": {
            "volume_level": 0.5, "is_volume_muted": False, "media_content_id": "spotify--sRNf2Spf://track/52vHgE4QfUoEyn8h3IqT7T",
            "media_content_type": "music", "media_duration": 241, "media_position": 56,
            "media_position_updated_at": iso(NOW - 30), "media_title": "Olive Tree", "media_artist": "Quinn XCII",
            "media_album_name": "Olive Tree", "app_id": "music_assistant", "mass_player_type": "player",
            "friendly_name": "NickoScope32 Audio S3"}},
        "media_player.yandex_station_u00c533009fayb": {"state": "paused", "attributes": {
            "volume_level": 0.4, "is_volume_muted": False, "media_content_type": "music", "media_duration": 225,
            "media_position": 95, "media_position_updated_at": iso(NOW - 600), "media_title": "Звезда по имени Солнце",
            "media_artist": "Кино", "friendly_name": "Яндекс Станция 2"}},
        "media_player.eversolo_dmp_a8": {"state": "off", "attributes": {"friendly_name": "Eversolo DMP-A8"}},
        "media_player.loud_esp32s3": {"state": "unavailable", "attributes": {"friendly_name": "loud-esp32s3"}},
    }


FAVS = {"success": True, "result": {"context": {}, "response": {"items": [
    {"media_type": "radio", "uri": "library://radio/2", "name": "101 SMOOTH JAZZ", "version": "", "image": None, "favorite": True},
    {"media_type": "radio", "uri": "library://radio/5", "name": "80s80s Radio", "version": "", "image": None, "favorite": True},
    {"media_type": "radio", "uri": "bad\"uri", "name": "refused", "version": "", "image": None, "favorite": True},
], "limit": 16, "offset": 0, "order_by": "name", "media_type": "radio"}}}


def make(**over):
    args = {"device": "a1b2c3", "mqtt_host": "192.168.4.35", "mqtt_user": "u", "mqtt_pass": SECRET,
            "players": ["media_player.nickoscope32_audio_s3", "media_player.yandex_station_u00c533009fayb",
                        "media_player.eversolo_dmp_a8", "media_player.loud_esp32s3"],
            "default_player": "media_player.nickoscope32_audio_s3", "ma_config_entry_id": "01KSTJEYV7QZEMM7CMJEWXVEHP",
            "mixes_file": str(pathlib.Path(tempfile.mkdtemp()) / "mixes.json")}
    args.update(over)
    app = mm.MatrixMedia(args, states())
    app.results["music_assistant/get_library"] = FAVS
    app.initialize()
    return app


def last(app, leaf):
    for topic, payload, qos, retain in reversed(app._mq.published):
        if topic == ROOT + leaf:
            return json.loads(payload) if payload not in ("online", "offline") else payload, retain, payload
    return None, None, None


def count(app, leaf):
    return sum(1 for t, *_ in app._mq.published if t == ROOT + leaf)


def cmd(app, **msg):
    msg.setdefault("v", 1)
    app.handle(ROOT + "cmd", json.dumps(msg).encode())


class App(unittest.TestCase):
    def setUp(self):
        self.app = make()
        self.app._on_connect(self.app._mq, None, None, types.SimpleNamespace(is_failure=False), None)
        self.app._inbox.join()      # the resync runs on the app's worker, not on paho's thread

    def tearDown(self):
        self.app.terminate()

    def test_setup(self):
        a = self.app
        self.assertEqual(a._mq.will, (ROOT + "ha", "offline", 1, True))
        self.assertEqual(a._mq.api_version, "VERSION2")
        self.assertEqual(sorted(e for e, _ in a.listens), sorted(a._players))
        self.assertTrue(all(kw == {"attribute": "all"} for _, kw in a.listens))
        self.assertEqual(a.every[0][2], 60)
        self.assertEqual(a._mq.subscribed, [[(ROOT + "select", 1), (ROOT + "cmd", 0)]])
        self.assertEqual(last(a, "ha")[:2], ("online", True))
        # On paho's thread _on_connect only says online and subscribes; the lists,
        # the favourites read and the state wait for the app's worker.
        quiet = make()
        quiet._stop.set()
        quiet._worker.join(timeout=3)
        quiet._on_connect(quiet._mq, None, None, types.SimpleNamespace(is_failure=False), None)
        self.assertEqual([t for t, *_ in quiet._mq.published], [ROOT + "ha"])
        self.assertFalse(quiet.calls)
        self.assertEqual(quiet._inbox.qsize(), 1)
        quiet.terminate()
        with self.assertRaises(ValueError):
            make(device="A1B2C3")
        with self.assertRaises(ValueError):
            make(players=["light.kitchen"])

    def test_payloads(self):
        a = self.app
        st, retain, raw = last(a, "state")
        self.assertTrue(retain)
        self.assertEqual((st["player"], st["st"], st["kind"], st["src"], st["vol"], st["dur"], st["pos"]),
                         ("media_player.nickoscope32_audio_s3", "playing", "music", "MA", 50, 241, 56))
        self.assertEqual(st["pos_at"], NOW - 30)
        self.assertEqual(st["cid"], "spotify--sRNf2Spf://track/52vHgE4QfUoEyn8h3IqT7T")
        self.assertLessEqual(abs(st["ts"] - NOW), 5)
        pl, retain, _ = last(a, "players")
        self.assertTrue(retain)
        self.assertEqual(pl["sel"], "media_player.nickoscope32_audio_s3")
        self.assertEqual([p["st"] for p in pl["list"]], ["playing", "paused", "off", "unavailable"])
        self.assertIn("Яндекс Станция 2".encode(), [t for t in a._mq.published if t[0] == ROOT + "players"][-1][1])  # UTF-8, not \\u
        fv, retain, _ = last(a, "favs")
        self.assertEqual(fv["list"], [{"id": "library://radio/2", "name": "101 SMOOTH JAZZ"}, {"id": "library://radio/5", "name": "80s80s Radio"}])
        service, data = next(c for c in a.calls if c[0] == "music_assistant/get_library")
        self.assertEqual(data, {"config_entry_id": "01KSTJEYV7QZEMM7CMJEWXVEHP", "media_type": "radio", "favorite": True,
                                "limit": 16, "order_by": "name", "return_response": True})
        for topic, payload, qos, retain in a._mq.published:
            self.assertLessEqual(len(payload), mm.PAYLOAD_MAX, topic)

    def test_payloads_parse_on_the_panel(self):
        import probe
        a = self.app
        cmd(a, cmd="select", player="media_player.yandex_station_u00c533009fayb")
        with tempfile.TemporaryDirectory() as tmp:
            for leaf in ("state", "players", "favs"):
                _, _, raw = last(a, leaf)
                path = pathlib.Path(tmp, leaf + ".json")
                path.write_bytes(raw)
                code, out = probe.parse(leaf, path)
                self.assertEqual(code, 0, leaf + ": " + out)

    def test_real_changes_only(self):
        a = self.app
        n = count(a, "state")
        a._last_state_at = 0
        a._changed("media_player.nickoscope32_audio_s3", None, None, None, {})
        self.assertEqual(count(a, "state"), n, "nothing changed")
        s = a.states["media_player.nickoscope32_audio_s3"]["attributes"]
        s["media_position"] = 56 + 30
        s["media_position_updated_at"] = iso(NOW)          # re-anchored where the old anchor already was
        a._changed("media_player.nickoscope32_audio_s3", None, None, None, {})
        self.assertEqual(count(a, "state"), n, "a re-anchor is not a change")
        s["media_position"] = 200                            # a seek
        a._changed("media_player.nickoscope32_audio_s3", None, None, None, {})
        self.assertEqual(count(a, "state"), n + 1)
        a._changed("media_player.eversolo_dmp_a8", None, None, None, {})
        self.assertEqual(count(a, "state"), n + 1, "another player's change is not the followed one's")

    def test_throttle_and_keepalive(self):
        a = self.app
        n = count(a, "state")
        a.states["media_player.nickoscope32_audio_s3"]["attributes"]["media_title"] = "Another"
        a._changed("media_player.nickoscope32_audio_s3", None, None, None, {})
        self.assertEqual(count(a, "state"), n, "throttled")
        self.assertEqual(len(a.timers), 1)
        a._changed("media_player.nickoscope32_audio_s3", None, None, None, {})
        self.assertEqual(len(a.timers), 1, "one timer, however many changes")
        a.timers[0][0]()
        self.assertEqual(count(a, "state"), n + 1)
        self.assertEqual(last(a, "state")[0]["title"], "Another")
        a._tick()
        self.assertEqual(count(a, "state"), n + 1, "keepalive not due")
        a._last_state_at -= 120
        a._tick()
        self.assertEqual(count(a, "state"), n + 2, "keepalive: the same state, a new ts")

    def test_commands(self):
        a = self.app
        calls = lambda: [c for c in a.calls if not c[0].startswith("music_assistant/get_library")]
        p = "media_player.nickoscope32_audio_s3"
        cmd(a, cmd="toggle", player=p)
        cmd(a, cmd="next", player=p)
        cmd(a, cmd="vol", player=p, value=42)
        cmd(a, cmd="vol", player=p, value=150)
        cmd(a, cmd="vol", player=p, value=True)
        cmd(a, cmd="vol_step", player=p, value=-4)
        cmd(a, cmd="mute", player=p, value=True)
        cmd(a, cmd="mute", player=p, value="yes")
        cmd(a, cmd="play_fav", player=p, id="library://radio/5")
        cmd(a, cmd="dance", player=p)
        self.assertEqual(calls(), [
            ("media_player/media_play_pause", {"entity_id": p}),
            ("media_player/media_next_track", {"entity_id": p}),
            ("media_player/volume_set", {"entity_id": p, "volume_level": 0.42}),
            ("media_player/volume_set", {"entity_id": p, "volume_level": 0.46}),
            ("media_player/volume_mute", {"entity_id": p, "is_volume_muted": True}),
            ("music_assistant/play_media", {"entity_id": p, "media_id": "library://radio/5", "media_type": "radio"}),
        ])
        a.states[p]["attributes"].pop("volume_level")
        cmd(a, cmd="vol_step", player=p, value=2)
        self.assertEqual(calls()[-1], ("media_player/volume_up", {"entity_id": p}))

    def test_refusals_reach_the_panel(self):
        a = self.app
        p = "media_player.nickoscope32_audio_s3"
        before = len(a.calls)
        cmd(a, cmd="play_fav", player=p, id="library://radio/99")
        self.assertEqual(len(a.calls), before)
        a._last_state_at = 0
        a._deferred_state()
        self.assertEqual(last(a, "state")[0]["err"], "NOT_A_FAV")
        cmd(a, cmd="toggle", player="media_player.eversolo_dmp_a8")
        self.assertEqual(a._err, "NOT_FOLLOWED")
        a.results["media_player/media_next_track"] = {"success": False, "error": {"code": "x"}}
        cmd(a, cmd="next", player=p)
        self.assertEqual(a._err, "CALL_FAILED")
        a.results["media_player/media_next_track"] = RuntimeError("boom " + SECRET)
        cmd(a, cmd="next", player=p)
        self.assertEqual(a._err, "CALL_FAILED")
        cmd(a, cmd="toggle", player=p)          # a good one clears it
        self.assertEqual(a._err, "")
        cmd(a, cmd="select", player="media_player.yandex_station_u00c533009fayb")
        cmd(a, cmd="play_fav", player="media_player.yandex_station_u00c533009fayb", id="library://radio/2")
        self.assertEqual(a._err, "NOT_MA")
        cmd(a, cmd="select", player="media_player.loud_esp32s3")
        before = len(a.calls)
        cmd(a, cmd="toggle", player="media_player.loud_esp32s3")
        self.assertEqual((len(a.calls), a._err), (before, "UNAVAILABLE"))

    def test_select(self):
        a = self.app
        a.handle(ROOT + "select", b'{"v":1,"player":"media_player.yandex_station_u00c533009fayb"}')
        self.assertEqual(a._followed, "media_player.yandex_station_u00c533009fayb")
        self.assertEqual(last(a, "players")[0]["sel"], "media_player.yandex_station_u00c533009fayb")
        st = last(a, "state")[0]
        self.assertEqual((st["player"], st["st"], st["src"], st["title"], st["artist"]),
                         ("media_player.yandex_station_u00c533009fayb", "paused", "YA", "Звезда по имени Солнце", "Кино"))
        a.handle(ROOT + "select", b'{"v":1,"player":"media_player.kitchen"}')
        self.assertEqual(a._followed, "media_player.yandex_station_u00c533009fayb")
        a.handle(ROOT + "select", b"not json")
        a.handle(ROOT + "select", b'{"v":2,"player":"media_player.eversolo_dmp_a8"}')
        self.assertEqual(a._followed, "media_player.yandex_station_u00c533009fayb")

    def test_auto_finds_the_players(self):
        def st(state, name, ma=False):
            return {"state": state, "attributes": {"friendly_name": name, **({"mass_player_type": "player"} if ma else {})}}
        a = make(auto=True, players=["media_player.nickoscope32_audio_s3", "media_player.yandex_station_u00c533009fayb"])
        a.states["media_player.yandex_station_u00c533009fayb"]["state"] = "unavailable"
        a.states.update({"media_player.nickoscope_matrix": st("idle", "NickoScope-Matrix", True), "media_player.yandex_station_m0p": st("idle", "Мини 3 Про"),
                         "media_player.yandex_station_gone": st("unavailable", "x"), "media_player.tv": st("on", "TV")})
        self.assertEqual(a.listens, [("media_player", {"attribute": "all"})])
        a._publish_players()
        self.assertEqual([p["id"][13:] for p in last(a, "players")[0]["list"]],
                         ["nickoscope32_audio_s3", "nickoscope_matrix", "yandex_station_m0p", "yandex_station_u00c533009fayb"])
        a.handle(ROOT + "select", b'{"v":1,"player":"media_player.yandex_station_m0p"}')
        self.assertEqual((a._followed, last(a, "state")[0]["src"]), ("media_player.yandex_station_m0p", "YA"))
        a.states["media_player.yandex_station_m0p"]["state"] = "unavailable"
        a._publish_players()
        self.assertIn("media_player.yandex_station_m0p", a._players)      # followed: it stays, and says that it is away
        a.handle(ROOT + "select", b'{"v":1,"player":"media_player.tv"}')
        self.assertEqual(a._followed, "media_player.yandex_station_m0p")
        a.terminate()

    def test_the_music_follows_the_choice(self):
        def st(state, name, ma=False):
            return {"state": state, "attributes": {"friendly_name": name, **({"mass_player_type": "player"} if ma else {})}}
        own, red, kitchen = "media_player.nickoscope_matrix", "media_player.yandex_station_red", "media_player.nickoscope32_audio_s3"
        a = make(auto=True, players=[kitchen])
        a.states.update({own: st("playing", "NickoScope-Matrix", True), red: st("idle", "Красная")})
        a.handle(ROOT + "select", ('{"v":1,"player":"%s"}' % own).encode(), True)       # the broker's memory at the start: nothing moves
        self.assertEqual((a._followed, [c for c in a.calls if "transfer" in c[0]]), (own, []))
        a.handle(ROOT + "select", ('{"v":1,"player":"%s"}' % red).encode())             # no way for Music Assistant into it: said so
        self.assertEqual((a._followed, a._err, [c for c in a.calls if "transfer" in c[0]]), (red, "NOT_MA", []))
        a.handle(ROOT + "select", ('{"v":1,"player":"%s"}' % own).encode())
        a.states["media_player.krasnaia"] = st("idle", "Красная", True)                 # Music Assistant made its player of the speaker
        a._publish_players()
        self.assertNotIn("media_player.krasnaia", a._players)
        a.handle(ROOT + "select", ('{"v":1,"player":"%s"}' % red).encode())
        self.assertEqual(a.calls[-1], ("music_assistant/transfer_queue", {"entity_id": "media_player.krasnaia", "source_player": own, "auto_play": True}))
        a.states[own]["state"] = "idle"; a.states["media_player.krasnaia"]["state"] = "playing"
        a.handle(ROOT + "select", ('{"v":1,"player":"%s"}' % own).encode())             # and back from the speaker
        self.assertEqual(a.calls[-1], ("music_assistant/transfer_queue", {"entity_id": own, "source_player": "media_player.krasnaia", "auto_play": True}))
        a.states["media_player.krasnaia"]["state"] = "idle"
        n = len(a.calls)
        a.handle(ROOT + "select", ('{"v":1,"player":"%s"}' % kitchen).encode())         # the kitchen plays its own
        a.states[own]["state"] = "playing"
        a.handle(ROOT + "select", ('{"v":1,"player":"%s"}' % own).encode())
        a.handle(ROOT + "select", ('{"v":1,"player":"%s"}' % kitchen).encode())         # both play: the choice is only whom the page shows
        self.assertEqual(len(a.calls), n)
        a.terminate()

    def test_a_playlist_made_on_the_spot(self):
        a = self.app
        p = "media_player.nickoscope32_audio_s3"
        def tracks(tag, n):
            return {"success": True, "result": {"response": {"tracks": [{"name": "%s %d" % (tag, i), "uri": "spotify://track/%s%d" % (tag, i), "artists": [{"name": "A"}]} for i in range(n)]}}}
        answers = [tracks("bossa", 8), tracks("samba", 3), tracks("bossa", 2)]
        calls = []
        def search(service, **data):
            a.calls.append((service, data))
            if service == "music_assistant/search":
                calls.append(data["name"]); return answers[len(calls) - 1]
            return {"success": True, "result": {}}
        a.call_service = search
        cmd(a, cmd="mix", id=7, q="bossa nova; jazz samba ;; getz")
        self.assertEqual(calls, ["bossa nova", "jazz samba", "getz"])
        service, data = a.calls[-1]
        self.assertEqual((service, data["entity_id"], data["media_type"], data["enqueue"]), ("music_assistant/play_media", p, "track", "replace"))
        self.assertEqual(data["media_id"][:4], ["spotify://track/bossa0", "spotify://track/samba0", "spotify://track/bossa1", "spotify://track/bossa2"])
        self.assertEqual(len(data["media_id"]), 11)                      # eight and three: the third search brought nothing new
        f = last(a, "found")[0]
        self.assertEqual((f["id"], f["n"], f["err"], f["list"][0]["n"], len(f["list"])), (7, 11, "", "A - bossa 0", 10))
        answers[:] = [tracks("x", 0)]; calls.clear(); n = len(a.calls)
        cmd(a, cmd="mix", id=8, q="nothing at all")
        self.assertEqual((last(a, "found")[0]["list"], [c[0] for c in a.calls[n:]]), ([], ["music_assistant/search"]))
        cmd(a, cmd="mix", id=9, q="x" * 201)
        self.assertEqual(last(a, "found")[0]["id"], 8)

    def test_a_playlist_is_kept_and_played_again(self):
        a = self.app
        def tracks(tag, n):
            return {"success": True, "result": {"response": {"tracks": [{"name": "%s %d" % (tag, i), "uri": "spotify://track/%s%d" % (tag, i), "artists": [{"name": "A"}]} for i in range(n)]}}}
        answers, calls = [tracks("bossa", 8)], []
        def search(service, **data):
            a.calls.append((service, data))
            if service == "music_assistant/search":
                calls.append(data["name"]); return answers[0]
            return {"success": True, "result": {}}
        a.call_service = search
        cmd(a, cmd="mix", id=7, q="bossa nova", name="Босса-нова")
        made = a.calls[-1][1]["media_id"]
        self.assertEqual(len(made), 8)
        answers[:] = [tracks("other", 8)]; calls.clear()
        cmd(a, cmd="mix", id=20, q="bossa nova", again=7)                 # the same tracks, and no search for them
        f = last(a, "found")[0]
        self.assertEqual((calls, a.calls[-1][1]["media_id"], f["id"], f["n"], f.get("fresh")), ([], made, 20, 8, None))
        b = make(mixes_file=a._mixes_file)                                 # the app started anew reads what was kept
        try:
            self.assertEqual([(m["id"], m["name"], len(m["tracks"])) for m in b._mixes], [(7, "Босса-нова", 8)])
        finally:
            b.terminate()
        cmd(a, cmd="mix", id=21, q="bossa nova", again=99)                # not kept any more: made anew from its words, under its id
        f = last(a, "found")[0]
        self.assertEqual((calls, f["id"], f["fresh"], a.calls[-1][1]["media_id"][0]), (["bossa nova"], 21, True, "spotify://track/other0"))
        self.assertEqual([m["id"] for m in a._mixes], [99, 7])
        for i in range(30, 30 + mm.MIX_KEPT):
            cmd(a, cmd="mix", id=i, q="bossa nova")
        self.assertEqual((len(a._mixes), a._mixes[0]["id"]), (mm.MIX_KEPT, 29 + mm.MIX_KEPT))
        n = count(a, "found")
        cmd(a, cmd="mix", id=60, q="bossa nova", again="7")
        self.assertEqual(count(a, "found"), n)

    def test_find_and_play(self):
        a = self.app
        p = "media_player.nickoscope32_audio_s3"
        a.results["music_assistant/search"] = {"success": True, "result": {"response": {
            "artists": [], "albums": [{"name": "Kind of Blue", "uri": "spotify://album/1", "artists": [{"name": "Miles Davis"}]}], "tracks": [],
            "radio": [{"name": "R%d " % i + "я" * 80, "uri": "radiobrowser://radio/%d" % i} for i in range(8)] + [{"name": "bad", "uri": "a b"}],
            "playlists": [{"name": "Jazzy Dinner", "uri": "spotify--x://playlist/37i"}, {"name": "POOL", "uri": "library://playlist/16"}]}}}
        cmd(a, cmd="find", id=77, q=" dinner jazz ", types=["radio", "playlist", "album", "video"])
        service, data = a.calls[-1]
        self.assertEqual((service, data), ("music_assistant/search", {"config_entry_id": "01KSTJEYV7QZEMM7CMJEWXVEHP", "name": "dinner jazz",
                                                                       "media_type": ["radio", "playlist", "album"], "limit": 6, "return_response": True}))
        got, retain, raw = last(a, "found")
        self.assertFalse(retain)
        self.assertLessEqual(len(raw), mm.PAYLOAD_MAX)
        self.assertEqual((got["id"], got["err"], [x["t"] for x in got["list"][:5]]), (77, "", ["radio", "playlist", "album", "radio", "playlist"]))
        self.assertEqual(got["list"][2], {"t": "album", "n": "Miles Davis - Kind of Blue", "u": "spotify://album/1"})
        self.assertTrue(all(len(x["n"].encode()) <= mm.FOUND_NAME_BYTES and " " not in x["u"] for x in got["list"]))
        n = count(a, "found")
        cmd(a, cmd="find", id="7", q="x"); cmd(a, cmd="find", id=7, q=""); cmd(a, cmd="find", id=7, q="x" * 121)
        self.assertEqual(count(a, "found"), n, "a malformed question gets no answer")
        a.results["music_assistant/search"] = RuntimeError("boom " + SECRET)
        cmd(a, cmd="find", id=78, q="x")
        self.assertEqual((last(a, "found")[0]["err"], last(a, "found")[0]["list"]), ("CALL_FAILED", []))
        self.assertFalse(any(SECRET in m for _, m in a.logs))
        cmd(a, cmd="play_uri", player=p, id="spotify--x://playlist/37i", type="playlist")
        self.assertEqual(a.calls[-1], ("music_assistant/play_media", {"entity_id": p, "media_id": "spotify--x://playlist/37i", "media_type": "playlist"}))
        before = len(a.calls)
        cmd(a, cmd="play_uri", player=p, id="spotify--x://playlist/37i", type="video"); cmd(a, cmd="play_uri", player=p, id="a b", type="radio")
        self.assertEqual(len(a.calls), before)
        cmd(a, cmd="select", player="media_player.yandex_station_u00c533009fayb")
        cmd(a, cmd="play_uri", player="media_player.yandex_station_u00c533009fayb", id="library://playlist/16", type="playlist")
        self.assertEqual(a._err, "NOT_MA")

    def test_queue_hands_over(self):
        a = self.app
        msg = types.SimpleNamespace(topic=ROOT + "cmd", payload=b'{"v":1,"cmd":"pause","player":"media_player.nickoscope32_audio_s3"}')
        a._on_message(a._mq, None, msg)
        a._on_message(a._mq, None, types.SimpleNamespace(topic=ROOT + "cmd", payload=b"x" * 600))   # oversized: dropped
        for _ in range(50):
            if any(c[0] == "media_player/media_pause" for c in a.calls):
                break
            time.sleep(0.05)
        self.assertIn(("media_player/media_pause", {"entity_id": "media_player.nickoscope32_audio_s3"}), a.calls)

    def test_no_favourites_without_an_entry(self):
        a = make(ma_config_entry_id=None)
        a._on_connect(a._mq, None, None, types.SimpleNamespace(is_failure=False), None)
        a._inbox.join()
        self.assertEqual(last(a, "favs")[0]["list"], [])
        self.assertFalse(any(c[0] == "music_assistant/get_library" for c in a.calls))
        a.terminate()

    def test_no_secret_in_the_log(self):
        a = self.app
        a.results["media_player/media_play"] = RuntimeError("password " + SECRET)
        cmd(a, cmd="play", player="media_player.nickoscope32_audio_s3")
        self.assertTrue(a.logs)
        self.assertFalse(any(SECRET in m for _, m in a.logs))


class Helpers(unittest.TestCase):
    def test_clip(self):
        self.assertEqual(mm.clip("Звезда", 5), "Зв")      # 4 bytes: a whole letter more would be 6
        self.assertEqual(mm.clip(None, 5), "")
        self.assertEqual(mm.clip("abc", 5), "abc")

    def test_state_words(self):
        self.assertEqual([mm.map_state(s) for s in ("buffering", "on", "standby", "unknown", None)],
                         ["playing", "idle", "off", "unavailable", "unavailable"])

    def test_kind(self):
        self.assertEqual(mm.kind_of({"media_content_id": "library://radio/2"}), "radio")
        self.assertEqual(mm.kind_of({"media_content_type": "channel"}), "radio")
        self.assertEqual(mm.kind_of({"media_content_id": "media-source://tts/cloud?message=hi"}), "tts")
        self.assertEqual(mm.kind_of({"media_content_type": "music", "media_content_id": "spotify://track/1"}), "music")

    def test_epoch(self):
        self.assertEqual(mm.epoch("2026-09-13T19:47:53.938864+00:00"), 1789328873)
        self.assertIsNone(mm.epoch("yesterday"))
        self.assertIsNone(mm.epoch(None))

    def test_fit(self):
        p = {"v": 1, "player": "media_player.x", "st": "playing", "title": "Я" * 400, "artist": "Я" * 400, "album": "Я" * 400, "ts": NOW}
        data = mm.fit_state(p)
        self.assertLessEqual(len(data), mm.PAYLOAD_MAX)
        json.loads(data)
        lst = {"v": 1, "ts": NOW, "list": [{"id": "radiobrowser://radio/" + "f" * 60, "name": "Я" * 23} for _ in range(40)]}
        data = mm.fit_list(lst)
        self.assertLessEqual(len(data), mm.PAYLOAD_MAX)
        self.assertGreater(len(json.loads(data)["list"]), 0)

    def test_response_shapes(self):
        items = [{"uri": "library://radio/1", "name": "A"}]
        for shape in ({"result": {"response": {"items": items}}}, {"response": {"items": items}}, {"items": items}):
            self.assertEqual(mm.response_items(shape), items)
        for shape in ({"success": False, "result": {"response": {"items": items}}}, None, [], {"result": 3}):
            self.assertIsNone(mm.response_items(shape))

    def test_same_state(self):
        a = {"v": 1, "player": "p", "st": "playing", "pos": 10, "pos_at": 1000, "ts": 1}
        self.assertTrue(mm.same_state(a, dict(a, pos=20, pos_at=1010, ts=2), 1020))
        self.assertFalse(mm.same_state(a, dict(a, pos=40, pos_at=1010), 1020))
        self.assertFalse(mm.same_state(a, dict(a, st="paused"), 1020))
        self.assertFalse(mm.same_state(a, {k: v for k, v in a.items() if k != "pos"}, 1020))
        self.assertFalse(mm.same_state(None, a, 1020))


if __name__ == "__main__":
    unittest.main(verbosity=1)
