import Foundation

/// A Space's search engine. Its id is the keyword the Mac stores in a Space
/// ("google.com", "duckduckgo.com"…: spaces_prefs.h, `search`).
public struct SearchEngine: Hashable, Sendable, Identifiable {
  public let id: String
  public let name: String
  let template: String  // "%s": the query.

  public func searchURL(for query: String) -> URL? {
    var allowed = CharacterSet.urlQueryAllowed
    allowed.remove(charactersIn: "&=+?#")
    let encoded =
      query.addingPercentEncoding(withAllowedCharacters: allowed) ?? query
    return URL(string: template.replacingOccurrences(of: "%s", with: encoded))
  }

  public static let google = SearchEngine(
    id: "google.com", name: "Google",
    template: "https://www.google.com/search?q=%s")
  public static let duckDuckGo = SearchEngine(
    id: "duckduckgo.com", name: "DuckDuckGo",
    template: "https://duckduckgo.com/?q=%s")
  public static let bing = SearchEngine(
    id: "bing.com", name: "Bing", template: "https://www.bing.com/search?q=%s")
  public static let ecosia = SearchEngine(
    id: "ecosia.org", name: "Ecosia",
    template: "https://www.ecosia.org/search?q=%s")
  public static let qwant = SearchEngine(
    id: "qwant.com", name: "Qwant", template: "https://www.qwant.com/?q=%s")

  public static let all: [SearchEngine] = [
    .google, .duckDuckGo, .bing, .ecosia, .qwant,
  ]

  /// The engine of that keyword; an empty or unknown one: Google, the
  /// browser's default.
  public static func with(id: String) -> SearchEngine {
    all.first { $0.id == id } ?? .google
  }
}
