#!/usr/bin/env bash
# Usage: scripts/sign-dev-icloud.sh [dev|release]
# Signs a local build of Bro for development, with iCloud (docs/SYNC.md):
# the sync can only be tried in a signed Bro. Uses Xcode's Mac development
# profile for app.bro.Bro (~/Library/Developer/Bro/
# Bro_Mac_Development.provisionprofile; Xcode makes it: ios/Tools/SyncProbe)
# and CloudKit's Development environment, as the iPhone's development
# builds. Releases are signed by package-dmg.sh (Developer ID, Production).
source "$(dirname "$0")/env.sh"

config="${1:-dev}"
app="$CHROMIUM_SRC/out/$BRO_PLATFORM-$config/Bro.app"
[[ -d "$app" ]] || die "Pas de build $config : scripts/build.sh $config"
profile="${BRO_MAC_DEV_PROFILE:-$HOME/Library/Developer/Bro/Bro_Mac_Development.provisionprofile}"
[[ -f "$profile" ]] || die "Profil de développement absent : $profile"
identity=$(security find-identity -v -p codesigning |
  awk '/"Apple Development/ { print $2; exit }')
[[ -n "$identity" ]] || die "Pas de certificat Apple Development"

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
entitlements="$work/entitlements.plist"
team=8QBKXJWZN4
/usr/libexec/PlistBuddy \
  -c "Add :com.apple.application-identifier string $team.app.bro.Bro" \
  -c "Add :com.apple.developer.team-identifier string $team" \
  -c "Add :com.apple.developer.icloud-container-identifiers array" \
  -c "Add :com.apple.developer.icloud-container-identifiers:0 string iCloud.app.bro.Bro" \
  -c "Add :com.apple.developer.icloud-services array" \
  -c "Add :com.apple.developer.icloud-services:0 string CloudKit" \
  -c "Add :com.apple.developer.icloud-container-environment string Development" \
  -c "Add :com.apple.developer.aps-environment string development" \
  "$entitlements" >/dev/null

log "Signature de développement avec iCloud : ${app#$BRO_ROOT/}"
# Everything inside without rights (the helpers are other apps), then Bro
# itself with iCloud.
codesign --force --deep --sign "$identity" "$app" 2>/dev/null
cp "$profile" "$app/Contents/embedded.provisionprofile"
codesign --force --sign "$identity" --entitlements "$entitlements" "$app"
codesign --verify --deep --strict "$app" && log "Signé"
