#!/bin/sh
# The whole chain on this computer with a scripted server in place of Claude: live aircraft and air quality,
# one read of the panel, a scene refused, corrected and accepted. No key, no cost.
cd "$(dirname "$0")/.."
D=$(mktemp -d); python3 test/fake_claude.py > "$D/port" 2> "$D/log" & P=$!
trap 'kill $P 2>/dev/null; rm -rf "$D"' EXIT
for i in 1 2 3 4 5 6 7 8 9 10; do [ -s "$D/port" ] && break; sleep 0.3; done
ANTHROPIC_API_KEY=sk-ant-test-000000000000000000 AGENT_BASE_URL="http://127.0.0.1:$(cat "$D/port")" host/panel_agent "Что летит надо мной?"
rc=$?; cat "$D/log"; exit $rc
