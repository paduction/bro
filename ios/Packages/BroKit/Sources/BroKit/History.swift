import Foundation

/// A visited page.
public struct Visit: Codable, Hashable, Sendable {
  public var url: String
  public var title: String
  public var date: Date
  public var count: Int

  public init(url: String, title: String, date: Date = .now, count: Int = 1) {
    self.url = url
    self.title = title
    self.date = date
    self.count = count
  }
}

/// The history: one visit per address (its last), the most recent first,
/// `limit` at most. Private tabs never add to it.
public struct History: Codable, Sendable {
  public private(set) var visits: [Visit] = []
  public var limit = 5000

  public init(visits: [Visit] = []) {
    self.visits = visits
  }

  public mutating func add(url: String, title: String, date: Date = .now) {
    guard url.hasPrefix("http") else { return }
    var visit = Visit(url: url, title: title, date: date)
    if let i = visits.firstIndex(where: { $0.url == url }) {
      visit.count = visits[i].count + 1
      if title.isEmpty { visit.title = visits[i].title }
      visits.remove(at: i)
    }
    visits.insert(visit, at: 0)
    if visits.count > limit { visits.removeLast(visits.count - limit) }
  }

  /// A page's title, once known (it arrives after the address).
  public mutating func setTitle(_ title: String, for url: String) {
    guard !title.isEmpty, let i = visits.firstIndex(where: { $0.url == url })
    else { return }
    visits[i].title = title
  }

  /// Visits whose title or address holds `query` (accents and case aside),
  /// the most recent first.
  public func search(_ query: String, limit: Int = 20) -> [Visit] {
    let q = SearchText.fold(query.trimmingCharacters(in: .whitespaces))
    guard !q.isEmpty else { return [] }
    var found: [Visit] = []
    for visit in visits
    where SearchText.fold(visit.title).contains(q)
      || visit.url.lowercased().contains(q)
    {
      found.append(visit)
      if found.count == limit { break }
    }
    return found
  }

  public mutating func removeAll() { visits.removeAll() }

  public static func load(from url: URL) -> History {
    guard let data = try? Data(contentsOf: url) else { return History() }
    let decoder = JSONDecoder()
    decoder.dateDecodingStrategy = .iso8601
    return (try? decoder.decode(History.self, from: data)) ?? History()
  }

  public func save(to url: URL) throws {
    let encoder = JSONEncoder()
    encoder.dateEncodingStrategy = .iso8601
    try FileManager.default.createDirectory(
      at: url.deletingLastPathComponent(), withIntermediateDirectories: true)
    try encoder.encode(self).write(to: url, options: .atomic)
  }
}

/// Matching typed text: "lisb" finds "Lisbonne", "cafe" finds "Café".
public enum SearchText {
  public static func fold(_ text: String) -> String {
    text.folding(options: [.diacriticInsensitive, .caseInsensitive],
                 locale: nil)
  }

  /// Where `query` is in `text` (accents and case aside), to show it in bold.
  public static func range(of query: String, in text: String)
    -> Range<String.Index>?
  {
    let q = query.trimmingCharacters(in: .whitespaces)
    guard !q.isEmpty else { return nil }
    return text.range(of: q, options: [.diacriticInsensitive, .caseInsensitive])
  }
}
