#!/usr/bin/env python3
"""The rules of festive screens, and that the page is not stale: exit 1 when something is wrong."""
import pathlib, subprocess, sys, tempfile
H = pathlib.Path(__file__).resolve().parent
with tempfile.TemporaryDirectory() as t:
    exe = pathlib.Path(t) / "holiday_test"
    subprocess.run(["c++", "-std=c++17", "-Wall", "-o", str(exe), str(H / "holiday_host_test.cpp")], check=True)
    a = subprocess.run([str(exe)])
b = subprocess.run([sys.executable, str(H / "make_page.py"), "--check"])
sys.exit(1 if a.returncode or b.returncode else 0)
