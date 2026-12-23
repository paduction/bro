#!/usr/bin/env bash
# Usage: [BRO_NOTARIZE=0] scripts/package-dmg.sh
# Packs the release build (out/mac-release/Bro.app) into dist/Bro-<date>-arm64.dmg, to share:
# the app, lightened, and an Applications shortcut to drag it to, in the
# install window of the design (app/branding/dmg).
# Signed with the Developer ID certificate of the keychain and notarized when
# both are there (see below); else "ad hoc" only: on another Mac, macOS then
# refuses it on first open (System Settings › Privacy & Security › "Open Anyway").
source "$(dirname "$0")/env.sh"

[[ "$BRO_PLATFORM" == mac ]] || die "Le DMG ne se fait que sur Mac"
app="$CHROMIUM_SRC/out/mac-release/Bro.app"
[[ -d "$app" ]] || die "Pas de build release : scripts/build.sh release"

# The assistants' relay (`Bro --bro-mcp`, app/browser/ui/mcp_bridge_mac.h) is
# in the executable. Without it, each assistant that starts opens a new tab in
# the running Bro (Chromium 159 had moved main() to another file).
[[ "$(nm -u "$app/Contents/MacOS/Bro")" == *_posix_spawn* ]] \
  || die "Le relais des assistants (--bro-mcp) manque dans l'exécutable de Bro : voir chrome_exe_main_mac.c"

# No release on a Chromium with a security hole already exploited, or a
# critical one fixed in Chrome (scripts/chromium-watch.py).
# BRO_ALLOW_OLD_CHROMIUM=1 forces it, for an urgent fix of Bro's own.
set +e; "$BRO_PYTHON" "$BRO_ROOT/scripts/chromium-watch.py"; watch=$?; set -e
case $watch in
  2) [[ "${BRO_ALLOW_OLD_CHROMIUM:-0}" == 1 ]] \
       || die "Chromium a des failles critiques corrigées dans Chrome : mettre à jour d'abord (ou BRO_ALLOW_OLD_CHROMIUM=1)" ;;
  1) log "Attention : Chromium n'est pas à jour (voir ci-dessus)" ;;
  3) log "Attention : impossible de vérifier si Chromium est à jour" ;;
esac

dist="$BRO_ROOT/dist"
dmg="$dist/Bro-$(date +%Y-%m-%d)-arm64.dmg"
mkdir -p "$dist"
stage="$(mktemp -d "${TMPDIR:-/tmp}/bro-dmg.XXXXXX")"
# Files for the build that don't go in the DMG.
work="$(mktemp -d "${TMPDIR:-/tmp}/bro-dmg-work.XXXXXX")"
trap 'rm -rf "$stage" "$work"' EXIT

log "Copie de l'app"
ditto "$app" "$stage/Bro.app"
# The install window's background (see below), inside the app: a file of
# its own at the DMG's root would show (and scroll the window) on a Mac
# that shows hidden files. Added before the signature, which covers it.
branding="$BRO_ROOT/app/branding/dmg"
tiffutil -cathidpicheck "$branding/background.png" "$branding/background@2x.png" \
  -out "$stage/Bro.app/Contents/Resources/dmg-background.tiff" >/dev/null

# Bro's own version, one per release: the date and time of this DMG
# ("2026.11.3.1530"). The update check compares it with the feed's
# (update_checker.h, site/deploy.sh), and a build without it checks nothing.
version=$(date +%Y.%-m.%-d.%H%M)
plist="$stage/Bro.app/Contents/Info.plist"
/usr/libexec/PlistBuddy -c "Add :BroVersion string $version" "$plist"

# Sparkle, which installs the updates (scripts/sparkle.sh,
# app/browser/ui/sparkle_updater.h): its framework, without what a Bro that
# is not sandboxed and shows none of its windows leaves aside (XPC services,
# headers); its settings, in the Info.plist. Sparkle compares CFBundleVersion
# with the feed's version: Bro's, then. Downloads silently, installs on quit.
source "$BRO_ROOT/scripts/sparkle.sh"
log "Sparkle $SPARKLE_VERSION"
sparkle="$stage/Bro.app/Contents/Frameworks/Sparkle.framework"
ditto "$sparkle_dir/Sparkle.framework" "$sparkle"
rm -rf "$sparkle"/{XPCServices,Headers,PrivateHeaders,Modules} \
       "$sparkle"/Versions/B/{XPCServices,Headers,PrivateHeaders,Modules}
/usr/libexec/PlistBuddy \
  -c "Set :CFBundleVersion $version" \
  -c "Add :SUPublicEDKey string $SPARKLE_PUBLIC_KEY" \
  -c "Add :SUEnableAutomaticChecks bool true" \
  -c "Add :SUAutomaticallyUpdate bool true" \
  -c "Add :SUScheduledCheckInterval integer 86400" \
  "$plist"

# Lighter to download (355 → ~300 MB of app, 161 → ~112 MB of DMG):
# - the languages: Bro speaks French and English; Chromium's own text in the
#   others (50 MB of locale.pak) goes, and falls back to English. The app's
#   .lproj go too, so that macOS never asks for a missing one.
# - SwiftShader, the software GPU (16 MB): Apple Silicon always has a GPU.
# - LZMA (ULMO) rather than LZFSE: 22 % smaller, a little slower to open.
log "Allègement"
framework="$stage/Bro.app/Contents/Frameworks/Bro Framework.framework/Versions/Current"
for lproj in "$framework/Resources"/*.lproj "$stage/Bro.app/Contents/Resources"/*.lproj \
             "$sparkle/Versions/B/Resources"/*.lproj; do
  case "$(basename "$lproj" .lproj)" in
    en|en_*|fr|fr_*|Base) ;;
    *) rm -rf "$lproj" ;;
  esac
done
rm -f "$framework/Libraries/libvk_swiftshader.dylib" \
      "$framework/Libraries/vk_swiftshader_icd.json"
# The build leaves each binary linker-signed but the bundle unsealed, which macOS reports
# as "damaged" once downloaded: sealed again, ad hoc, from the inside out.
xattr -cr "$stage/Bro.app"
# With an Apple "Developer ID Application" certificate in the keychain: signed
# as Chrome is (chrome/installer/mac/signing/parts.py), from the inside out,
# hardened runtime, the renderer and GPU helpers with their JIT entitlement;
# then the DMG, notarized by Apple and stapled (keychain profile
# "bro-notary": xcrun notarytool store-credentials bro-notary). Without one:
# ad hoc, as before.
identity=$(security find-identity -v -p codesigning |
  awk '/"Developer ID Application/ { print $2; exit }')
if [[ -n "$identity" ]]; then
  log "Signature Developer ID"
  sign() { codesign --force --timestamp --sign "$identity" "$@"; }
  entitlements="$CHROMIUM_SRC/chrome/app"
  full=runtime,restrict,library,kill
  framework_dir="$stage/Bro.app/Contents/Frameworks/Bro Framework.framework"
  version_dir="$framework_dir/Versions/Current"
  for library in "$version_dir/Libraries/"*.dylib; do
    sign "$library"
  done
  for tool in chrome_crashpad_handler app_mode_loader web_app_shortcut_copier bro-ai; do
    [[ -e "$version_dir/Helpers/$tool" ]] && sign --options "$full" "$version_dir/Helpers/$tool"
  done
  for helper in "$version_dir/Helpers/"*.app; do
    case "$helper" in
      *"Renderer).app") sign --options runtime,restrict,kill \
          --entitlements "$entitlements/helper-renderer-entitlements.plist" "$helper" ;;
      *"GPU).app") sign --options runtime,restrict,kill \
          --entitlements "$entitlements/helper-gpu-entitlements.plist" "$helper" ;;
      *) sign --options "$full" "$helper" ;;
    esac
  done
  sign "$framework_dir"
  # Sparkle as its documentation says: its tools, then the framework.
  sign --options runtime "$sparkle/Versions/B/Autoupdate"
  sign --options runtime "$sparkle/Versions/B/Updater.app"
  sign --options runtime "$sparkle"
  # The icon chosen for Bro, in the Dock while Bro is closed (app/dock_tile).
  dock_tile="$stage/Bro.app/Contents/PlugIns/BroDockTile.plugin"
  [[ -e "$dock_tile" ]] && sign --options runtime "$dock_tile"
  # iCloud (docs/SYNC.md): the Developer ID profile made for app.bro.Bro
  # (kept out of the repository) goes in the bundle, and Bro asks for what
  # it allows: its CloudKit container (Production, the only environment of a
  # Developer ID profile) and push notifications. Without the profile: no
  # iCloud, as before.
  app_entitlements="$entitlements/app-entitlements.plist"
  profile="${BRO_MAC_PROFILE:-$HOME/Library/Developer/Bro/Bro_Developer_ID.provisionprofile}"
  if [[ -f "$profile" ]]; then
    log "Profil iCloud : $(basename "$profile")"
    cp "$profile" "$stage/Bro.app/Contents/embedded.provisionprofile"
    app_entitlements="$work/app-entitlements.plist"
    cp "$entitlements/app-entitlements.plist" "$app_entitlements"
    team=8QBKXJWZN4
    # PlistBuddy, not plutil: these keys have dots, plutil's path separator.
    /usr/libexec/PlistBuddy \
      -c "Add :com.apple.application-identifier string $team.app.bro.Bro" \
      -c "Add :com.apple.developer.team-identifier string $team" \
      -c "Add :com.apple.developer.icloud-container-identifiers array" \
      -c "Add :com.apple.developer.icloud-container-identifiers:0 string iCloud.app.bro.Bro" \
      -c "Add :com.apple.developer.icloud-services array" \
      -c "Add :com.apple.developer.icloud-services:0 string CloudKit" \
      -c "Add :com.apple.developer.icloud-container-environment string Production" \
      -c "Add :com.apple.developer.aps-environment string production" \
      "$app_entitlements" >/dev/null
  fi
  sign --options "$full" --entitlements "$app_entitlements" "$stage/Bro.app"
else
  log "Signature ad hoc (pas de certificat Developer ID)"
  codesign --force --deep --sign - "$stage/Bro.app"
fi
codesign --verify --deep --strict "$stage/Bro.app"

# The install window of the mockup (app/branding/dmg, "Bro - Installation
# DMG" 1b): its background, Bro and Applications side by side, on the
# arrow's line. The window's settings are Finder's own .DS_Store (DS_Store
# there, made once by Finder: it ignores those written by other tools), for
# a volume named "Bro" with the background in
# Bro.app/Contents/Resources/dmg-background.tiff. Nothing else at the root.
ln -s /Applications "$stage/Applications"
cp "$branding/DS_Store" "$stage/.DS_Store"

log "Création de $dmg"
rm -f "$dmg"
hdiutil create -quiet -volname "Bro" -srcfolder "$stage" -fs HFS+ -format ULMO "$dmg"
hdiutil verify -quiet "$dmg"
if [[ -n "$identity" ]]; then
  codesign --force --timestamp --sign "$identity" "$dmg"
  # BRO_NOTARIZE=0: not notarized (a DMG for tests, faster).
  if [[ "${BRO_NOTARIZE:-1}" == 1 ]] &&
     xcrun notarytool history --keychain-profile bro-notary >/dev/null 2>&1; then
    log "Notarisation par Apple (quelques minutes)"
    xcrun notarytool submit "$dmg" --keychain-profile bro-notary --wait
    xcrun stapler staple "$dmg"
    spctl --assess --type open --context context:primary-signature -v "$dmg"
  else
    log "Pas de notarisation (BRO_NOTARIZE=0, ou xcrun notarytool store-credentials bro-notary)"
  fi
fi
# The symbols of this build (the app ships without them): a crash report
# from a Mac is read with them (atos -o "Bro Framework.dSYM/..." -l ...).
# One folder per build, named after the framework's UUID (in crash reports).
uuid=$(dwarfdump --uuid "$CHROMIUM_SRC/out/mac-release/Bro Framework.dSYM" |
  awk '{ print $2; exit }')
symbols="$dist/symbols/$(basename "$dmg" .dmg)-$uuid"
rm -rf "$symbols"
mkdir -p "$symbols"
for dsym in "$CHROMIUM_SRC/out/mac-release/"*.dSYM; do
  ditto -c -k --keepParent "$dsym" "$symbols/$(basename "$dsym").zip"
done
log "Symboles : $symbols"
log "Version $version"
log "DMG prêt : $dmg ($(du -h "$dmg" | cut -f1))"
