import Foundation

@testable import BroKit
@testable import BroSync

/// The server, as CloudKit behaves where it matters here: a save based on
/// an old version is refused (with the server's version), and each device
/// fetches what changed since its last fetch.
final class FakeCloud {
  enum SaveResult {
    case saved(SyncRecord)
    case conflict(SyncRecord)
  }

  private(set) var stored: [String: SyncRecord] = [:]
  private var version = 0
  private var log: [(sequence: Int, name: String)] = []

  func save(_ record: SyncRecord) -> SaveResult {
    if let server = stored[record.name], server.tag != record.tag {
      return .conflict(server)
    }
    version += 1
    var saved = record
    saved.tag = "v\(version)"
    stored[record.name] = saved
    log.append((version, record.name))
    return .saved(saved)
  }

  func delete(_ name: String) {
    version += 1
    stored.removeValue(forKey: name)
    log.append((version, name))
  }

  /// What changed after `token`, and the new token.
  func changes(since token: Int) -> (saved: [SyncRecord], deleted: [String], token: Int) {
    let names = Set(log.filter { $0.sequence > token }.map(\.name))
    return (names.compactMap { stored[$0] }.sorted { $0.name < $1.name },
            names.filter { stored[$0] == nil }.sorted(), version)
  }

  /// Puts a record as another app version would (the Mac's fields).
  func inject(_ record: SyncRecord) {
    var record = record
    record.tag = stored[record.name]?.tag
    if case .saved = save(record) {} else { fatalError("conflict") }
  }
}

/// A device: its state, its replica, its place in the server's changes.
struct Device {
  var replica: SyncReplica
  var state: SyncSnapshot
  var token = 0
  /// Ids the first sync changed.
  var ids: [String: String] = [:]

  init(_ name: String, state: SyncSnapshot = SyncSnapshot()) {
    replica = SyncReplica(device: name)
    self.state = state
  }

  /// A change made in the app, then handed to the replica.
  mutating func edit(at now: Date, _ change: (inout SyncSnapshot) -> Void) {
    change(&state)
    replica.record(state, now: now)
  }

  /// First sync: everything on the server, matched with this state.
  mutating func join(_ cloud: FakeCloud, at now: Date) {
    let all = cloud.changes(since: 0)
    let result = replica.join(remote: all.saved, local: state, now: now)
    state = result.snapshot
    ids = result.ids
    token = all.token
    push(cloud)
  }

  /// Fetch, merge, send (a refused save: merge the server's, send again).
  mutating func sync(_ cloud: FakeCloud) {
    pull(cloud)
    push(cloud)
    pull(cloud)
  }

  mutating func pull(_ cloud: FakeCloud) {
    let changes = cloud.changes(since: token)
    replica.receive(saved: changes.saved, deleted: changes.deleted)
    state = replica.snapshot(local: state)
    token = changes.token
  }

  mutating func push(_ cloud: FakeCloud) {
    for _ in 0..<3 {
      let toSave = replica.recordsToSave
      if toSave.isEmpty { break }
      for record in toSave {
        switch cloud.save(record) {
        case .saved(let saved): replica.didSave([saved])
        case .conflict(let server):
          replica.receive(saved: [server])
          state = replica.snapshot(local: state)
        }
      }
    }
    for name in replica.pendingDeletes {
      cloud.delete(name)
    }
    replica.didDelete(Array(replica.pendingDeletes))
  }
}

extension SyncSnapshot {
  /// Two Spaces like the demo's: Perso (a folder with two sites, one site),
  /// Travail; two shared favorites.
  static func sample() -> SyncSnapshot {
    let lisbonne = PinnedEntry(id: "f1", title: "Voyage", url: "", isFolder: true,
                               expanded: true, hue: nil, renamed: false, children: [
      PinnedEntry(id: "p1", title: "Vols", url: "https://vols.fr", isFolder: false,
                  expanded: true, hue: nil, renamed: false, children: []),
      PinnedEntry(id: "p2", title: "Appart", url: "https://appart.fr", isFolder: false,
                  expanded: true, hue: nil, renamed: false, children: []),
    ])
    let banque = PinnedEntry(id: "p3", title: "Banque", url: "https://banque.fr",
                             isFolder: false, expanded: true, hue: nil, renamed: false,
                             children: [])
    return SyncSnapshot(
      spaces: [
        Space(id: "perso", name: "Perso", hue: 295, partition: "",
              pinned: [lisbonne, banque]),
        Space(id: "travail", name: "Travail", hue: 250, pinned: [
          .init(id: "p4", title: "Linear", url: "https://linear.app", isFolder: false,
                expanded: true, hue: nil, renamed: false, children: []),
        ]),
      ],
      favorites: [
        Favorite(id: "fav1", title: "Gmail", url: "https://mail.google.com/", size: .big),
        Favorite(id: "fav2", title: "YouTube", url: "https://youtube.com"),
      ],
      settings: ["adblock": "on"])
  }
}

extension Date {
  /// Minute `n` of a test.
  static func at(_ n: Int) -> Date { Date(timeIntervalSince1970: 1_800_000_000 + Double(n) * 60) }
}
