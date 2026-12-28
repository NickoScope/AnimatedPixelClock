#!/bin/bash
# build.sh [out] [extra flags]: tools/sound/render, the libraries kept in objects
set -e
cd "$(dirname "$0")/../.."; O=${TMPDIR:-/tmp}/panel-sound-obj$SAN; mkdir -p "$O"; F="-O2 -g -w -std=gnu++17 -fwrapv $SANFLAGS"
I="-DMICRO_FLAC_DISABLE_OGG -Ilib/micro_flac/include -Ilib/micro_flac/src -Ilib/ns32_synth/src -Ilib/pvaac/src -Ilib/micro_mp3/include -Ilib/micro_mp3/src -Ilib/micro_mp3/src/opencore-mp3dec -Ilib/micro_mp3/src/opencore-mp3dec/oscl"
export F I O
# an object older than any header is of another shape: 28 Dec 2026 a test fell on one
find lib/ns32_synth/src -name "*.h" -newer "$O/.headers" 2>/dev/null | grep -q . && rm -f "$O"/*ns32_synth*.o; [ -f "$O/.headers" ] || rm -f "$O"/*ns32_synth*.o; touch "$O/.headers"
for f in lib/micro_flac/src/*.cpp lib/ns32_synth/src/*.cpp lib/pvaac/src/*.cpp lib/micro_mp3/src/*.cpp lib/micro_mp3/src/opencore-mp3dec/*.cpp; do echo "$f"; done | xargs -P 8 -n 1 sh -c 'o=$O/$(echo $0 | tr / _).o; [ $o -nt $0 ] || c++ $F $I -c $0 -o $o'
c++ -g -O2 -Wall -Wextra -std=gnu++17 $SANFLAGS $I src/sound/snd_stream.cpp src/sound/snd_core.cpp src/chimes/bells.cpp src/sound/radio_proto.cpp tools/sound/render.cpp "$O"/*.o -o "${1:-tools/sound/render}"
[ "${SLIM:-}" ] && c++ -g -O2 -w -std=gnu++17 $SANFLAGS $I src/sound/snd_stream.cpp src/sound/snd_core.cpp src/chimes/bells.cpp src/sound/radio_proto.cpp src/sound/slim.cpp tools/sound/slim_host.cpp "$O"/*.o -o tools/sound/slim_host || true
