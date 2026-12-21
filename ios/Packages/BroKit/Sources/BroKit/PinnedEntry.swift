import Foundation

/// A Space's pinned site, or a folder of them: the Mac's PinnedEntry
/// (pinned_entries.h), same JSON keys. Folders nest up to `maxFolderDepth`
/// levels.
public struct PinnedEntry: Codable, Hashable, Identifiable, Sendable {
  public var id: String
  public var title: String
  /// Sites only.
  public var url: String
  public var isFolder: Bool
  /// Folders only.
  public var expanded: Bool
  /// Folders: a Space hue for the folder icon; nil: neutral.
  public var hue: Int?
  /// Sites: named by the user, the name replaces the page's title.
  public var renamed: Bool
  /// Folders only.
  public var children: [PinnedEntry]

  public static let maxFolderDepth = 3

  public static func site(title: String, url: String) -> PinnedEntry {
    PinnedEntry(id: newID(), title: title, url: url, isFolder: false,
                expanded: true, hue: nil, renamed: false, children: [])
  }

  public static func folder(title: String) -> PinnedEntry {
    PinnedEntry(id: newID(), title: title, url: "", isFolder: true,
                expanded: true, hue: nil, renamed: false, children: [])
  }

  /// Lowercase UUIDs, as the Mac's.
  public static func newID() -> String { UUID().uuidString.lowercased() }

  enum CodingKeys: String, CodingKey {
    case id, title, url, folder, expanded, hue, renamed, children
  }

  public init(id: String, title: String, url: String, isFolder: Bool,
              expanded: Bool, hue: Int?, renamed: Bool,
              children: [PinnedEntry]) {
    self.id = id
    self.title = title
    self.url = url
    self.isFolder = isFolder
    self.expanded = expanded
    self.hue = hue
    self.renamed = renamed
    self.children = children
  }

  public init(from decoder: Decoder) throws {
    let c = try decoder.container(keyedBy: CodingKeys.self)
    id = try c.decode(String.self, forKey: .id)
    title = try c.decodeIfPresent(String.self, forKey: .title) ?? ""
    isFolder = try c.decodeIfPresent(Bool.self, forKey: .folder) ?? false
    url = try c.decodeIfPresent(String.self, forKey: .url) ?? ""
    expanded = try c.decodeIfPresent(Bool.self, forKey: .expanded) ?? true
    hue = try c.decodeIfPresent(Int.self, forKey: .hue)
    renamed = try c.decodeIfPresent(Bool.self, forKey: .renamed) ?? false
    children = try c.decodeIfPresent([PinnedEntry].self, forKey: .children) ?? []
  }

  public func encode(to encoder: Encoder) throws {
    var c = encoder.container(keyedBy: CodingKeys.self)
    try c.encode(id, forKey: .id)
    try c.encode(title, forKey: .title)
    if isFolder {
      try c.encode(true, forKey: .folder)
      try c.encode(expanded, forKey: .expanded)
      try c.encode(children, forKey: .children)
      try c.encodeIfPresent(hue, forKey: .hue)
    } else {
      try c.encode(url, forKey: .url)
      if renamed { try c.encode(true, forKey: .renamed) }
    }
  }
}

/// Lookups and edits on a Space's pinned tree (pinned_entries.h's).
public extension Array where Element == PinnedEntry {
  func find(_ id: String) -> PinnedEntry? {
    for entry in self {
      if entry.id == id { return entry }
      if let found = entry.children.find(id) { return found }
    }
    return nil
  }

  /// Applies `change` to entry `id`; false when absent.
  @discardableResult
  mutating func update(_ id: String, _ change: (inout PinnedEntry) -> Void)
    -> Bool
  {
    for i in indices {
      if self[i].id == id {
        change(&self[i])
        return true
      }
      if self[i].children.update(id, change) { return true }
    }
    return false
  }

  /// Removes and returns the entry (a folder comes with its children).
  mutating func take(_ id: String) -> PinnedEntry? {
    if let i = firstIndex(where: { $0.id == id }) {
      return remove(at: i)
    }
    for i in indices {
      if let found = self[i].children.take(id) { return found }
    }
    return nil
  }

  /// The folder holding `id` (nil: the root, or absent).
  func parent(of id: String) -> PinnedEntry? {
    for entry in self where entry.isFolder {
      if entry.children.contains(where: { $0.id == id }) { return entry }
      if let found = entry.children.parent(of: id) { return found }
    }
    return nil
  }

  /// How deep `id` is (0: at the root), or -1 when absent.
  func depth(of id: String) -> Int {
    for entry in self {
      if entry.id == id { return 0 }
      let d = entry.children.depth(of: id)
      if d >= 0 { return d + 1 }
    }
    return -1
  }

  /// Adds `entry` at the end of folder `folderID`'s children (the root's
  /// when nil, not a folder, or nesting folders too deep).
  mutating func add(_ entry: PinnedEntry, toFolder folderID: String? = nil) {
    if let folderID, let target = find(folderID), target.isFolder,
      depth(of: folderID) + 1 + entry.folderLevels <= PinnedEntry.maxFolderDepth
    {
      update(folderID) {
        $0.children.append(entry)
        $0.expanded = true
      }
      return
    }
    append(entry)
  }

  /// Adds `entry` just before (or after) `anchorID`, in the list holding the
  /// anchor; at the root's end without it.
  mutating func insert(_ entry: PinnedEntry, next anchorID: String,
                       after: Bool) {
    if let i = firstIndex(where: { $0.id == anchorID }) {
      insert(entry, at: after ? i + 1 : i)
      return
    }
    for i in indices where self[i].children.find(anchorID) != nil {
      self[i].children.insert(entry, next: anchorID, after: after)
      return
    }
    append(entry)
  }

  /// Replaces folder `id` by its children, in place.
  @discardableResult
  mutating func dissolve(_ id: String) -> Bool {
    if let i = firstIndex(where: { $0.id == id && $0.isFolder }) {
      let children = self[i].children
      replaceSubrange(i...i, with: children)
      return true
    }
    for i in indices where self[i].children.dissolve(id) { return true }
    return false
  }

  /// Every site, folders opened, in display order.
  var sites: [PinnedEntry] {
    flatMap { $0.isFolder ? $0.children.sites : [$0] }
  }

  /// Every folder, nested ones included, in display order.
  var folders: [PinnedEntry] {
    flatMap { $0.isFolder ? [$0] + $0.children.folders : [] }
  }
}

extension PinnedEntry {
  /// Levels of folders in this entry, itself included (0 for a site).
  var folderLevels: Int {
    isFolder ? 1 + (children.map(\.folderLevels).max() ?? 0) : 0
  }
}
