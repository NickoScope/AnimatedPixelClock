#!/bin/sh
# Ask the panel's agent. The key comes from ANTHROPIC_API_KEY or from the macOS Keychain; put it there once, in a
# terminal of your own (it asks for the key and does not show it):
#   security add-generic-password -a "$USER" -s panel-agent-anthropic -w
cd "$(dirname "$0")"
[ -x host/panel_agent ] || ./build.sh || exit 1
if [ -z "$ANTHROPIC_API_KEY" ]; then
  ANTHROPIC_API_KEY=$(security find-generic-password -s panel-agent-anthropic -w 2>/dev/null) || {
    echo "Нет ключа Anthropic. Один раз выполните: security add-generic-password -a \"\$USER\" -s panel-agent-anthropic -w"; exit 1; }
  export ANTHROPIC_API_KEY
fi
exec host/panel_agent "$@"
