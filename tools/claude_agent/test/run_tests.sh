#!/bin/sh
# Host tests of the panel's agent: no key, no network, no panel. e2e.sh adds the live data.
set -e
cd "$(dirname "$0")/.."; B=$(mktemp -d); trap 'rm -rf "$B"' EXIT; C=${CXX:-c++}
(cd ../../src/agent/core && shasum -a 256 -c SHA256SUMS --status) || { echo "core/ differs from oracle_core v0.4"; exit 1; }
for f in ../../src/agent/core/*.cpp ../../src/agent/panel/*.cpp; do $C -std=gnu++11 -Wall -Wextra -Wshadow -I../../src/agent/core -I../../src/agent/panel -fno-exceptions -fno-rtti -fsyntax-only "$f"; done
$C -std=gnu++17 -g -O1 -Wall -Wextra -I../../src/agent/core -I../../src/agent/panel -fsanitize=address,undefined -fno-sanitize-recover=undefined ../../src/agent/core/*.cpp test/fake.cpp ../../src/agent/panel/*.cpp test/panel_test.cpp -o "$B/t"
"$B/t"
$C -std=c++11 -Wall -Wextra -fsanitize=address,undefined -I../../src/agent/panel -I../../src/agent/core test/quick_test.cpp ../../src/agent/panel/quick.cpp -o "$B/q" && "$B/q"
$C -std=c++17 -g -O1 -Wall -Wextra -fsanitize=address,undefined -I../../src/agent/panel -I../../src/agent/core test/tasks_test.cpp ../../src/agent/panel/tasks.cpp ../../src/agent/panel/tasks_words.cpp ../../src/agent/core/orc_json.cpp ../../src/agent/core/orc_mem.cpp -o "$B/k" && "$B/k"
$C -std=c++17 -g -O1 -Wall -Wextra -fsanitize=address,undefined -I../../src/agent/panel -I../../src/agent/core test/links_test.cpp ../../src/agent/panel/links.cpp ../../src/agent/core/orc_json.cpp ../../src/agent/core/orc_mem.cpp ../../src/agent/core/orc_stream.cpp -o "$B/l" && "$B/l"
[ -x ../luasim/fxhost ] || python3 host/scene_try.py --build >/dev/null
$C -std=c++11 -Wall -Wextra -fsanitize=address,undefined ../link/ap_choice_test.cpp -o "$B/ap" && "$B/ap"
$C -std=c++11 -Wall -Wextra -fsanitize=address,undefined ../link/cam_watch_test.cpp -o "$B/cw" && "$B/cw"
$C -std=gnu++11 -Wall -Wextra -fsanitize=address,undefined -I../../src/agent/panel -I../../src/agent/core test/look_test.cpp -o "$B/lk" && "$B/lk"
$C -std=gnu++11 -Wall -Wextra -fsanitize=address,undefined -I../../src/agent/panel -I../../src/agent/core test/screen_edit_test.cpp ../../src/agent/core/orc_json.cpp ../../src/agent/core/orc_mem.cpp -o "$B/se" && "$B/se"
$C -std=c++11 -Wall -Wextra -fsanitize=address,undefined ../luasim/order_test.cpp -o "$B/or" && "$B/or"
$C -std=c++11 -Wall -Wextra -fsanitize=address,undefined ../link/ld2410_test.cpp -o "$B/ld" && "$B/ld"
$C -std=c++11 -Wall -Wextra -fsanitize=address,undefined ../link/seen_week_test.cpp -o "$B/sw" && "$B/sw"
python3 test/sdk_check.py
python3 test/guide_check.py
python3 test/functions_check.py
$C -std=c++11 -g -Wall -Wextra -fsanitize=address,undefined -I../../src/agent/panel test/guide_book_test.cpp ../../src/agent/panel/panel_guide.cpp -o "$B/b" && "$B/b"
$C -std=c++11 -g -Wall -Wextra -fsanitize=address,undefined test/guide_merge_test.cpp -o "$B/g" && "$B/g"
python3 ../web_assets_gen.py --check
python3 ../sky/check_sky.py
$C -std=c++11 -Wall -Wextra -fsanitize=address,undefined ../web/whole_request_test.cpp -o "$B/wr" && "$B/wr"
AJ=$(ls -d ../../.pio/libdeps/*/ArduinoJson/src | head -1); $C -std=c++17 -g -O1 -Wall -Wextra -fsanitize=address,undefined -isystem "$AJ" ../transit/transit_host.cpp ../../src/transit/transit.cpp ../../src/transit/scenes.cpp -o "$B/tr" && "$B/tr" check
$C -std=c++17 -g -O1 -Wall -Wextra -fsanitize=address,undefined ../chimes/chimes_host.cpp ../../src/chimes/bells.cpp -o "$B/ch" && "$B/ch" check
