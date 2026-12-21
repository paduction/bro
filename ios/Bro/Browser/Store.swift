import BroKit
import UIKit

/// Where Bro keeps things on the iPhone: its state and history in
/// Application Support, each tab's page history next to them, snapshots and
/// site icons in Caches (iOS may empty those).
enum Store {
  static let root = URL.applicationSupportDirectory.appending(path: "Bro")
  static let state = root.appending(path: "state.json")
  static let history = root.appending(path: "history.json")
  static let tabs = root.appending(path: "Tabs")
  static let caches = URL.cachesDirectory.appending(path: "Bro")
  static let snapshots = caches.appending(path: "Snapshots")

  static func interactionState(for id: String) -> Data? {
    try? Data(contentsOf: tabs.appending(path: id))
  }

  static func saveInteractionState(_ data: Data?, for id: String) {
    let url = tabs.appending(path: id)
    guard let data else {
      try? FileManager.default.removeItem(at: url)
      return
    }
    try? FileManager.default.createDirectory(
      at: tabs, withIntermediateDirectories: true)
    try? data.write(to: url, options: .atomic)
  }

  static func snapshot(for id: String) -> UIImage? {
    UIImage(contentsOfFile: snapshots.appending(path: id + ".jpg").path)
  }

  static func saveSnapshot(_ image: UIImage?, for id: String) {
    let url = snapshots.appending(path: id + ".jpg")
    guard let data = image?.jpegData(compressionQuality: 0.6) else {
      try? FileManager.default.removeItem(at: url)
      return
    }
    try? FileManager.default.createDirectory(
      at: snapshots, withIntermediateDirectories: true)
    try? data.write(to: url, options: .atomic)
  }

  /// A closed tab leaves nothing behind.
  static func forget(_ id: String) {
    saveInteractionState(nil, for: id)
    saveSnapshot(nil, for: id)
  }
}
