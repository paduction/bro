#!/usr/bin/env bash
# Usage: scripts/ios-release.sh [--upload [--same-news]]
# Bro for iPhone, for TestFlight and the App Store: an archive signed for
# distribution (Xcode's automatic signing: push and iCloud in production),
# exported to dist/ios/Bro.ipa. --upload sends it to App Store Connect
# instead (the app must exist there, app.bro.Bro; Xcode's account signs in).
# Each build sent needs its news (ios/Bro/App/News.swift: a Release with the
# next number), which the app shows after the update; --same-news sends one
# without (nothing the users would notice).
# The archive goes where Xcode's Organizer lists it (Window › Organizer): when
# the command line can't use the Xcode account ("No Accounts"), it is sent
# from there (Distribute App › TestFlight & App Store).
# The build number is the date and time ("20261106.1130"): each upload needs
# a higher one.
source "$(dirname "$0")/env.sh"

upload="${1:-}"
ios="$BRO_ROOT/ios"
derived="$ios/.build"
archive="$HOME/Library/Developer/Xcode/Archives/$(date +%Y-%m-%d)/Bro $(date '+%d-%m-%Y %H.%M').xcarchive"
out="$BRO_ROOT/dist/ios"
build=$(date +%Y%m%d.%H%M)

# The number of the last news sent, kept on this Mac.
sent="$BRO_ROOT/dist/ios-news-sent"
news=$(grep -m1 -oE 'Release\(number: [0-9]+' "$ios/Bro/App/News.swift" | grep -oE '[0-9]+$') ||
  die "Nouveautés introuvables dans News.swift"
if [[ "$upload" == --upload && "${2:-}" != --same-news ]] &&
  ((news <= $(cat "$sent" 2>/dev/null || echo 0))); then
  die "Pas de nouveautés pour cette version : ajoutez une Release ($((news + 1))) dans ios/Bro/App/News.swift, ou --same-news"
fi

command -v xcodegen >/dev/null || die "XcodeGen absent : brew install xcodegen"
[[ -s "$ios/Bro/Resources/Blocklists/ads.json" ]] ||
  "$BRO_ROOT/scripts/ios-adblock-lists.sh" || die "Listes anti-pub manquantes"
(cd "$ios" && xcodegen generate --quiet) || die "Échec de XcodeGen"

"$BRO_ROOT/scripts/ios-strings.sh" || die "Textes à traduire dans Localizable.xcstrings"

log "Archive (build $build)"
rm -rf "$archive"
xcodebuild -project "$ios/Bro.xcodeproj" -scheme Bro -configuration Release \
  -destination "generic/platform=iOS" -derivedDataPath "$derived" \
  -archivePath "$archive" -allowProvisioningUpdates -quiet \
  CURRENT_PROJECT_VERSION="$build" archive || die "Échec de l'archive"

options="$(mktemp -d)/options.plist"
destination=export
[[ "$upload" == --upload ]] && destination=upload
/usr/libexec/PlistBuddy \
  -c "Add :method string app-store-connect" \
  -c "Add :destination string $destination" \
  -c "Add :teamID string 8QBKXJWZN4" \
  -c "Add :signingStyle string automatic" \
  -c "Add :manageAppVersionAndBuildNumber bool false" \
  "$options" >/dev/null

log "$([[ $destination == upload ]] && echo "Envoi à App Store Connect" || echo "Export")"
rm -rf "$out"
mkdir -p "$out"
xcodebuild -exportArchive -archivePath "$archive" -exportPath "$out" \
  -exportOptionsPlist "$options" -allowProvisioningUpdates ||
  die "Échec de l'export : l'archive est dans Xcode › Window › Organizer (Distribute App)"
if [[ $destination == upload ]]; then
  echo "$news" >"$sent"
  log "Envoyé : build $build, dans TestFlight après le traitement d'Apple"
else
  log "${out#$BRO_ROOT/}/Bro.ipa (build $build)"
fi
