import BroKit
import BroSync
import Foundation
import SystemConfiguration

// BroSync for Bro Mac (docs/SYNC.md, S3): a C interface over CloudSync, for
// Chromium's C++ (app/browser/sync/bro_sync_service.cc). Everything runs on
// the main thread, Chromium's UI thread; states go back and forth as JSON,
// in the Mac's prefs format (bro.spaces, bro.favorites).
//
// The sync needs macOS 14 (CloudKit's sync engine): on macOS 13,
// bro_sync_available() is false and bro_sync_create() returns NULL.

/// The app's state as JSON (malloc'd, freed here), or NULL.
public typealias BroSyncGetState = @convention(c) (UnsafeMutableRawPointer?) -> UnsafeMutablePointer<CChar>?
/// The merged state to adopt, and the ids the first sync changed (JSON).
public typealias BroSyncAdopt = @convention(c) (UnsafeMutableRawPointer?, UnsafePointer<CChar>?, UnsafePointer<CChar>?) -> Void
/// The status or the other devices changed.
public typealias BroSyncChanged = @convention(c) (UnsafeMutableRawPointer?) -> Void
/// Tabs other devices sent here, as JSON: [{url, title, from}].
public typealias BroSyncTabsReceived = @convention(c) (UnsafeMutableRawPointer?, UnsafePointer<CChar>?) -> Void

/// What crosses: the Mac's prefs, plus the shared bits that live elsewhere.
struct MacState: Codable {
  struct Visit: Codable {
    var url: String
    var title: String
    /// Seconds since 1970.
    var date: Double
    var count: Int
  }

  var spaces: [Space]
  var favorites: [Favorite]
  var settings: [String: String]?
  var adblockOff: [String]?
  var visits: [Visit]?

  enum CodingKeys: String, CodingKey {
    case spaces, favorites, settings, visits
    case adblockOff = "adblock_off"
  }

  init(_ snapshot: SyncSnapshot) {
    spaces = snapshot.spaces
    favorites = snapshot.favorites
    settings = snapshot.settings
    adblockOff = snapshot.adblockOff.sorted()
    visits = snapshot.visits.map {
      Visit(url: $0.url, title: $0.title, date: $0.date.timeIntervalSince1970, count: $0.count)
    }
  }

  var snapshot: SyncSnapshot {
    SyncSnapshot(
      spaces: spaces, favorites: favorites, settings: settings ?? [:],
      adblockOff: Set(adblockOff ?? []),
      visits: (visits ?? []).map {
        BroKit.Visit(url: $0.url, title: $0.title,
                     date: Date(timeIntervalSince1970: $0.date), count: $0.count)
      })
  }
}

@available(macOS 14, *)
@MainActor
final class Bridge {
  /// The Mac's name, as in System Settings › General › About.
  static var macName: String {
    (SCDynamicStoreCopyComputerName(nil, nil) as String?) ?? "Mac"
  }

  let cloud: CloudSync
  init(store: URL, context: UnsafeMutableRawPointer?, getState: BroSyncGetState,
       adopt: BroSyncAdopt, changed: BroSyncChanged, received: BroSyncTabsReceived) {
    cloud = CloudSync(
      storeURL: store,
      currentState: {
        // Unreadable: nil, the sync waits (never an empty state).
        guard let json = getState(context) else { return nil }
        defer { free(json) }
        do {
          return try JSONDecoder().decode(MacState.self, from: Data(String(cString: json).utf8))
            .snapshot
        } catch {
          CloudSync.log("état de Bro illisible : \(error)")
          return nil
        }
      },
      adopt: { snapshot, ids in
        let state = (try? JSONEncoder().encode(MacState(snapshot))).flatMap {
          String(data: $0, encoding: .utf8)
        } ?? "{}"
        let idsJSON = (try? JSONEncoder().encode(ids)).flatMap {
          String(data: $0, encoding: .utf8)
        } ?? "{}"
        state.withCString { s in idsJSON.withCString { i in adopt(context, s, i) } }
      })
    cloud.onChange = { changed(context) }
    cloud.deviceName = Self.macName
    cloud.onTabsReceived = { tabs in
      let list = tabs.map { ["url": $0.url, "title": $0.title, "from": $0.from] }
      let json = (try? JSONSerialization.data(withJSONObject: list))
        .flatMap { String(data: $0, encoding: .utf8) } ?? "[]"
      json.withCString { received(context, $0) }
    }
  }
}

private func bridge(_ handle: UnsafeMutableRawPointer?) -> AnyObject? {
  handle.map { Unmanaged<AnyObject>.fromOpaque($0).takeUnretainedValue() }
}

private func cString(_ text: String) -> UnsafeMutablePointer<CChar>? {
  strdup(text)
}

@_cdecl("bro_sync_available")
public func broSyncAvailable() -> Bool {
  if #available(macOS 14, *) { true } else { false }
}

/// A sync for one profile; `store_path`: its own state file. NULL before
/// macOS 14.
@_cdecl("bro_sync_create")
public func broSyncCreate(_ storePath: UnsafePointer<CChar>, _ context: UnsafeMutableRawPointer?,
                          _ getState: BroSyncGetState, _ adopt: BroSyncAdopt,
                          _ changed: BroSyncChanged,
                          _ received: BroSyncTabsReceived) -> UnsafeMutableRawPointer? {
  guard #available(macOS 14, *) else { return nil }
  let path = String(cString: storePath)
  // Pointers aren't Sendable: out of the main actor's closure by hand (we
  // are on the main thread).
  nonisolated(unsafe) var handle: UnsafeMutableRawPointer?
  nonisolated(unsafe) let context = context
  MainActor.assumeIsolated {
    let bridge = Bridge(store: URL(fileURLWithPath: path), context: context, getState: getState,
                        adopt: adopt, changed: changed, received: received)
    handle = Unmanaged.passRetained(bridge as AnyObject).toOpaque()
  }
  return handle
}

@_cdecl("bro_sync_destroy")
public func broSyncDestroy(_ handle: UnsafeMutableRawPointer?) {
  guard let handle else { return }
  if #available(macOS 14, *) {
    MainActor.assumeIsolated { (bridge(handle) as? Bridge)?.cloud.storeNow() }
  }
  Unmanaged<AnyObject>.fromOpaque(handle).release()
}

/// Starts (iCloud's account checked, first sync if needed).
@_cdecl("bro_sync_start")
public func broSyncStart(_ handle: UnsafeMutableRawPointer?) {
  guard #available(macOS 14, *) else { return }
  MainActor.assumeIsolated { (bridge(handle) as? Bridge)?.cloud.start() }
}

/// Off: stops and forgets the sync state (nothing local is lost).
@_cdecl("bro_sync_stop")
public func broSyncStop(_ handle: UnsafeMutableRawPointer?) {
  guard #available(macOS 14, *) else { return }
  MainActor.assumeIsolated { (bridge(handle) as? Bridge)?.cloud.stop() }
}

/// The app's state changed. `tabs_json`: this Mac's open tabs
/// ([{url, title, space}]), or NULL when they didn't change.
@_cdecl("bro_sync_local_changed")
public func broSyncLocalChanged(_ handle: UnsafeMutableRawPointer?,
                                _ tabsJSON: UnsafePointer<CChar>?) {
  guard #available(macOS 14, *) else { return }
  let tabs = tabsJSON.flatMap {
    try? JSONDecoder().decode([DeviceTabs.Tab].self, from: Data(String(cString: $0).utf8))
  }
  MainActor.assumeIsolated {
    guard let cloud = (bridge(handle) as? Bridge)?.cloud else { return }
    cloud.localChanged(tabs: tabs.map {
      DeviceTabs(device: cloud.deviceID, name: Bridge.macName, kind: .mac, tabs: $0,
                 updated: .now)
    })
  }
}

/// Fetches what changed, sends what waits.
@_cdecl("bro_sync_now")
public func broSyncNow(_ handle: UnsafeMutableRawPointer?) {
  guard #available(macOS 14, *) else { return }
  MainActor.assumeIsolated {
    guard let cloud = (bridge(handle) as? Bridge)?.cloud else { return }
    Task { await cloud.syncNow() }
  }
}

/// Sends a tab to device `device` (its id, from the status's devices).
@_cdecl("bro_sync_send_tab")
public func broSyncSendTab(_ handle: UnsafeMutableRawPointer?, _ device: UnsafePointer<CChar>,
                           _ url: UnsafePointer<CChar>, _ title: UnsafePointer<CChar>) {
  guard #available(macOS 14, *) else { return }
  let (device, url, title) = (String(cString: device), String(cString: url),
                              String(cString: title))
  MainActor.assumeIsolated {
    (bridge(handle) as? Bridge)?.cloud.sendTab(url: url, title: title, to: device)
  }
}

@_cdecl("bro_sync_delete_cloud_data")
public func broSyncDeleteCloudData(_ handle: UnsafeMutableRawPointer?) {
  guard #available(macOS 14, *) else { return }
  MainActor.assumeIsolated {
    guard let cloud = (bridge(handle) as? Bridge)?.cloud else { return }
    Task { await cloud.deleteCloudData() }
  }
}

@_cdecl("bro_sync_clear_history")
public func broSyncClearHistory(_ handle: UnsafeMutableRawPointer?) {
  guard #available(macOS 14, *) else { return }
  MainActor.assumeIsolated { (bridge(handle) as? Bridge)?.cloud.clearHistory() }
}

/// Deletes these pages from the history everywhere: `urls_json`, [url].
@_cdecl("bro_sync_delete_visits")
public func broSyncDeleteVisits(_ handle: UnsafeMutableRawPointer?,
                                _ urlsJSON: UnsafePointer<CChar>) {
  guard #available(macOS 14, *) else { return }
  let urls = (try? JSONDecoder().decode([String].self,
                                        from: Data(String(cString: urlsJSON).utf8))) ?? []
  MainActor.assumeIsolated {
    (bridge(handle) as? Bridge)?.cloud.deleteVisits(Set(urls))
  }
}

@_cdecl("bro_sync_store_now")
public func broSyncStoreNow(_ handle: UnsafeMutableRawPointer?) {
  guard #available(macOS 14, *) else { return }
  MainActor.assumeIsolated { (bridge(handle) as? Bridge)?.cloud.storeNow() }
}

/// {"state": "starting|syncing|up_to_date|no_account|full|failed|erased",
/// "date": seconds, "message": text, "devices": [{name, kind, updated,
/// tabs: [{url, title, space}]}]}, malloc'd: bro_sync_free() it.
@_cdecl("bro_sync_status")
public func broSyncStatus(_ handle: UnsafeMutableRawPointer?) -> UnsafeMutablePointer<CChar>? {
  guard #available(macOS 14, *) else { return cString(#"{"state":"unavailable"}"#) }
  nonisolated(unsafe) let handle = handle
  let json: String = MainActor.assumeIsolated {
    guard let cloud = (bridge(handle) as? Bridge)?.cloud else {
      return #"{"state":"off"}"#
    }
    var result: [String: Any] = [:]
    switch cloud.status {
    case .starting: result["state"] = "starting"
    case .syncing: result["state"] = "syncing"
    case .upToDate(let date):
      result["state"] = "up_to_date"
      result["date"] = date.timeIntervalSince1970
    case .noAccount: result["state"] = "no_account"
    case .full: result["state"] = "full"
    case .failed(let message):
      result["state"] = "failed"
      result["message"] = message
    case .erased: result["state"] = "erased"
    }
    result["devices"] = cloud.otherDevices.map { device in
      [
        "device": device.device, "name": device.name, "kind": device.kind.rawValue,
        "updated": device.updated.timeIntervalSince1970,
        "tabs": device.tabs.map { ["url": $0.url, "title": $0.title, "space": $0.space] },
      ] as [String: Any]
    }
    let data = (try? JSONSerialization.data(withJSONObject: result)) ?? Data("{}".utf8)
    return String(data: data, encoding: .utf8) ?? "{}"
  }
  return cString(json)
}

@_cdecl("bro_sync_free")
public func broSyncFree(_ pointer: UnsafeMutablePointer<CChar>?) {
  free(pointer)
}
