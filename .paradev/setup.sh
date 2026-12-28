#!/usr/bin/env bash
# Paradev setup: prepares a new workspace. Safe to run again.
set -euo pipefail

cd "$(dirname "$0")/.."
export PATH="$HOME/.blood/bin:$PATH"

if ! command -v blood >/dev/null 2>&1; then
  echo "error: Blood is not installed. See \"Build From Source\" in README.md." >&2
  exit 1
fi

version="$(sed -n 's/^[[:space:]]*toolchain:[[:space:]]*"\([^"]*\)".*/\1/p' workspace.blood | head -n 1)"
if [[ -n "$version" && ! -d "$HOME/.blood/toolchains/v$version" ]]; then
  blood toolchain install "$version"
fi

# Android's Gradle dependencies are left to scripts/build_android.
blood pkg fetch
