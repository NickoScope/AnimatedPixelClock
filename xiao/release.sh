#!/bin/sh
# Builds the XIAO's firmware and puts it where the panel's build takes it from: xiao/dist/xiao.bin.
set -e
cd "$(dirname "$0")"
PIO=${PIO:-$HOME/.platformio/penv/bin/pio}
OBJC_DISABLE_INITIALIZE_FORK_SAFETY=YES no_proxy='*' "$PIO" run >/dev/null
mkdir -p dist
cp .pio/build/xiao/firmware.bin dist/xiao.bin
grep -o 'XIAO_FW=[^ ]*' platformio.ini
shasum -a 256 dist/xiao.bin
