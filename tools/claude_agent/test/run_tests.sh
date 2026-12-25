#!/bin/sh
# Host tests of the panel's agent: no key, no network, no panel. e2e.sh adds the live data.
set -e
cd "$(dirname "$0")/.."; B=$(mktemp -d); trap 'rm -rf "$B"' EXIT; C=${CXX:-c++}
(cd core && shasum -a 256 -c SHA256SUMS --status) || { echo "core/ differs from oracle_core v0.4"; exit 1; }
for f in core/src/*.cpp panel/*.cpp; do $C -std=gnu++11 -Wall -Wextra -Wshadow -Icore/src -Ipanel -fno-exceptions -fno-rtti -fsyntax-only "$f"; done
$C -std=gnu++17 -g -O1 -Wall -Wextra -Icore/src -Ipanel -fsanitize=address,undefined -fno-sanitize-recover=undefined core/src/*.cpp core/test/fake.cpp panel/*.cpp test/panel_test.cpp -o "$B/t"
"$B/t"
