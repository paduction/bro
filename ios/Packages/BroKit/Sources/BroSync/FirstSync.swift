import BroKit
import Foundation

/// The first sync of a device (docs/SYNC.md §3): its "Perso" and the
/// server's "Perso" were made apart, with different ids. They become one:
/// Spaces match by name, favorites and pinned sites by address in the same
/// Space, folders by name. What matched takes the server's id and values;
/// the rest is added. Nothing is deleted.
public struct JoinResult: Sendable {
  /// The state to show and save.
  public var snapshot: SyncSnapshot
  /// This device's ids that became the server's (Spaces, pinned entries,
  /// favorites): the app moves its tabs' references with them.
  public var ids: [String: String]
}

extension SyncReplica {
  /// Joins the server's records (all of them, fetched before anything is
  /// sent) with this device's state. Once, before the first `record`.
  public mutating func join(remote: [SyncRecord], local: SyncSnapshot,
                            now: Date = .now) -> JoinResult {
    receive(saved: remote)
    let server = SyncMapping.snapshot(from: Array(records.values), local: SyncSnapshot())
    var ids: [String: String] = [:]

    // Spaces, by name.
    var serverSpaces = Dictionary(grouping: server.spaces) { SearchText.fold($0.name) }
    for space in local.spaces {
      let key = SearchText.fold(space.name)
      if let match = serverSpaces[key]?.first {
        ids[space.id] = match.id
        serverSpaces[key]?.removeFirst()
      }
    }
    // This device's starting Spaces ("Perso", "Travail"), still empty and
    // named otherwise in iCloud (Spaces renamed or imported from Arc, the
    // other device in another language): not added. Their tabs go to the
    // same kind of Space there ("Personal" for "Perso"), or to the first.
    if let first = server.spaces.first {
      for space in local.spaces where ids[space.id] == nil && space.pinned.isEmpty
        && !local.favorites.contains(where: { $0.space == space.id })
      {
        guard let kind = Space.startingKind(space.name) else { continue }
        ids[space.id] = (server.spaces.first { Space.startingKind($0.name) == kind } ?? first).id
      }
    }
    func spaceID(_ id: String) -> String { ids[id] ?? id }

    // Pinned entries, Space by Space: sites by address, folders by name.
    for space in local.spaces {
      guard let serverSpace = server.spaces.first(where: { $0.id == spaceID(space.id) })
      else { continue }
      var available: [String: [String]] = [:]
      for entry in serverSpace.pinned.allEntries {
        available[Self.matchKey(entry), default: []].append(entry.id)
      }
      for entry in space.pinned.allEntries {
        let key = Self.matchKey(entry)
        if let match = available[key]?.first {
          ids[entry.id] = match
          available[key]?.removeFirst()
        }
      }
    }

    // Favorites, by address in the same Space (or both shared). A second
    // one here at an address already matched is that one too: two tiles of
    // one site in one place are a duplicate.
    var serverFavorites = Dictionary(grouping: server.favorites) {
      "\($0.space)|\(Self.normalized($0.url))"
    }
    var matchedFavorites: [String: String] = [:]
    for favorite in local.favorites {
      let key = "\(spaceID(favorite.space))|\(Self.normalized(favorite.url))"
      if let match = serverFavorites[key]?.first {
        ids[favorite.id] = match.id
        matchedFavorites[key] = match.id
        serverFavorites[key]?.removeFirst()
      } else if let match = matchedFavorites[key] {
        ids[favorite.id] = match
      }
    }

    // This device's state with the server's ids, then the server's state
    // (its values win for what matched) with this device's other elements.
    let renamed = Self.renamed(local, ids: ids)
    var result = SyncMapping.snapshot(from: Array(records.values), local: renamed)
    // A field iCloud doesn't have yet (the Mac's intensity, the first time
    // a Mac syncs): this device's.
    for i in result.spaces.indices {
      let mine = renamed.spaces.first { $0.id == result.spaces[i].id }
      if result.spaces[i].intensity == nil { result.spaces[i].intensity = mine?.intensity }
      if result.spaces[i].theme == nil { result.spaces[i].theme = mine?.theme }
      if result.spaces[i].profile == nil { result.spaces[i].profile = mine?.profile }
    }
    var known = Set(result.spaces.flatMap { [$0.id] + $0.pinned.allEntries.map(\.id) })
    for space in renamed.spaces {
      if let i = result.spaces.firstIndex(where: { $0.id == space.id }) {
        result.spaces[i].pinned.addMissing(space.pinned, known: &known)
      } else {
        result.spaces.append(space)
        known.formUnion(space.pinned.allEntries.map(\.id))
      }
    }
    // This device's other favorites, once per address and place.
    var favoriteIDs = Set(result.favorites.map(\.id))
    var favoriteKeys = Set(result.favorites.map { "\($0.space)|\(Self.normalized($0.url))" })
    for favorite in renamed.favorites
    where favoriteIDs.insert(favorite.id).inserted
      && favoriteKeys.insert("\(favorite.space)|\(Self.normalized(favorite.url))").inserted
    {
      result.favorites.append(favorite)
    }
    result.settings.merge(renamed.settings) { server, _ in server }
    result.adblockOff.formUnion(renamed.adblockOff)
    var visits = Dictionary(result.visits.map { ($0.url, $0) }, uniquingKeysWith: { a, _ in a })
    for visit in renamed.visits where (visits[visit.url]?.date ?? .distantPast) < visit.date {
      visits[visit.url] = visit
    }
    result.visits = visits.values.sorted { $0.date > $1.date }

    joined = true
    record(result, now: now)
    return JoinResult(snapshot: result, ids: ids)
  }

  /// Sites by address, folders by name.
  static func matchKey(_ entry: PinnedEntry) -> String {
    entry.isFolder ? "folder|\(SearchText.fold(entry.title))" : "site|\(normalized(entry.url))"
  }

  /// "https://www.Site.fr/" and "https://www.site.fr" are the same.
  static func normalized(_ url: String) -> String {
    var text = url.trimmingCharacters(in: .whitespaces).lowercased()
    while text.hasSuffix("/") { text.removeLast() }
    return text
  }

  /// `snapshot` with its ids replaced as `ids` says.
  static func renamed(_ snapshot: SyncSnapshot, ids: [String: String]) -> SyncSnapshot {
    func rename(_ entries: [PinnedEntry]) -> [PinnedEntry] {
      entries.map { entry in
        var entry = entry
        entry.id = ids[entry.id] ?? entry.id
        entry.children = rename(entry.children)
        return entry
      }
    }
    var result = snapshot
    for i in result.spaces.indices {
      result.spaces[i].id = ids[result.spaces[i].id] ?? result.spaces[i].id
      result.spaces[i].pinned = rename(result.spaces[i].pinned)
    }
    for i in result.favorites.indices {
      result.favorites[i].id = ids[result.favorites[i].id] ?? result.favorites[i].id
      result.favorites[i].space = ids[result.favorites[i].space] ?? result.favorites[i].space
    }
    return result
  }
}

extension Array where Element == PinnedEntry {
  /// Every entry, folders and their contents included.
  var allEntries: [PinnedEntry] {
    flatMap { [$0] + $0.children.allEntries }
  }

  /// Adds the entries of `other` not already here (by id), each in the
  /// folder of the same id when there is one, else where it was.
  mutating func addMissing(_ other: [PinnedEntry], known: inout Set<String>) {
    for entry in other {
      if known.contains(entry.id) {
        // Here already: its new contents go into it.
        if entry.isFolder {
          update(entry.id) { $0.children.addMissing(entry.children, known: &known) }
        }
        continue
      }
      var added = entry
      added.children = []
      known.insert(entry.id)
      added.children.addMissing(entry.children, known: &known)
      append(added)
    }
  }
}
