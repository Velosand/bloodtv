#!/usr/bin/env bash
# Paradev teardown: quits this workspace's BloodTV, including one started with `open`.
# Matches the full executable path, so other workspaces and /Applications are left alone.
set -euo pipefail

cd "$(dirname "$0")/.."
app_bin="$(pwd -P)/build/BloodTV.app/Contents/MacOS/bloodtv"

ps -axww -o pid=,command= | while read -r pid command; do
  if [[ "$command" == "$app_bin" || "$command" == "$app_bin "* ]]; then
    kill "$pid" 2>/dev/null || true
    echo "Stopped BloodTV ($pid)"
  fi
done
