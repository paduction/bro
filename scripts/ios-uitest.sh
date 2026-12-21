#!/usr/bin/env bash
# Usage: scripts/ios-uitest.sh [TestClass[/testMethod]]
# Runs Bro for iPhone's UI tests (ios/BroUITests) in the simulator, on the
# demo data: real touches, swipes and long presses, synthesized by XCTest.
source "$(dirname "$0")/env.sh"

ios="$BRO_ROOT/ios"
sim_name="${BRO_IOS_SIM:-iPhone 17 Pro}"
only=()
[[ -n "${1:-}" ]] && only=(-only-testing:"BroUITests/$1")
(cd "$ios" && xcodegen generate --quiet) || die "Échec de XcodeGen"
# The newest runtime's simulator of that name (as ios-build.sh), booted.
udid="$(xcrun simctl list devices available -j | "$BRO_PYTHON" -I -c '
import json, sys
name = sys.argv[1]
runtimes = json.load(sys.stdin)["devices"]
found = [(rt, d["udid"]) for rt, ds in runtimes.items() if "iOS" in rt
         for d in ds if d["name"] == name]
# "…iOS-27-2", or "…iOS-27-2-iPhone19-4" for a runtime made for one device.
def key(f):
    parts = f[0].rsplit("iOS-", 1)[1].split("-")
    return [int(x) for x in parts[:2] if x.isdigit()]
print(max(found, key=key)[1] if found else "")' "$sim_name")"
[[ -n "$udid" ]] || die "Simulateur introuvable : $sim_name"
xcrun simctl boot "$udid" 2>/dev/null || true
xcodebuild -project "$ios/Bro.xcodeproj" -scheme Bro \
  -destination "id=$udid" \
  -derivedDataPath "$ios/.build" ${only[@]+"${only[@]}"} test 2>&1 |
  grep -E "Test Case|error:|failed|passed|\*\* TEST" || true
