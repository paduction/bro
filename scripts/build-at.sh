#!/usr/bin/env bash
# Usage: scripts/build-at.sh HH:MM|now [dev|release]
# Waits until the next HH:MM (or not, with "now"), then runs scripts/build.sh, keeping the Mac
# awake the whole time. BRO_SHARED=1 is passed through (see scripts/build.sh).
# BRO_BENCH_AFTER=1 runs scripts/bench.sh once the build succeeds (it refuses
# to measure while the session is locked).
# Sources edited during the build (app/, Chromium patches) get another,
# incremental pass, so the binary matches a single state of the code.
# Detaches itself: closing the terminal (or Claude) doesn't stop it. Log: .tools/build-<config>.log
source "$(dirname "$0")/env.sh"

time_of_day="${1:?Usage: scripts/build-at.sh HH:MM [dev|release]}"
config="${2:-dev}"
log_file="$BRO_ROOT/.tools/build-$config.log"
mkdir -p "$BRO_ROOT/.tools"

if [[ "${BRO_DETACHED:-}" != 1 ]]; then
  BRO_DETACHED=1 nohup caffeinate -ims "$0" "$@" > "$log_file" 2>&1 &
  echo $! > "$BRO_ROOT/.tools/build-$config.pid"
  log "Build $config programmé à $time_of_day (pid $!). Journal : $log_file"
  exit 0
fi

if [[ "$time_of_day" != now ]]; then
  target=$(date -j -f "%H:%M:%S" "$time_of_day:00" +%s)
  # Tomorrow by the calendar, not +24 h (wrong on daylight saving days).
  (( target > $(date +%s) )) ||
    target=$(date -j -v+1d -f "%H:%M:%S" "$time_of_day:00" +%s)
  log "En attente jusqu'au $(date -r "$target" '+%a %d %b %H:%M')…"
  sleep $(( target - $(date +%s) ))
fi

# Whether app/ or the Chromium checkout changed since `stamp` / `head`.
sources_changed() {
  [[ -n "$(find "$BRO_ROOT/app" -newer "$stamp" -type f -not -path '*/data/*' | head -1)" ||
     "$(git -C "$CHROMIUM_SRC" rev-parse HEAD)" != "$head" ]]
}

stamp="$BRO_ROOT/.tools/build-$config.stamp"
built=0
for pass in 1 2 3 4 5 6 7 8; do
  touch "$stamp"
  head="$(git -C "$CHROMIUM_SRC" rev-parse HEAD)"
  log "Début du build $config (passe $pass) : $(date)"
  if "$BRO_ROOT/scripts/build.sh" "$config"; then built=1; else built=0; fi
  sources_changed || break
  log "Sources modifiées pendant le build : nouvelle passe"
done

if (( built )); then
  log "Build $config terminé : $(date)"
  osascript -e "display notification \"Build $config terminé avec succès\" with title \"Bro\"" || true
  if [[ "${BRO_BENCH_AFTER:-}" == 1 ]]; then
    log "Mesure de légèreté : $(date)"
    if "$BRO_ROOT/scripts/bench.sh" "$config"; then
      osascript -e "display notification \"Mesure terminée : docs/bench\" with title \"Bro\"" || true
    else
      log "Mesure non faite (session verrouillée ?) : relancer scripts/bench.sh $config"
    fi
  fi
else
  log "Build $config en échec : $(date)"
  osascript -e "display notification \"Build $config en échec — voir .tools/build-$config.log\" with title \"Bro\"" || true
  exit 1
fi
