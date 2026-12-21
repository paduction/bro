import Foundation

/// An open tab, as kept between launches (the page itself: its history,
/// saved apart by the app).
public struct TabRecord: Codable, Hashable, Identifiable, Sendable {
  public var id: String
  /// Its Space; empty for a favorite's tab, which every Space shares.
  public var space: String
  public var url: String
  public var title: String
  /// The pinned site or favorite it opened from (its row stays when the tab
  /// closes, asleep).
  public var pinned: String?
  public var favorite: String?
  public var isPrivate: Bool
  /// When it was last shown: tabs left alone are frozen after a while.
  public var lastShown: Date

  public init(id: String = PinnedEntry.newID(), space: String, url: String,
              title: String = "", pinned: String? = nil,
              favorite: String? = nil, isPrivate: Bool = false,
              lastShown: Date = .now) {
    self.id = id
    self.space = space
    self.url = url
    self.title = title
    self.pinned = pinned
    self.favorite = favorite
    self.isPrivate = isPrivate
    self.lastShown = lastShown
  }

  /// An "Aujourd'hui" tab: neither a pinned site's nor a favorite's.
  public var isToday: Bool { pinned == nil && favorite == nil }
}

/// Everything Bro keeps between launches, but the history and the pages.
public struct BrowserState: Codable, Sendable {
  public var spaces: [Space]
  public var favorites: [Favorite]
  /// Private tabs are never saved.
  public var tabs: [TabRecord]
  public var activeSpace: String
  /// Each Space's shown tab.
  public var shown: [String: String]

  public init(spaces: [Space], favorites: [Favorite] = [],
              tabs: [TabRecord] = [], activeSpace: String? = nil,
              shown: [String: String] = [:]) {
    self.spaces = spaces
    self.favorites = favorites
    self.tabs = tabs
    self.activeSpace = activeSpace ?? spaces.first?.id ?? ""
    self.shown = shown
  }

  /// A first start's: Perso and Travail, sharing the app's website data,
  /// as on the Mac.
  public static func firstStart(perso: String, travail: String) -> BrowserState {
    let first = Space(name: perso, hue: 295)
    let second = Space(name: travail, hue: 250)
    return BrowserState(spaces: [first, second])
  }

  /// Reads `url`; nil when absent or unreadable.
  public static func load(from url: URL) -> BrowserState? {
    guard let data = try? Data(contentsOf: url) else { return nil }
    let decoder = JSONDecoder()
    decoder.dateDecodingStrategy = .iso8601
    guard var state = try? decoder.decode(BrowserState.self, from: data),
      !state.spaces.isEmpty
    else { return nil }
    state.repair()
    return state
  }

  public func save(to url: URL) throws {
    var copy = self
    copy.tabs.removeAll(where: \.isPrivate)
    let encoder = JSONEncoder()
    encoder.dateEncodingStrategy = .iso8601
    encoder.outputFormatting = [.prettyPrinted, .sortedKeys]
    try FileManager.default.createDirectory(
      at: url.deletingLastPathComponent(), withIntermediateDirectories: true)
    try encoder.encode(copy).write(to: url, options: .atomic)
  }

  /// What a crash or an older version may have left inconsistent.
  mutating func repair() {
    let ids = Set(spaces.map(\.id))
    tabs.removeAll { !$0.space.isEmpty && !ids.contains($0.space) }
    if !ids.contains(activeSpace) { activeSpace = spaces[0].id }
    let tabIDs = Set(tabs.map(\.id))
    shown = shown.filter { ids.contains($0.key) && tabIDs.contains($0.value) }
  }
}
