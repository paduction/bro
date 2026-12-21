import BroKit
import BroSync
import Foundation

// SyncProbe                 writes and reads a probe record (S0)
// SyncProbe --clean         deletes the Bro zone
// SyncProbe --dump          lists the zone's records
// SyncProbe --device show   a test device: syncs, prints its state
//   --device rename-space OLD NEW | add-favorite TITLE URL
//   | add-pinned SPACE TITLE URL | remove-pinned TITLE | remove-space NAME
//   | remove-favorite TITLE | remove-visits URL-PREFIX | reset
//   | watch (fetches every 5 s for a minute) | send-tab DEVICE-NAME URL
//   | forget-device DEVICE-NAME | adblock-off HOST | adblock-on HOST
//   | set-setting KEY JSON | clear-settings | erase (Bro's data in iCloud)
// BRO_PROBE_EMPTY=1: a device with nothing (its first sync adds nothing).
let arguments = Array(CommandLine.arguments.dropFirst())
if arguments.first == "--db-token", arguments.count == 2 {
  await CloudProbe.databaseToken(arguments[1],
    file: URL.temporaryDirectory.appending(path: "bro-db-token"))
} else if arguments.first == "--db-test" {
  await CloudProbe.databaseChangesTest()
} else if arguments.first == "--dump" {
  await CloudProbe.dump()
} else if arguments.first == "--clean" {
  await CloudProbe.clean()
} else if arguments.first == "--device" {
  await TestDevice.run(Array(arguments.dropFirst()))
} else {
  await CloudProbe.run(device: "mac")
}

/// A Mac stand-in (until Bro Mac syncs, S3): its state in a JSON file,
/// synced by the same engine as the iPhone's.
@MainActor
enum TestDevice {
  struct State: Codable {
    var spaces: [Space]
    var favorites: [Favorite]
    var settings: [String: String] = [:]
    var adblockOff: Set<String> = []
    var visits: [Visit] = []

    static let first = State(
      spaces: [
        Space(name: "Perso", hue: 295, partition: "", pinned: [
          .site(title: "Le Monde", url: "https://www.lemonde.fr/"),
        ]),
        Space(name: "Travail", hue: 250, pinned: [
          .site(title: "Linear", url: "https://linear.app/"),
        ]),
      ],
      favorites: [Favorite(title: "Gmail", url: "https://mail.google.com/", size: .big)])

    var snapshot: SyncSnapshot {
      SyncSnapshot(spaces: spaces, favorites: favorites, settings: settings,
                   adblockOff: adblockOff, visits: visits)
    }
  }

  /// BRO_PROBE_DEVICE=b: a second test device, in its own folder.
  static let folder = URL.applicationSupportDirectory.appending(
    path: "BroSyncProbe" + (ProcessInfo.processInfo.environment["BRO_PROBE_DEVICE"].map { "-" + $0 } ?? ""))
  static let stateURL = folder.appending(path: "state.json")
  static var state = ProcessInfo.processInfo.environment["BRO_PROBE_EMPTY"] != nil
    ? State(spaces: [], favorites: []) : State.first

  static func run(_ command: [String]) async {
    if command.first == "reset" {
      try? FileManager.default.removeItem(at: folder)
      print("[device] remis à zéro")
      return
    }
    if let data = try? Data(contentsOf: stateURL),
      let saved = try? JSONDecoder().decode(State.self, from: data)
    {
      state = saved
    }
    let cloud = CloudSync(
      storeURL: folder.appending(path: "sync.json"),
      currentState: { state.snapshot },
      adopt: { snapshot, _ in
        state.spaces = snapshot.spaces
        state.favorites = snapshot.favorites
        state.settings = snapshot.settings
        state.adblockOff = snapshot.adblockOff
        state.visits = snapshot.visits
        save()
      })
    cloud.start()
    guard await settle(cloud) else { return }
    // Everything there first: a command acts on what the others did.
    await cloud.syncNow()

    if command.first == "watch" {
      // Same engine for a minute: fetches every 5 s.
      for _ in 0..<12 {
        await cloud.syncNow()
        print("[device] \(Date.now.formatted(date: .omitted, time: .standard)) historique \(state.visits.count)")
        try? await Task.sleep(for: .seconds(5))
      }
      cloud.storeNow()
      return
    }
    var changed = true
    switch command.first ?? "show" {
    case "rename-space" where command.count == 3:
      if let i = state.spaces.firstIndex(where: { $0.name == command[1] }) {
        state.spaces[i].name = command[2]
      }
    case "add-favorite" where command.count == 3:
      state.favorites.append(Favorite(title: command[1], url: command[2]))
    case "add-pinned" where command.count == 4:
      if let i = state.spaces.firstIndex(where: { $0.name == command[1] }) {
        state.spaces[i].pinned.append(.site(title: command[2], url: command[3]))
      }
    case "send-tab" where command.count == 3:
      // To the device whose name starts so ("iPhone", the Mac's name).
      if let device = cloud.otherDevices.first(where: { $0.name.hasPrefix(command[1]) }) {
        cloud.sendTab(url: command[2], title: "Envoi de test", to: device.device)
        print("[device] onglet envoyé à \(device.name)")
      } else {
        print("[device] appareils : \(cloud.otherDevices.map(\.name))")
      }
    case "forget-device" where command.count == 2:
      for device in cloud.otherDevices where device.name.hasPrefix(command[1]) {
        cloud.forgetDevice(device.device)
        print("[device] oublié : \(device.name)")
      }
    case "adblock-off" where command.count == 2:
      state.adblockOff.insert(command[1])
    case "adblock-on" where command.count == 2:
      state.adblockOff.remove(command[1])
    case "clear-settings":
      state.settings = [:]
    case "erase":
      await cloud.deleteCloudData()
      changed = false
    case "set-setting" where command.count == 3:
      state.settings[command[1]] = command[2]
    case "remove-space" where command.count == 2:
      state.spaces.removeAll { $0.name == command[1] }
    case "remove-favorite" where command.count == 2:
      state.favorites.removeAll { $0.title == command[1] }
    case "remove-visits" where command.count == 2:
      let gone = Set(state.visits.map(\.url).filter { $0.hasPrefix(command[1]) })
      state.visits.removeAll { gone.contains($0.url) }
      cloud.deleteVisits(gone)
    case "remove-pinned" where command.count == 2:
      for i in state.spaces.indices {
        if let entry = state.spaces[i].pinned.sites.first(where: { $0.title == command[1] }) {
          _ = state.spaces[i].pinned.take(entry.id)
        }
      }
    default:
      changed = false
    }
    if changed {
      save()
      cloud.localChanged()
      await cloud.syncNow()
    }
    cloud.storeNow()
    print("[device] état : \(cloud.status)")
    for space in state.spaces {
      print("[device] Space \(space.name) : \(space.pinned.sites.map(\.title).joined(separator: ", "))")
    }
    print("[device] Favoris : \(state.favorites.map(\.title).joined(separator: ", "))")
    print("[device] Historique : \(state.visits.count) pages")
    print("[device] Anti-pub coupé : \(state.adblockOff.sorted().joined(separator: ", "))")
    print("[device] Réglages : \(state.settings.keys.sorted().joined(separator: ", "))")
    for device in cloud.otherDevices {
      print("[device] Appareil \(device.name) : \(device.tabs.count) onglets")
    }
  }

  /// Waits for the first fetch and send (30 s at most).
  static func settle(_ cloud: CloudSync) async -> Bool {
    for _ in 0..<60 {
      switch cloud.status {
      case .upToDate:
        return true
      case .noAccount, .full, .failed, .erased:
        print("[device] état : \(cloud.status)")
        return false
      default:
        try? await Task.sleep(for: .milliseconds(500))
      }
    }
    print("[device] pas de réponse d'iCloud")
    return false
  }

  static func save() {
    try? FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
    if let data = try? JSONEncoder().encode(state) { try? data.write(to: stateURL, options: .atomic) }
  }
}
