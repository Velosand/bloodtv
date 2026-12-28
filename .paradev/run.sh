#!/usr/bin/env bash
# Paradev Run button: builds the macOS app and runs it in the foreground, with logs in the pane.
# Uses the full bundle because its Info.plist is what allows plain-HTTP streams.
# An optional argument is a playlist file or URL.
set -euo pipefail

cd "$(dirname "$0")/.."
./scripts/bundle

# The app keeps its library and cache under $HOME. Each workspace gets its own, so a test build
# never writes to the real library. Set only here: the build above needs the real ~/.blood.
dev_home="$(pwd -P)/build/dev-home"
mkdir -p "$dev_home"
exec env HOME="$dev_home" "$(pwd -P)/build/BloodTV.app/Contents/MacOS/bloodtv" "$@"
