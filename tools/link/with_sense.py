"""After the panel's build: the XIAO's firmware beside it.

firmware-full.bin   xiao/dist/xiao.img, then firmware.bin: one file for /update that brings both (src/link/sense_image.h)
firmware.bin        the panel's alone, half the size: enough when the XIAO's has not changed
A USB upload writes the image into the partition "sense" as well."""
import csv, pathlib

Import("env")                                       # noqa: F821 - SCons gives it
ROOT = pathlib.Path(env.subst("$PROJECT_DIR"))      # noqa: F821
IMG = ROOT / "xiao/dist/xiao.img"
rows = csv.reader(l for l in (ROOT / env.GetProjectOption("board_build.partitions")).read_text().splitlines() if l and l[0] != "#")      # noqa: F821
at = next(r[3].strip() for r in rows if r[0].strip() == "sense")
env.Append(FLASH_EXTRA_IMAGES=[(at, str(IMG))])     # noqa: F821 - for idedata.json, which release.py reads
# The platform has already put the images it knew into the upload's command: seen 2026-12-26, a move that wrote four of five.
if "upload" in map(str, COMMAND_LINE_TARGETS):      # noqa: F821
    env.Append(UPLOADERFLAGS=[at, str(IMG)])        # noqa: F821


def full(target, source, env):
    app = pathlib.Path(env.subst("$BUILD_DIR/${PROGNAME}.bin"))
    out = app.with_name("firmware-full.bin")
    out.write_bytes(IMG.read_bytes() + app.read_bytes())
    print(f"{out.name}: {out.stat().st_size} B, the panel's {app.stat().st_size}")


env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", full)      # noqa: F821
