"""The XIAO's firmware travels with the panel's and lies in a partition of its own (src/link/sense_image.h); this keeps it fresh.

As an extra script of the panel's build (platformio.ini) it runs before every `pio run`: if anything the XIAO's
firmware is made of has changed since xiao/dist/xiao.img was made, it is built again first. If that fails, so does
the panel's build: an old firmware never goes in unnoticed.

    python3 tools/link/xiao_build.py            build it now, if it is not fresh
    python3 tools/link/xiao_build.py --check    exit 1 if it is not fresh (the pre-commit hook asks this)

xiao.img is that firmware packed, for the face models doubled it: 64 bytes that src/link/sense_image.cpp reads (their
struct is in its .h), then raw deflate. xiao/dist/xiao.made holds two SHA-256: of the sources and of the xiao.img made of them."""
import hashlib, os, pathlib, shutil, struct, subprocess, sys, zlib

try:
    Import("env")                                   # noqa: F821 - SCons gives it
    ENV = env                                       # noqa: F821
    ROOT = pathlib.Path(ENV.subst("$PROJECT_DIR"))
except NameError:
    ENV = None
    ROOT = pathlib.Path(__file__).resolve().parents[2]
XIAO, IMG, MADE = ROOT / "xiao", ROOT / "xiao/dist/xiao.img", ROOT / "xiao/dist/xiao.made"


def sources():
    files = [XIAO / "platformio.ini", ROOT / "src/link/link_proto.h", ROOT / "src/audio/audio_dsp.h", ROOT / "src/audio/audio_dsp.cpp"]
    for d in ("src", "lib", "include"):
        files += [f for f in (XIAO / d).rglob("*") if f.is_file() and f.suffix != ".md" and not f.name.startswith(".")]
    h = hashlib.sha256()
    for f in sorted(files, key=lambda f: f.relative_to(ROOT).as_posix()):
        h.update(f.relative_to(ROOT).as_posix().encode() + b"\0" + hashlib.sha256(f.read_bytes()).digest())
    return h.hexdigest()


def fresh():
    if not IMG.exists() or not MADE.exists():
        return False
    return MADE.read_text().split() == [sources(), hashlib.sha256(IMG.read_bytes()).hexdigest()]


def build():
    print("xiao: its sources have changed, building its firmware first", flush=True)
    of = sources()
    # A build inside a build: PlatformIO's own variables of the outer one must not reach it.
    e = {k: v for k, v in os.environ.items() if not k.startswith(("PLATFORMIO_", "PIO"))}
    e["OBJC_DISABLE_INITIALIZE_FORK_SAFETY"] = "YES"      # macOS kills a forked Python otherwise
    e["no_proxy"] = "*"
    pio = pathlib.Path.home() / ".platformio/penv/bin/pio"
    if ENV:
        cmd = [ENV.subst("$PYTHONEXE"), "-m", "platformio"]
    else:
        cmd = [str(pio) if pio.exists() else shutil.which("pio") or "pio"]
    r = subprocess.run(cmd + ["run", "-d", str(XIAO)], env=e, capture_output=True, text=True)
    made = XIAO / ".pio/build/xiao/firmware.bin"
    if r.returncode or not made.exists():
        print((r.stdout + r.stderr)[-4000:])
        print("xiao: its firmware did not build, so the panel's is not built either")
        return False
    if sources() != of:
        print("xiao: its sources changed while it was being built, build again")
        return False
    raw = made.read_bytes()
    z = zlib.compressobj(9, zlib.DEFLATED, -15, 9)
    packed = z.compress(raw) + z.flush()
    assert raw[32:36] == b"\x32\x54\xcd\xab" and zlib.decompress(packed, -15) == raw       # esp_app_desc_t stands at 32
    IMG.parent.mkdir(exist_ok=True)
    IMG.write_bytes(struct.pack("<8sII32s8sI4x", b"XIAOZ1", len(raw), len(packed), hashlib.sha256(raw).digest(), raw[176:184], zlib.crc32(packed)) + packed)
    MADE.write_text(of + "\n" + hashlib.sha256(IMG.read_bytes()).hexdigest() + "\n")
    print(f"xiao: {IMG.relative_to(ROOT)}, {IMG.stat().st_size} B of {len(raw)}", flush=True)
    return True


if ENV:
    if not ENV.IsIntegrationDump() and not ENV.GetOption("clean") and not fresh() and not build():
        ENV.Exit(1)
elif "--check" in sys.argv:
    sys.exit(0 if fresh() else 1)
elif fresh():
    print("xiao: fresh")
else:
    sys.exit(0 if build() else 1)
