import Foundation

/// What the address field does with what was typed: open an address, or
/// search the web with the Space's engine.
public enum AddressInput {
  /// An address when the text looks like one ("lemonde.fr", "localhost:8000",
  /// "http://…"), else a search.
  public static func resolve(_ text: String, engine: SearchEngine) -> URL? {
    let text = text.trimmingCharacters(in: .whitespacesAndNewlines)
    guard !text.isEmpty else { return nil }
    if let url = address(text) {
      return url
    }
    return engine.searchURL(for: text)
  }

  /// True when the text opens as an address rather than a search.
  public static func isAddress(_ text: String) -> Bool {
    address(text.trimmingCharacters(in: .whitespacesAndNewlines)) != nil
  }

  /// The host as the bar shows it: without "www.", "app." or "web.".
  public static func displayHost(_ url: URL?) -> String {
    guard let host = url?.host(percentEncoded: false) else { return "" }
    for prefix in ["www.", "app.", "web."] where host.hasPrefix(prefix) {
      return String(host.dropFirst(prefix.count))
    }
    return host
  }

  /// The address as the field shows it to edit: readable ("Wikipédia",
  /// not "Wikip%C3%A9dia").
  public static func editableText(_ url: URL?) -> String {
    guard let url else { return "" }
    let text = url.absoluteString
    return text.removingPercentEncoding ?? text
  }

  static func address(_ text: String) -> URL? {
    if text.contains(" ") {
      return nil
    }
    let lower = text.lowercased()
    for scheme in ["http://", "https://", "about:", "file://"]
    where lower.hasPrefix(scheme) {
      return URL(string: text)
    }
    // Hosts on this machine or the network: plain http.
    let host = String(lower.prefix { $0 != "/" && $0 != "?" && $0 != "#" })
    let name = String(host.prefix { $0 != ":" })
    if name == "localhost" || name.hasSuffix(".localhost") || isIPv4(name) {
      return URL(string: "http://" + text)
    }
    // A dot between two names, the last one letters: "lemonde.fr".
    let labels = name.split(separator: ".", omittingEmptySubsequences: false)
    guard labels.count >= 2, labels.allSatisfy({ !$0.isEmpty }),
      let tld = labels.last, tld.count >= 2, tld.allSatisfy(\.isLetter)
    else {
      return nil
    }
    return URL(string: "https://" + text)
  }

  static func isIPv4(_ text: String) -> Bool {
    let parts = text.split(separator: ".", omittingEmptySubsequences: false)
    return parts.count == 4 && parts.allSatisfy { UInt8($0) != nil }
  }
}
