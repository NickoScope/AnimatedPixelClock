#!/usr/bin/env python3
"""src/itelex against itself, on this computer: two stations in one program, under the sanitizers.

  python3 tools/itelex/check_itelex.py [folder of NickoScope-Telex]      default: the one PlatformIO has fetched, or ../NickoScope-Telex"""
import pathlib, subprocess, sys, tempfile
R = pathlib.Path(__file__).resolve().parents[2]
L = [pathlib.Path(a) for a in sys.argv[1:]] + sorted(R.glob(".pio/libdeps/*/NickoScope-Telex")) + [R.parent / "NickoScope-Telex"]
lib = next((p / "src" for p in L if (p / "src/itx_session.h").exists()), None)
if not lib: sys.exit("check_itelex: NickoScope-Telex is not here")
with tempfile.TemporaryDirectory() as t:
    exe = pathlib.Path(t, "t")
    subprocess.run(["c++", "-std=gnu++11", "-O1", "-g", "-Wall", "-Wextra", "-fsanitize=address,undefined", "-fno-sanitize-recover", f"-I{lib}", f"-I{R/'src/itelex'}",
                    str(R / "tools/itelex/call_test.cpp"), str(R / "src/itelex/telex_call.cpp"), *map(str, sorted(lib.glob("itx_*.cpp"))), "-o", str(exe)], check=True)
    sys.exit(subprocess.run([str(exe)]).returncode)
