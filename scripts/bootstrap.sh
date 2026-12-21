#!/usr/bin/env bash
# Installs (or updates) depot_tools, Chromium's toolchain manager.
source "$(dirname "$0")/env.sh"

if [[ ! -d "$DEPOT_TOOLS/.git" ]]; then
  log "Clonage de depot_tools…"
  mkdir -p "$(dirname "$DEPOT_TOOLS")"
  git clone https://chromium.googlesource.com/chromium/tools/depot_tools.git "$DEPOT_TOOLS"
else
  log "Mise à jour de depot_tools…"
  git -C "$DEPOT_TOOLS" pull --ff-only -q
fi

# The first gclient run downloads its own Python and CIPD binaries.
gclient --version
log "depot_tools prêt."
