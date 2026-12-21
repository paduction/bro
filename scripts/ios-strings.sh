#!/usr/bin/env bash
# Usage: scripts/ios-strings.sh
# Checks that every text of the iPhone app has its English in
# ios/Bro/Resources/Localizable.xcstrings (Xcode lists the texts of the code;
# the French ones are the code's). Fails with the missing ones.
source "$(dirname "$0")/env.sh"

out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
(cd "$BRO_ROOT/ios" && xcodegen generate --quiet) || die "Échec de XcodeGen"
xcodebuild -exportLocalizations -project "$BRO_ROOT/ios/Bro.xcodeproj" \
  -localizationPath "$out" -exportLanguage en SWIFT_EMIT_LOC_STRINGS=YES \
  >"$out/log" 2>&1 || { tail -20 "$out/log"; die "Échec du relevé des textes"; }
python3 - "$out/en.xcloc/Localized Contents/en.xliff" \
  "$BRO_ROOT/ios/Bro/Resources/Localizable.xcstrings" <<'PY' || die "Textes sans anglais"
import json, sys, xml.etree.ElementTree as ET
ns = {"x": "urn:oasis:names:tc:xliff:document:1.2"}
known = json.load(open(sys.argv[2]))["strings"]
texts = {u.get("id").split("|==|")[0]
         for f in ET.parse(sys.argv[1]).getroot().findall("x:file", ns)
         if "Localizable" in f.get("original")
         for u in f.findall(".//x:trans-unit", ns)}
missing = sorted(t for t in texts if "en" not in known.get(t, {}).get("localizations", {}))
for t in missing:
    print("  " + t)
print(f"{len(texts)} textes, {len(missing)} sans anglais")
sys.exit(bool(missing) or not texts)
PY
