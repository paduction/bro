#!/usr/bin/env bash
# Usage: scripts/ios-build.sh [sim|device] [--run]
# Builds Bro for iPhone (ios/): the Xcode project is generated from
# ios/project.yml by XcodeGen, the build goes to ios/.build.
#   sim     (default) for the simulator; --run installs and opens it there
#           (BRO_IOS_SIM: the simulator's name, "iPhone 17 Pro" by default).
#   device  for an iPhone (signed with the team's development certificate).
source "$(dirname "$0")/env.sh"

target="${1:-sim}"
run="${2:-}"
ios="$BRO_ROOT/ios"
derived="$ios/.build"
sim_name="${BRO_IOS_SIM:-iPhone 17 Pro}"

command -v xcodegen >/dev/null || die "XcodeGen absent : brew install xcodegen"
# The blocker's lists, made once (not committed).
[[ -s "$ios/Bro/Resources/Blocklists/ads.json" ]] ||
  "$BRO_ROOT/scripts/ios-adblock-lists.sh" || die "Listes anti-pub manquantes"
(cd "$ios" && xcodegen generate --quiet) || die "Échec de XcodeGen"

# The newest iOS runtime's simulator of that name.
sim_udid() {
  xcrun simctl list devices available -j | "$BRO_PYTHON" -I -c '
import json, sys
name = sys.argv[1]
runtimes = json.load(sys.stdin)["devices"]
found = [(rt, d["udid"]) for rt, ds in runtimes.items() if "iOS" in rt
         for d in ds if d["name"] == name]
# "…iOS-27-2", or "…iOS-27-2-iPhone19-4" for a runtime made for one device.
def key(f):
    parts = f[0].rsplit("iOS-", 1)[1].split("-")
    return [int(x) for x in parts[:2] if x.isdigit()]
print(max(found, key=key)[1] if found else "")' "$sim_name"
}

case "$target" in
  sim)
    udid="$(sim_udid)"
    [[ -n "$udid" ]] || die "Simulateur introuvable : $sim_name"
    log "Compilation pour le simulateur ($sim_name)"
    xcodebuild -project "$ios/Bro.xcodeproj" -scheme Bro -configuration Debug \
      -destination "id=$udid" -derivedDataPath "$derived" -quiet build ||
      die "Échec de la compilation"
    app="$derived/Build/Products/Debug-iphonesimulator/Bro.app"
    log "${app#$BRO_ROOT/}"
    if [[ "$run" == --run ]]; then
      xcrun simctl boot "$udid" 2>/dev/null || true
      xcrun simctl install "$udid" "$app"
      xcrun simctl launch --terminate-running-process "$udid" app.bro.Bro
    fi
    ;;
  device)
    log "Compilation pour iPhone"
    xcodebuild -project "$ios/Bro.xcodeproj" -scheme Bro -configuration Release \
      -destination "generic/platform=iOS" -derivedDataPath "$derived" \
      -allowProvisioningUpdates -quiet build || die "Échec de la compilation"
    app="$derived/Build/Products/Release-iphoneos/Bro.app"
    log "${app#$BRO_ROOT/}"
    if [[ "$run" == --run ]]; then
      # The first iPhone connected to this Mac.
      list="$(mktemp)"
      xcrun devicectl list devices --json-output "$list" >/dev/null
      device="$("$BRO_PYTHON" -I -c '
import json, sys
for d in json.load(open(sys.argv[1]))["result"]["devices"]:
    p = d.get("hardwareProperties", {})
    if p.get("reality") == "physical" and p.get("deviceType") == "iPhone" \
       and d.get("connectionProperties", {}).get("tunnelState") != "unavailable":
        print(d["identifier"]); break' "$list")"
      rm -f "${list:?}"
      [[ -n "$device" ]] || die "Aucun iPhone branché"
      log "Installation sur l'iPhone"
      xcrun devicectl device install app --device "$device" "$app" ||
        die "Échec de l'installation"
      xcrun devicectl device process launch --terminate-existing \
        --device "$device" app.bro.Bro || die "Échec du lancement"
    fi
    ;;
  *) die "Usage : scripts/ios-build.sh [sim|device] [--run]" ;;
esac
