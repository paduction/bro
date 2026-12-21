#!/usr/bin/env bash
# Usage: scripts/bench.sh [dev|release]
# Measures Bro's lightness against Chrome (scripts/bench.py); results in
# docs/bench/<date>-<config>.md. Takes about 5 minutes per browser: leave the
# Mac alone meanwhile, the browsers' windows come and go.
source "$(dirname "$0")/env.sh"

config="${1:-dev}"
app=$(ls -d "$CHROMIUM_SRC/out/$BRO_PLATFORM-$config"/*.app 2>/dev/null | grep -v ' Helper' | head -1)
[[ -n "$app" ]] || die "Aucune app dans out/$BRO_PLATFORM-$config : lancer scripts/build.sh $config"
browsers=("Bro ($config)=$app/Contents/MacOS/$(basename "$app" .app)")
chrome="/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"
[[ -x "$chrome" ]] && browsers+=("Chrome=$chrome")

mkdir -p "$BRO_ROOT/docs/bench"
"$BRO_PYTHON" "$BRO_ROOT/scripts/bench.py" \
  --out "$BRO_ROOT/docs/bench/$(date +%Y-%m-%d)-$config.md" "${browsers[@]}"
