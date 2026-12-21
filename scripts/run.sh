#!/usr/bin/env bash
# Usage: scripts/run.sh [dev|release] [extra Chromium flags…]
# Runs the built browser with a throwaway profile, never your real one.
source "$(dirname "$0")/env.sh"

config="${1:-dev}"
shift || true
profile="$BRO_ROOT/.profiles/$config"
mkdir -p "$profile"

if [[ "$BRO_PLATFORM" == mac ]]; then
  # The out dir also holds "<Name> Helper (…).app" bundles; we want the main app.
  app=$(ls -d "$CHROMIUM_SRC/out/mac-$config"/*.app 2>/dev/null | grep -v ' Helper' | head -1)
  [[ -n "$app" ]] || die "Aucune app dans out/mac-$config : lancer scripts/build.sh $config"
  exec "$app/Contents/MacOS/$(basename "$app" .app)" --user-data-dir="$profile" "$@"
else
  exec "$CHROMIUM_SRC/out/win-$config/chrome.exe" --user-data-dir="$profile" "$@"
fi
