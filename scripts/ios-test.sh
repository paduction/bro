#!/usr/bin/env bash
# Usage: scripts/ios-test.sh
# Runs the tests of Bro for iPhone: BroKit's (on the Mac, it has no UIKit),
# then builds the app for the simulator.
source "$(dirname "$0")/env.sh"

log "Tests de BroKit"
(cd "$BRO_ROOT/ios/Packages/BroKit" && swift test --quiet) || die "Tests de BroKit en échec"
"$BRO_ROOT/scripts/ios-build.sh" sim
