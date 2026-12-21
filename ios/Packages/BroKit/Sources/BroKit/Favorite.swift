import Foundation

/// A tile of the favorites grid: the Mac's Favorite (favorites.h), same JSON
/// keys. Shared by every Space, unless `space` names the one it belongs to.
public struct Favorite: Codable, Hashable, Identifiable, Sendable {
  /// The tile: 1 × 1, 2 × 1 or 2 × 2.
  public enum Size: String, Codable, CaseIterable, Sendable {
    case normal = "n"
    case wide = "w"
    case big = "xl"
  }

  public var id: String
  public var title: String
  public var url: String
  public var size: Size
  /// Its Space's id, or empty: every Space's.
  public var space: String

  public init(id: String = PinnedEntry.newID(), title: String, url: String,
              size: Size = .normal, space: String = "") {
    self.id = id
    self.title = title
    self.url = url
    self.size = size
    self.space = space
  }

  public init(from decoder: Decoder) throws {
    let c = try decoder.container(keyedBy: CodingKeys.self)
    id = try c.decode(String.self, forKey: .id)
    title = try c.decodeIfPresent(String.self, forKey: .title) ?? ""
    url = try c.decodeIfPresent(String.self, forKey: .url) ?? ""
    size = (try? c.decodeIfPresent(Size.self, forKey: .size)) ?? .normal
    space = try c.decodeIfPresent(String.self, forKey: .space) ?? ""
  }
}
