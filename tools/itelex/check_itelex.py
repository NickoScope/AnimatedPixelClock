#!/usr/bin/env python3
"""src/itelex against itself, on this computer: two stations in one program, under the sanitizers.

  python3 tools/itelex/check_itelex.py [folder of NickoScope-Telex]      default: the one PlatformIO has fetched, or ../NickoScope-Telex"""
import pathlib, subprocess, sys, tempfile
R = pathlib.Path(__file__).resolve().parents[2]
L = [pathlib.Path(a) for a in sys.argv[1:]] + [R.parent / "NickoScope-Telex"] + sorted(R.glob(".pio/libdeps/*/NickoScope-Telex"))      # the working copy beside this one first
lib = next((p / "src" for p in L if (p / "src/itx_session.h").exists()), None)
if not lib: sys.exit("check_itelex: NickoScope-Telex is not here")
with tempfile.TemporaryDirectory() as t:
    exe = pathlib.Path(t, "t")
    subprocess.run(["c++", "-std=gnu++11", "-O1", "-g", "-Wall", "-Wextra", "-fsanitize=address,undefined", "-fno-sanitize-recover", f"-I{lib}", f"-I{R/'src/itelex'}",
                    str(R / "tools/itelex/call_test.cpp"), str(R / "src/itelex/telex_call.cpp"), str(R / "src/itelex/telex_auth.cpp"), *map(str, sorted(lib.glob("itx_*.cpp"))), "-o", str(exe)], check=True)
    rc = subprocess.run([str(exe)]).returncode
    # a voice and a picture between two Sense modules: src/link/call_media.h
    exe3 = pathlib.Path(t, "m")
    subprocess.run(["c++", "-std=gnu++11", "-O1", "-g", "-Wall", "-Wextra", "-fsanitize=address,undefined", "-fno-sanitize-recover", f"-I{R/'src/link'}", str(R / "tools/itelex/media_test.cpp"), "-o", str(exe3)], check=True)
    rc = rc or subprocess.run([str(exe3)]).returncode
    # certificates: keys and papers from the owner's own tool, OpenSSL in the chip's place
    ca = lib.parent / "tools/ca/ca.py"; ssl = pathlib.Path("/opt/homebrew/opt/openssl@3")
    if not ca.exists() or not ssl.exists(): print("certificates not tried: no tools/ca/ca.py in the library, or no OpenSSL"); sys.exit(rc)
    k = pathlib.Path(t, "k"); run = lambda *a: subprocess.run([sys.executable, str(ca), *map(str, a)], check=True, capture_output=True)
    run("--dir", k / "ca", "init"); run("--dir", k / "other", "init")
    for who in ("a", "b", "s", "x"): run("device-key", k / who)
    issue = lambda d, name, number, level, pub, out: run("--dir", k / d, "issue", "--number", number, "--name", name, "--level", level, "--pub", k / pub / "device.pub", "--out", k / out)
    issue("ca", "КУХНЯ", 10101, "family", "a", "a.nkc"); issue("ca", "СЫН", 10201, "family", "b", "b.nkc"); issue("ca", "ГОСТЬ", 10901, "strangers", "s", "s.nkc")
    issue("other", "СЫН", 10201, "family", "x", "forged.nkc")
    run("device-key", k / "n"); issue("ca", "СЫН", 10201, "family", "n", "b2.nkc"); (k / "b2.key").write_bytes((k / "n" / "device.key").read_bytes())
    run("device-key", k / "e", "--p256"); issue("ca", "ТЕЛЕФОН", 10601, "family", "e", "e.nkc"); (k / "e.key").write_bytes((k / "e" / "device.key").read_bytes())      # a key of the kind a telephone keeps
    for who, key in (("a", "a"), ("b", "b"), ("s", "s"), ("forged", "x"), ("thief", "x")): (k / (who + ".key")).write_bytes((k / key / "device.key").read_bytes())
    (k / "thief.nkc").write_bytes((k / "b.nkc").read_bytes())
    for d in ("ca", "other"): (k / ("root.pub" if d == "ca" else "other.pub")).write_bytes((k / d / "root.pub").read_bytes())
    exe2 = pathlib.Path(t, "a")
    subprocess.run(["c++", "-std=gnu++11", "-O1", "-g", "-Wall", "-Wextra", "-Wno-deprecated-declarations", "-fsanitize=address,undefined", "-fno-sanitize-recover", f"-I{lib}", f"-I{R/'src/itelex'}", f"-I{ssl/'include'}",
                    str(R / "tools/itelex/auth_test.cpp"), str(R / "src/itelex/telex_call.cpp"), str(R / "src/itelex/telex_auth.cpp"), *map(str, sorted(lib.glob("itx_*.cpp"))), f"-L{ssl/'lib'}", "-lcrypto", "-o", str(exe2)], check=True)
    exe4 = pathlib.Path(t, "s")
    subprocess.run(["c++", "-std=gnu++11", "-O1", "-g", "-Wall", "-Wextra", "-fsanitize=address,undefined", "-fno-sanitize-recover", f"-I{R/'src/link'}", f"-I{ssl/'include'}",
                    str(R / "tools/itelex/seal_test.cpp"), f"-L{ssl/'lib'}", "-lcrypto", "-o", str(exe4)], check=True)
    rc = rc or subprocess.run([str(exe4)]).returncode
    sys.exit(rc or subprocess.run([str(exe2), str(k)]).returncode)
