#!/usr/bin/env python3
"""src/holiday/holidays.html from holidays.in.html and screen.lua (the screen the page fills in).

    make_page.py            write it
    make_page.py --check    exit 1 if it is stale"""
import pathlib, sys
D = pathlib.Path(__file__).resolve().parents[2] / "src/holiday"
lua = (D / "screen.lua").read_text(encoding="utf-8")
assert "</script" not in lua and ')LIT"' not in lua
page = (D / "holidays.in.html").read_text(encoding="utf-8")
assert page.count("@@LUA@@") == 1
out = page.replace("@@LUA@@", lua)
dst = D / "holidays.html"
if "--check" in sys.argv:
    sys.exit(0 if dst.exists() and dst.read_text(encoding="utf-8") == out else (print("stale: holidays.html") or 1))
dst.write_text(out, encoding="utf-8")
