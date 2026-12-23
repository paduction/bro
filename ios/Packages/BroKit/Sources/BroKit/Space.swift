import Foundation

/// A Space: the Mac's (spaces_prefs.h), same JSON keys.
public struct Space: Codable, Hashable, Sendable, Identifiable {
  public var id: String
  public var name: String
  /// OKLCH hue; lightness and chroma come from the design system.
  public var hue: Int
  /// Its search engine's keyword ("google.com"); empty: the default.
  public var search: String
  /// A line icon's name; empty: a plain dot.
  public var icon: String
  /// Its website data (cookies, sign-ins): empty, the app's default store,
  /// shared by every Space (as on the Mac, as in Arc). The Mac can still
  /// separate a Space (its id, or another Space's); the iPhone no longer
  /// does: it pours those into the shared store (Browser.shareSignIns).
  public var partition: String
  /// Its own favorites instead of the shared ones.
  public var ownFavorites: Bool
  public var pinned: [PinnedEntry]
  /// How strongly its color tints the Mac's window (0, 1, 2); the iPhone
  /// has none (nil) and leaves it as it is.
  public var intensity: Int?
  /// The Mac window's gradient (spaces_prefs.h, SpaceTheme); as above.
  public var theme: Int?
  /// Its profile on the Mac (its sign-ins, history and extensions apart from
  /// the other Spaces'); empty: the common one; nil: not said, left as it is.
  public var profile: String?

  /// The favorites it shows (Favorite.space): its own, or those shared by
  /// the Spaces of its profile (spaces_prefs.h, SharedFavoritesOf).
  public var favoritesScope: String {
    if ownFavorites { return id }
    guard let profile, !profile.isEmpty else { return "" }
    return "profile:\(profile)"
  }

  public init(id: String = PinnedEntry.newID(), name: String, hue: Int,
              search: String = "", icon: String = "", partition: String? = nil,
              ownFavorites: Bool = false, pinned: [PinnedEntry] = [],
              intensity: Int? = nil, theme: Int? = nil,
              profile: String? = nil) {
    self.id = id
    self.name = name
    self.hue = hue
    self.search = search
    self.icon = icon
    // A new Space shares the app's sign-ins, as on the Mac.
    self.partition = partition ?? ""
    self.ownFavorites = ownFavorites
    self.pinned = pinned
    self.intensity = intensity
    self.theme = theme
    self.profile = profile
  }

  enum CodingKeys: String, CodingKey {
    case id, name, hue, search, icon, partition, pinned, intensity, theme, profile
    case ownFavorites = "own_favorites"
  }

  public init(from decoder: Decoder) throws {
    let c = try decoder.container(keyedBy: CodingKeys.self)
    id = try c.decode(String.self, forKey: .id)
    name = try c.decodeIfPresent(String.self, forKey: .name) ?? ""
    hue = try c.decodeIfPresent(Int.self, forKey: .hue) ?? 295
    search = try c.decodeIfPresent(String.self, forKey: .search) ?? ""
    icon = try c.decodeIfPresent(String.self, forKey: .icon) ?? ""
    partition = try c.decodeIfPresent(String.self, forKey: .partition) ?? ""
    ownFavorites =
      try c.decodeIfPresent(Bool.self, forKey: .ownFavorites) ?? false
    pinned = try c.decodeIfPresent([PinnedEntry].self, forKey: .pinned) ?? []
    intensity = try c.decodeIfPresent(Int.self, forKey: .intensity)
    theme = try c.decodeIfPresent(Int.self, forKey: .theme)
    profile = try c.decodeIfPresent(String.self, forKey: .profile)
  }

  /// One of the Spaces a first start makes (Mac or iPhone), in either
  /// language: "perso" ("Perso", "Personal") or "travail" ("Travail",
  /// "Work"); nil for any other name.
  public static func startingKind(_ name: String) -> String? {
    switch SearchText.fold(name).trimmingCharacters(in: .whitespaces) {
    case "perso", "personal": "perso"
    case "travail", "work": "travail"
    default: nil
    }
  }

  public var accent: OKLCH { .accent(hue: hue) }
  public var searchEngine: SearchEngine { .with(id: search) }

  /// The hue a new Space takes: the first of the 7 no Space has yet.
  public static func freeHue(among spaces: [Space]) -> Int {
    let used = Set(spaces.map(\.hue))
    return OKLCH.spaceHues.first { !used.contains($0) } ?? OKLCH.spaceHues[0]
  }
}

extension Array where Element == Space {
  /// Every Space shares the app's sign-ins from now on (as on the Mac): the
  /// stores some kept to themselves, once each, to pour into the shared
  /// one; the active Space's last, its sign-ins winning.
  public mutating func shareSignIns(active: String) -> [String] {
    var partitions: [String] = []
    let order = filter { $0.id != active } + filter { $0.id == active }
    for space in order where !space.partition.isEmpty {
      partitions.removeAll { $0 == space.partition }
      partitions.append(space.partition)
    }
    for i in indices { self[i].partition = "" }
    return partitions
  }
}
