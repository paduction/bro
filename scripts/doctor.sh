#!/usr/bin/env bash
# Checks that this machine can fetch and build Chromium.
source "$(dirname "$0")/env.sh"

ok=1
check() { if eval "$2" >/dev/null 2>&1; then log "OK   $1"; else log "KO   $1 — $3"; ok=0; fi; }

free_gb=$(df -g "$BRO_ROOT" | awk 'NR==2 {print $4}')
if (( free_gb >= 120 )); then log "OK   Espace disque : ${free_gb} Go libres"
else log "KO   Espace disque : ${free_gb} Go libres — prévoir ≥ 120 Go (sources ≈ 45 Go + build ≈ 40 Go)"; ok=0; fi

git_version=$(git --version | awk '{print $3}')
check "git ${git_version} ≥ 2.26" \
  "[[ \"\$(printf '%s\n' 2.26 '$git_version' | sort -V | head -1)\" == 2.26 ]]" \
  "mettre à jour git"
check "python3" "command -v python3" "installer Python 3"

if [[ "$BRO_PLATFORM" == mac ]]; then
  check "Xcode complet (pas seulement les Command Line Tools)" \
    "xcode-select -p | grep -q Xcode.app" "sudo xcode-select -s /Applications/Xcode.app"
  check "Licence Xcode acceptée" "xcodebuild -version" "sudo xcodebuild -license accept"
  # -checkFirstLaunchStatus also flags optional components Chromium doesn't need: report, don't fail.
  xcodebuild -checkFirstLaunchStatus >/dev/null 2>&1 \
    || log "INFO Composants Xcode optionnels non installés (sans impact sur le build : sudo xcodebuild -runFirstLaunch)"
  # Xcode 26+ ships the Metal compiler separately; ANGLE needs it to build its shaders.
  check "Metal Toolchain" "xcrun metal --version" \
    "xcodebuild -downloadComponent metalToolchain -exportPath .tools/metal/ (plus fiable que sans -exportPath)"
  log "INFO $(sysctl -n machdep.cpu.brand_string), $(sysctl -n hw.ncpu) cœurs, $(( $(sysctl -n hw.memsize) / 1073741824 )) Go RAM"
fi

check "depot_tools installé" "[[ -x '$DEPOT_TOOLS/gclient' ]]" "lancer scripts/bootstrap.sh"

(( ok )) && log "Machine prête." || die "Corriger les points KO ci-dessus."
