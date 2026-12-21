// swift-tools-version: 6.2
// Bro's data on iPhone: Spaces, the address field, colors. No UIKit, so its
// tests run on the Mac too (scripts/ios-test.sh). BroSync: syncing them
// through iCloud (docs/SYNC.md), for the iPhone and the Mac. BroSyncC: its C
// interface, a static library linked into Bro Mac (scripts/build-brosync.sh).
// macOS 13 like Bro Mac; the sync itself needs macOS 14 (CloudKit's engine).
import PackageDescription

let package = Package(
  name: "BroKit",
  platforms: [.iOS(.v26), .macOS(.v13)],
  products: [
    .library(name: "BroKit", targets: ["BroKit"]),
    .library(name: "BroSync", targets: ["BroSync"]),
    .library(name: "BroSyncC", type: .static, targets: ["BroSyncC"]),
  ],
  targets: [
    .target(name: "BroKit"),
    .target(name: "BroSync", dependencies: ["BroKit"]),
    // Pointers from C, on Chromium's main thread: Swift 6's checks can't see
    // that; Swift 5's mode keeps them as warnings.
    .target(name: "BroSyncC", dependencies: ["BroSync", "BroKit"],
            swiftSettings: [.swiftLanguageMode(.v5)]),
    .testTarget(name: "BroKitTests", dependencies: ["BroKit"]),
    .testTarget(name: "BroSyncTests", dependencies: ["BroSync", "BroKit"]),
  ]
)
