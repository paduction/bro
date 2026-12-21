#!/usr/bin/env bash
# Usage: scripts/build.sh [dev|release] [ninja target, default: chrome] [ninja options, e.g. -k 0]
#   dev     : component build, fast incremental links — day-to-day work
#   release : official, optimized build — the one to benchmark and ship
# BRO_SHARED=1 keeps the Mac usable: fewer parallel jobs, lower CPU priority (slower build).
source "$(dirname "$0")/env.sh"

config="${1:-dev}"
target="${2:-chrome}"
[[ "$config" == dev || "$config" == release ]] || die "Config inconnue : $config (dev|release)"

out="out/$BRO_PLATFORM-$config"
cd "$CHROMIUM_SRC"
mkdir -p "$out"

# Rewrite args.gn only when it changed, so gn doesn't regenerate needlessly.
new_args="$(cat "$ARGS_DIR/common.gn" "$ARGS_DIR/$BRO_PLATFORM-$config.gn")"
if [[ ! -f "$out/args.gn" || "$(cat "$out/args.gn")" != "$new_args" ]]; then
  printf '%s\n' "$new_args" > "$out/args.gn"
  log "gn gen $out"
  gn gen "$out"
fi

if [[ "${BRO_SHARED:-}" == 1 ]]; then
  log "Mode partagé : 6 tâches en parallèle, priorité basse."
  ninja_cmd=(nice -n 15 autoninja -j 6)
else
  ninja_cmd=(autoninja)
fi

# The ad blocker's rules are bundled in the app: make them once if missing
# (scripts/adblock-lists.sh refreshes them).
if [[ "$target" == chrome && ( ! -f "$BRO_ROOT/app/adblock/data/filters.dat" ||
      ! -f "$BRO_ROOT/app/adblock/data/cosmetic.dat" ) ]]; then
  log "Règles anti-pub absentes : génération"
  "${ninja_cmd[@]}" -C "$out" ruleset_converter
  "$BRO_ROOT/scripts/adblock-lists.sh" "$config"
fi

log "Compilation de '$target' dans $out (la première fois : plusieurs heures)…"
time "${ninja_cmd[@]}" -C "$out" "$target" "${@:3}"
