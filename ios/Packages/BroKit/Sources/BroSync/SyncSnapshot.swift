import BroKit
import CryptoKit
import Foundation

/// What a device shares (docs/SYNC.md §2): its Spaces with their pinned
/// trees, the favorites, the shared settings, the sites where the ad
/// blocker is off, the recent history. And, apart, its own open tabs.
public struct SyncSnapshot: Equatable, Sendable {
  public var spaces: [Space]
  public var favorites: [Favorite]
  public var settings: [String: String]
  public var adblockOff: Set<String>
  /// The history: only the last `SyncSnapshot.historyDays` days sync.
  public var visits: [Visit]

  public static let historyDays = 90

  public init(spaces: [Space] = [], favorites: [Favorite] = [],
              settings: [String: String] = [:], adblockOff: Set<String> = [],
              visits: [Visit] = []) {
    self.spaces = spaces
    self.favorites = favorites
    self.settings = settings
    self.adblockOff = adblockOff
    self.visits = visits
  }
}

/// A device's open tabs ("Sur le Mac", "Sur l'iPhone").
public struct DeviceTabs: Codable, Equatable, Sendable {
  public struct Tab: Codable, Equatable, Sendable {
    public var url: String
    public var title: String
    /// Its Space's id.
    public var space: String

    public init(url: String, title: String, space: String) {
      self.url = url
      self.title = title
      self.space = space
    }
  }

  public enum Kind: String, Codable, Sendable {
    case mac
    case iphone
  }

  public var device: String
  public var name: String
  public var kind: Kind
  public var tabs: [Tab]
  public var updated: Date

  public init(device: String, name: String, kind: Kind, tabs: [Tab], updated: Date) {
    self.device = device
    self.name = name
    self.kind = kind
    self.tabs = tabs
    self.updated = updated
  }
}

/// A tab another device sent here.
public struct SentTab: Equatable, Sendable {
  public var url: String
  public var title: String
  /// The sending device's name ("iPhone", "MacBook de David").
  public var from: String
  public var date: Date

  init?(_ record: SyncRecord) {
    guard record.type == .sent, let url = record["url"]?.string else { return nil }
    self.url = url
    title = record["title"]?.string ?? ""
    from = record["from"]?.string ?? ""
    date = record["date"]?.date ?? .distantPast
  }
}

/// Snapshots to records and back.
enum SyncMapping {
  // MARK: - To records (fields only; stamps and order keys come from the
  // replica)

  /// Every record of `snapshot`, with its group for ordering (nil: not
  /// ordered): the Spaces, one group per (Space, folder), the favorites.
  static func records(from snapshot: SyncSnapshot, now: Date)
    -> [(record: SyncRecord, group: String?)]
  {
    var result: [(SyncRecord, String?)] = []
    for space in snapshot.spaces {
      var fields: [String: SyncValue] = [
        "name": .string(space.name),
        "hue": .int(space.hue),
        "search": .string(space.search),
        "icon": .string(space.icon),
        "ownFavorites": .bool(space.ownFavorites),
      ]
      // The Mac's only: absent here, kept as it is in iCloud.
      if let intensity = space.intensity { fields["intensity"] = .int(intensity) }
      if let theme = space.theme { fields["theme"] = .int(theme) }
      if let profile = space.profile { fields["profile"] = .string(profile) }
      result.append((SyncRecord(type: .space, key: space.id, fields: fields), "spaces"))
      func add(_ entries: [PinnedEntry], parent: String) {
        for entry in entries {
          result.append((SyncRecord(type: .pinned, key: entry.id, fields: [
            "space": .string(space.id),
            "parent": .string(parent),
            "isFolder": .bool(entry.isFolder),
            "title": .string(entry.title),
            "url": .string(entry.url),
            "renamed": .bool(entry.renamed),
            "hue": entry.hue.map(SyncValue.int) ?? .null,
          ]), "pinned:\(space.id):\(parent)"))
          if entry.isFolder { add(entry.children, parent: entry.id) }
        }
      }
      add(space.pinned, parent: "")
    }
    for favorite in snapshot.favorites {
      result.append((SyncRecord(type: .favorite, key: favorite.id, fields: [
        "space": .string(favorite.space),
        "title": .string(favorite.title),
        "url": .string(favorite.url),
        "size": .string(favorite.size.rawValue),
      ]), "favorites"))
    }
    for (key, value) in snapshot.settings {
      result.append((SyncRecord(type: .setting, key: key,
                                fields: ["value": .string(value)]), nil))
    }
    for host in snapshot.adblockOff {
      result.append((SyncRecord(type: .adblock, key: host,
                                fields: ["host": .string(host)]), nil))
    }
    let since = now.addingTimeInterval(-Double(SyncSnapshot.historyDays) * 86_400)
    for visit in snapshot.visits where visit.date >= since {
      result.append((SyncRecord(type: .visit, key: digest(visit.url), fields: [
        "url": .string(visit.url),
        "title": .string(visit.title),
        "lastVisit": .date(visit.date),
        "count": .int(visit.count),
      ]), nil))
    }
    return result
  }

  static func record(from tabs: DeviceTabs) -> SyncRecord {
    // Sorted keys: the same tabs, the same text (compared to find changes).
    let encoder = JSONEncoder()
    encoder.outputFormatting = .sortedKeys
    let list = (try? encoder.encode(tabs.tabs)).flatMap {
      String(data: $0, encoding: .utf8)
    } ?? "[]"
    return SyncRecord(type: .tabs, key: tabs.device, fields: [
      "name": .string(tabs.name),
      "kind": .string(tabs.kind.rawValue),
      "tabs": .string(list),
      "updated": .date(tabs.updated),
    ])
  }

  /// A visit's record key: the same address gives the same record on every
  /// device.
  static func digest(_ url: String) -> String {
    SHA256.hash(data: Data(url.utf8)).prefix(16)
      .map { String(format: "%02x", $0) }.joined()
  }

  // MARK: - From records

  /// The snapshot `records` describe; what doesn't sync (a Space's
  /// partition, a folder's open state) comes from `local`.
  static func snapshot(from records: [SyncRecord], local: SyncSnapshot) -> SyncSnapshot {
    let byType = Dictionary(grouping: records, by: \.type)
    func ordered(_ type: RecordType) -> [SyncRecord] {
      (byType[type] ?? []).sorted {
        let a = $0["order"]?.string ?? "", b = $1["order"]?.string ?? ""
        return a != b ? a < b : $0.name < $1.name
      }
    }
    let localSpaces = Dictionary(local.spaces.map { ($0.id, $0) }, uniquingKeysWith: { a, _ in a })
    var expanded: [String: Bool] = [:]
    for space in local.spaces {
      for folder in space.pinned.folders { expanded[folder.id] = folder.expanded }
    }

    // Pinned entries by (Space, parent), in order.
    let pinned = ordered(.pinned)
    let spaceIDs = Set((byType[.space] ?? []).map(\.key))
    var children: [String: [SyncRecord]] = [:]
    let pinnedIDs = Set(pinned.map(\.key))
    for record in pinned {
      let space = record["space"]?.string ?? ""
      guard spaceIDs.contains(space) else { continue }
      var parent = record["parent"]?.string ?? ""
      // Its folder isn't there (deleted, or not arrived yet): at the root.
      if !parent.isEmpty, !pinnedIDs.contains(parent) { parent = "" }
      children["\(space):\(parent)", default: []].append(record)
    }
    func entry(_ record: SyncRecord, _ space: String, seen: inout Set<String>) -> PinnedEntry {
      let isFolder = record["isFolder"]?.bool ?? false
      return PinnedEntry(
        id: record.key,
        title: record["title"]?.string ?? "",
        url: record["url"]?.string ?? "",
        isFolder: isFolder,
        expanded: expanded[record.key] ?? true,
        hue: record["hue"]?.int,
        renamed: record["renamed"]?.bool ?? false,
        // Deeper than the Mac allows (two devices nesting at once): kept
        // anyway, nothing is dropped.
        children: isFolder ? tree(space, record.key, seen: &seen) : [])
    }
    func tree(_ space: String, _ parent: String, seen: inout Set<String>) -> [PinnedEntry] {
      (children["\(space):\(parent)"] ?? []).compactMap { record in
        guard seen.insert(record.key).inserted else { return nil }
        return entry(record, space, seen: &seen)
      }
    }
    let pinnedBySpace = Dictionary(grouping: pinned) { $0["space"]?.string ?? "" }

    var snapshot = SyncSnapshot()
    for record in ordered(.space) {
      let local = localSpaces[record.key]
      var seen: Set<String> = []
      var entries = tree(record.key, "", seen: &seen)
      // Folders inside each other (moved into one another on two devices):
      // at the root rather than lost.
      for orphan in pinnedBySpace[record.key] ?? [] where seen.insert(orphan.key).inserted {
        entries.append(entry(orphan, record.key, seen: &seen))
      }
      snapshot.spaces.append(Space(
        id: record.key,
        name: record["name"]?.string ?? "",
        hue: record["hue"]?.int ?? 295,
        search: record["search"]?.string ?? "",
        icon: record["icon"]?.string ?? "",
        // A Space new here shares the app's sign-ins.
        partition: local?.partition ?? "",
        ownFavorites: record["ownFavorites"]?.bool ?? false,
        pinned: entries,
        intensity: record["intensity"]?.int,
        theme: record["theme"]?.int,
        profile: record["profile"]?.string))
    }
    for record in ordered(.favorite) {
      snapshot.favorites.append(Favorite(
        id: record.key,
        title: record["title"]?.string ?? "",
        url: record["url"]?.string ?? "",
        size: Favorite.Size(rawValue: record["size"]?.string ?? "") ?? .normal,
        space: record["space"]?.string ?? ""))
    }
    for record in byType[.setting] ?? [] {
      if let value = record["value"]?.string { snapshot.settings[record.key] = value }
    }
    snapshot.adblockOff = Set((byType[.adblock] ?? []).map(\.key))
    snapshot.visits = (byType[.visit] ?? []).compactMap { record in
      guard let url = record["url"]?.string, let date = record["lastVisit"]?.date
      else { return nil }
      return Visit(url: url, title: record["title"]?.string ?? "", date: date,
                   count: record["count"]?.int ?? 1)
    }
    .sorted { $0.date > $1.date }
    return snapshot
  }

  static func deviceTabs(from record: SyncRecord) -> DeviceTabs? {
    guard record.type == .tabs,
      let kind = DeviceTabs.Kind(rawValue: record["kind"]?.string ?? ""),
      let data = record["tabs"]?.string?.data(using: .utf8),
      let tabs = try? JSONDecoder().decode([DeviceTabs.Tab].self, from: data)
    else { return nil }
    return DeviceTabs(device: record.key, name: record["name"]?.string ?? "",
                      kind: kind, tabs: tabs,
                      updated: record["updated"]?.date ?? .distantPast)
  }
}
