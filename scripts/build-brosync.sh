#!/usr/bin/env bash
# Usage: scripts/build-brosync.sh OUTPUT.a
# Builds BroSync's C interface (ios/Packages/BroKit, product BroSyncC) as a
# static library for Bro Mac: the iCloud sync, shared with the iPhone
# (docs/SYNC.md). Run by the build (app/browser/sync/BUILD.gn); macOS 13
# like Bro, the sync itself turning on from macOS 14.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
output="$1"
scratch="$(dirname "$output")/brosync-swiftpm"
swift build -c release --product BroSyncC \
  --package-path "$root/ios/Packages/BroKit" --scratch-path "$scratch" \
  -Xswiftc -target -Xswiftc arm64-apple-macos13.0 >&2
cp "$scratch/out/Products/Release/libBroSyncC.a" "$output"
