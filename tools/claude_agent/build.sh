#!/bin/sh
# The agent on this computer: the core, the panel's tools, live data. Needs curl and a C++ compiler.
set -e
cd "$(dirname "$0")"
(cd core && shasum -a 256 -c SHA256SUMS --status) || { echo "core/ differs from oracle_core v0.4: change it there, not here"; exit 1; }
${CXX:-c++} -std=gnu++17 -O2 -Wall -Wextra -Icore/src -Ipanel core/src/*.cpp panel/*.cpp host/panel_agent.cpp -o host/panel_agent
python3 host/scene_try.py --build >/dev/null
echo "ready: ./ask.sh"
