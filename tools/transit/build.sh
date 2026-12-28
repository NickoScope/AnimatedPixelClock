#!/bin/sh
# tools/transit/trhost: the panel's Lua with `tr`, on this computer. trhost script.lua frames out.raw --old a.raw --new b.raw [--panel-limits]
set -e
cd "$(dirname "$0")/../.."; O=${TMPDIR:-/tmp}/trhost-obj$SAN; mkdir -p "$O"; L=src/lua/vendor/lua
for f in $L/*.c; do case $f in */lua.c|*/luac.c) ;; *) echo "$f";; esac; done | O=$O L=$L xargs -P 8 -n 1 sh -c 'o=$O/$(basename $0).o; [ $o -nt $0 ] || cc -O2 -w -DLUAI_MAXCCALLS=20 $SANFLAGS -I$L -c $0 -o $o'
G=$(ls -d .pio/libdeps/*/Adafruit\ GFX\ Library | head -1)
c++ -std=c++17 -O2 -g -Wall -Wextra -Wno-unused-function -Wno-unused-parameter -Wno-missing-field-initializers $SANFLAGS -DFXHOST_TRANSIT -Isrc/lua -Itools/luasim/host -I"$G" -I$L src/lua/lua_fx.cpp src/lua/lua_px.cpp src/lua/nslua_sandbox.cpp src/transit/transit.cpp src/transit/shader.cpp src/transit/tr_lua.cpp tools/luasim/fxhost.cpp "$O"/*.o -o "${1:-tools/transit/trhost}"
