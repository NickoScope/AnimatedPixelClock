#!/bin/bash
# synth_test.sh: the synthesizer and its last stage, on this computer
set -e
cd "$(dirname "$0")/../.."; O=$(mktemp -d); trap 'rm -rf "$O"' EXIT; bash tools/sound/build.sh "$O/render" >/dev/null 2>&1; L=${TMPDIR:-/tmp}/panel-sound-obj
I="-DMICRO_FLAC_DISABLE_OGG -Ilib/micro_flac/include -Ilib/ns32_synth/src -Ilib/pvaac/src -Ilib/micro_mp3/include"
c++ -g -O2 -Wall -Wextra -std=gnu++17 $I src/sound/snd_stream.cpp src/sound/snd_core.cpp src/chimes/bells.cpp src/sound/radio_proto.cpp tools/sound/synth_test.cpp "$L"/*.o -o "$O/t" && "$O/t" && python3 tools/sound/guide_notes_test.py "$O/render"
