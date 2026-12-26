#!/usr/bin/env python3
"""Screens the panel's agent drew and the owner wants in the gallery.

The agent (or its page) turns a drawing into a screen of the panel and, when
asked, marks it "-- @gallery wish". The panel has no key for GitHub and the
gallery is public, so nothing leaves by itself: this lists the marked screens
and, one at a time and after the owner's yes, publishes one.

    python3 tools/agent/agent_screens.py 192.168.4.107
    python3 tools/agent/agent_screens.py 192.168.4.107 get NAME out.lua
    python3 tools/agent/agent_screens.py 192.168.4.107 publish NAME \\
        --name-en "Night sea" --about-en "What it shows, a sentence or two." [--dry-run]

publish goes through tools/agent/gallery.py: the panel's own checks, 300 frames
in the simulator, a preview, one commit to gallery/. Exit codes are its own.
"""
import argparse
import json
import pathlib
import re
import sys
import tempfile
import time
import urllib.error
import urllib.parse
import urllib.request

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
WISH, BY = "-- @gallery wish", "-- @by agent"


def get(panel, path):
    for turn in range(8):                    # one page at a time: 503 while another is on its way
        try:
            return urllib.request.urlopen(f"http://{panel}{path}", timeout=20).read()
        except urllib.error.HTTPError as e:
            if e.code != 503 or turn == 7:
                raise
            time.sleep(0.6)


def source(panel, stem):
    return get(panel, "/api/lua/source?name=" + urllib.parse.quote(stem)).decode()


def head(text):
    """The comment lines above the script."""
    out = []
    for l in text.splitlines():
        if not l.startswith("--"):
            break
        out.append(l)
    return out


def tag(text, key):
    return " ".join(l.split(None, 2)[2] for l in head(text) if l.startswith(f"-- @{key} "))


def stems(panel):
    return [e["name"] for e in json.loads(get(panel, "/api/lua"))["uploaded"]["scripts"]]


def ready(text, name_en, about_en):
    """The script for the gallery: no wish any more, and the words in English too."""
    keep = [l for l in text.splitlines() if l.strip() != WISH]
    at = next(i for i, l in enumerate(keep) if l.startswith("-- @name.ru"))
    return "\n".join(keep[:at] + [f"-- @name.en {name_en}", f"-- @about.en {about_en}"] + keep[at:]) + "\n"


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("panel")
    ap.add_argument("what", nargs="?", default="list", choices=["list", "get", "publish"])
    ap.add_argument("name", nargs="?")
    ap.add_argument("out", nargs="?")
    ap.add_argument("--name-en")
    ap.add_argument("--about-en")
    ap.add_argument("--dry-run", action="store_true")
    a = ap.parse_args()
    if a.what == "list":
        n = 0
        for s in stems(a.panel):
            t = source(a.panel, s)
            if BY in head(t):
                n += 1
                print(f"{s}: {tag(t, 'name.ru')}{', FOR THE GALLERY' if WISH in head(t) else ''}\n    {tag(t, 'about.ru')}")
        print(f"{n} of the agent's screens")
        return 0
    if not a.name or not re.fullmatch(r"[A-Za-z0-9_]{1,24}", a.name):
        ap.error("the name of a screen")
    text = source(a.panel, a.name)
    if BY not in head(text):
        print(f"{a.name} was not drawn by the agent")
        return 2
    if a.what == "get":
        pathlib.Path(a.out or a.name + ".lua").write_text(text, encoding="utf-8")
        return 0
    if WISH not in head(text):
        print(f"{a.name}: the owner has not put it aside for the gallery")
        return 2
    if not a.name_en or not a.about_en:
        ap.error("--name-en and --about-en: the gallery is in two languages")
    import gallery  # noqa: PLC0415
    f = pathlib.Path(tempfile.mkdtemp()) / f"{a.name}.lua"
    f.write_text(ready(text, a.name_en, a.about_en), encoding="utf-8")
    try:
        remote, branch = gallery.target()
        print(gallery.publish(a.name.lower(), a.about_en, by="agent", file=f, remote=remote, branch=branch, dry=a.dry_run))
    except gallery.Refused as e:
        print(e)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main())
