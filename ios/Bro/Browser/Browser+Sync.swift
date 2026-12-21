import BroKit
import BroSync
import UIKit

/// iCloud sync with the Mac (docs/SYNC.md): on unless turned off in the
/// settings; never for the demo data.
extension Browser {
  static let syncKey = "bro.sync.on"

  static var syncEnabled: Bool {
    UserDefaults.standard.object(forKey: syncKey) as? Bool ?? true
  }

  /// CloudKit's environment: Development for the builds signed for
  /// development (Xcode, `ios-build.sh device`), Production for TestFlight
  /// and the App Store. Two separate databases: each has its own sync state
  /// (a TestFlight build installed over a development one, keeping its
  /// files, starts its first sync instead of looking for the other's zone).
  static let iCloudIsDevelopment: Bool = {
    #if targetEnvironment(simulator)
      return true
    #else
      guard let url = Bundle.main.url(forResource: "embedded", withExtension: "mobileprovision"),
        let data = try? Data(contentsOf: url)
      else { return false }
      // The profile's entitlements, in its plist (inside a signature).
      let text = String(decoding: data, as: UTF8.self)
      return text.range(of: "<key>aps-environment</key>\\s*<string>development</string>",
                        options: .regularExpression) != nil
    #endif
  }()

  func startSync() {
    guard Self.syncEnabled, !DemoData.isRequested, cloud == nil else { return }
    let cloud = CloudSync(
      storeURL: Store.root.appending(path: Self.iCloudIsDevelopment
        ? "sync.json" : "sync-production.json"),
      currentState: { [unowned self] in syncSnapshot },
      adopt: { [unowned self] snapshot, ids in adoptSynced(snapshot, ids: ids) })
    cloud.deviceName = UIDevice.current.name
    // A tab the Mac sent ("Envoyer à l'iPhone"): opened here.
    cloud.onTabsReceived = { [unowned self] received in
      for tab in received {
        if let url = URL(string: tab.url) { openNewTab(url) }
      }
      showToast(received.count == 1
        ? String(localized: "Onglet reçu de \(received[0].from)")
        : String(localized: "\(received.count) onglets reçus"))
    }
    // Erased from iCloud (here or on another device): off here too.
    cloud.onErased = { [unowned self] in
      setSyncEnabled(false)
      showToast(String(localized: "Données de Bro effacées d’iCloud : synchronisation arrêtée"))
    }
    self.cloud = cloud
    cloud.start()
  }

  /// This iPhone's open tabs, for the other devices ("Sur l'iPhone"): the
  /// day's tabs, never private ones, the most recent first.
  var syncDeviceTabs: DeviceTabs? {
    guard let cloud else { return nil }
    let open = tabs
      .filter { $0.record.isToday && !$0.record.isPrivate && $0.record.url.hasPrefix("http") }
      .sorted { $0.record.lastShown > $1.record.lastShown }
      .prefix(50)
      .map {
        DeviceTabs.Tab(url: $0.url?.absoluteString ?? $0.record.url,
                       title: $0.title.isEmpty ? $0.record.title : $0.title,
                       space: $0.record.space)
      }
    return DeviceTabs(device: cloud.deviceID, name: UIDevice.current.name, kind: .iphone,
                      tabs: Array(open), updated: .now)
  }

  /// "Continuer sur le Mac": the shown tab, sent to the Mac seen last.
  func continueOnMac() {
    guard let tab = current, let url = tab.url,
      let mac = cloud?.otherDevices.first(where: { $0.kind == .mac })
    else {
      showToast(String(localized: "Aucun Mac ne synchronise avec cet iPhone"))
      return
    }
    cloud?.sendTab(url: url.absoluteString, title: tab.title, to: mac.device)
    showToast(String(localized: "Envoyé à \(mac.name)"))
  }

  /// What this device shares.
  var syncSnapshot: SyncSnapshot {
    SyncSnapshot(spaces: spaces, favorites: favorites, settings: syncedSettings,
                 adblockOff: blocker.disabledHosts, visits: history.visits)
  }

  func setSyncEnabled(_ on: Bool) {
    UserDefaults.standard.set(on, forKey: Self.syncKey)
    if on {
      startSync()
    } else {
      cloud?.stop()
      cloud = nil
    }
  }

  /// "Effacer les données de Bro dans iCloud": the data there goes, sync
  /// stops everywhere (`onErased`); refused, it goes on.
  func deleteCloudData() async {
    guard let cloud else { return }
    await cloud.deleteCloudData()
    if case .failed(let message) = cloud.status {
      showToast(String(localized: "Effacement impossible : \(message)"))
    }
  }
}
