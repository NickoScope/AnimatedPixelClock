#!/usr/bin/env python3
"""Host test of src/sky/sky_model.h: who is who, what is read of adsb.fi's answer, the pace. Needs one PlatformIO build, for ArduinoJson.

    python3 tools/sky/check_sky.py [recorded answer.json ...]"""
import pathlib, subprocess, sys, tempfile
HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parents[1]
libs = sorted((ROOT / ".pio/libdeps").glob("*/ArduinoJson/src"))
if not libs: sys.exit("check_sky: ArduinoJson is not unpacked yet - run one `pio run -e matrix-waveshare-rgb` first")
with tempfile.TemporaryDirectory() as t:
    subprocess.run(["c++", "-std=c++17", "-g", "-O1", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined", "-I", str(ROOT / "src/sky"), "-isystem", str(libs[0]),
                    str(HERE / "sky_host_test.cpp"), "-o", t + "/t"], check=True)
    sys.exit(subprocess.run([t + "/t", *sys.argv[1:]]).returncode)
