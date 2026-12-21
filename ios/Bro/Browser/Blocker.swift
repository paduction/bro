import BroKit
import Observation
import WebKit

/// The ad and tracker blocker: WebKit's content rules, made from the lists
/// the Mac ships (scripts/ios-adblock-lists.sh), compiled once and kept by
/// WebKit. It can be turned off for a site. WebKit doesn't say what it
/// blocked: a script lists what the page asks for, and the blocked domains
/// tell which were ads or trackers.
@MainActor @Observable
final class Blocker {
  /// Off in the settings: nothing is blocked anywhere.
  var isEnabled: Bool {
    didSet {
      UserDefaults.standard.set(!isEnabled, forKey: "bro.adblock.off")
      onChange?()
    }
  }
  /// Sites where it is off ("Désactiver sur ce site").
  private(set) var disabledHosts: Set<String>
  /// Blocked today, on every site.
  private(set) var todayTotal: Int
  private(set) var lists: [WKContentRuleList] = []

  @ObservationIgnored var onChange: (() -> Void)?
  @ObservationIgnored private var adDomains: Set<String> = []
  @ObservationIgnored private var trackerDomains: Set<String> = []
  @ObservationIgnored private lazy var handler = MessageProxy(blocker: self)
  @ObservationIgnored weak var browser: Browser?

  init() {
    let defaults = UserDefaults.standard
    isEnabled = !defaults.bool(forKey: "bro.adblock.off")
    disabledHosts = Set(defaults.stringArray(forKey: "bro.adblock.disabled") ?? [])
    let day = defaults.string(forKey: "bro.adblock.day")
    todayTotal = day == Self.today ? defaults.integer(forKey: "bro.adblock.today") : 0
    Task { await prepare() }
  }

  private static var today: String {
    Date.now.formatted(.iso8601.year().month().day())
  }

  // MARK: - Rules

  /// Compiles the lists the first time (a few seconds), then finds them in
  /// WebKit's store.
  private func prepare() async {
    guard let folder = Bundle.main.url(forResource: "Blocklists",
                                       withExtension: nil)
    else { return }
    let version = (try? String(contentsOf: folder.appending(path: "VERSION"),
                               encoding: .utf8))?
      .trimmingCharacters(in: .whitespacesAndNewlines) ?? "0"
    let store = WKContentRuleListStore.default()!
    var compiled: [WKContentRuleList] = []
    for name in ["ads", "trackers"] {
      let id = "bro-\(name)-\(version)"
      if let list = try? await store.contentRuleList(forIdentifier: id) {
        compiled.append(list)
        continue
      }
      guard let json = try? String(contentsOf: folder.appending(path: name + ".json"),
                                   encoding: .utf8),
        let list = try? await store.compileContentRuleList(
          forIdentifier: id, encodedContentRuleList: json)
      else { continue }
      compiled.append(list)
    }
    // Older versions' rules go.
    let keep = Set(compiled.map(\.identifier))
    for id in await store.availableIdentifiers() ?? []
    where id.hasPrefix("bro-") && !keep.contains(id) {
      try? await store.removeContentRuleList(forIdentifier: id)
    }
    lists = compiled
    // The domains, for the count (off the main thread: 100 000 lines).
    let (ads, trackers) = await Task.detached {
      func read(_ name: String) -> Set<String> {
        let text = (try? String(contentsOf: folder.appending(path: name + ".txt"),
                                encoding: .utf8)) ?? ""
        return Set(text.split(separator: "\n").map(String.init))
      }
      return (read("ads"), read("trackers"))
    }.value
    adDomains = ads
    trackerDomains = trackers
    onChange?()
  }

  /// The sites as synced from another device.
  func setDisabledHosts(_ hosts: Set<String>) {
    guard hosts != disabledHosts else { return }
    disabledHosts = hosts
    UserDefaults.standard.set(Array(hosts), forKey: "bro.adblock.disabled")
    onChange?()
  }

  func isDisabled(on url: URL?) -> Bool {
    guard isEnabled else { return true }
    guard let host = url?.host() else { return false }
    return disabledHosts.contains(Self.site(host))
  }

  /// "Désactiver sur ce site" (or back on).
  func toggle(for url: URL?) {
    guard let host = url?.host() else { return }
    let site = Self.site(host)
    if disabledHosts.contains(site) {
      disabledHosts.remove(site)
    } else {
      disabledHosts.insert(site)
    }
    UserDefaults.standard.set(Array(disabledHosts), forKey: "bro.adblock.disabled")
    onChange?()
  }

  /// A host without "www.": the site the setting applies to.
  static func site(_ host: String) -> String {
    host.hasPrefix("www.") ? String(host.dropFirst(4)) : host
  }

  /// A tab's web view: the rules (unless off for `url`), the counting
  /// script.
  func install(into controller: WKUserContentController, for url: URL?) {
    controller.add(handler, name: "broResources")
    controller.addUserScript(WKUserScript(
      source: Self.countingScript, injectionTime: .atDocumentStart,
      forMainFrameOnly: true))
    apply(to: controller, for: url)
  }

  /// The rules for a page about to load at `url`.
  func apply(to controller: WKUserContentController, for url: URL?) {
    controller.removeAllContentRuleLists()
    guard !isDisabled(on: url) else { return }
    for list in lists { controller.add(list) }
  }

  // MARK: - Counting

  fileprivate func received(_ urls: [String], from webView: WKWebView?) {
    guard let webView, let tab = browser?.tabs.first(where: { $0.webView === webView }),
      !isDisabled(on: tab.url)
    else { return }
    var ads = 0, trackers = 0
    for string in urls {
      guard let host = URL(string: string)?.host() else { continue }
      if matches(host, adDomains) {
        ads += 1
      } else if matches(host, trackerDomains) {
        trackers += 1
      }
    }
    guard ads + trackers > 0 else { return }
    tab.blockedAds += ads
    tab.blockedTrackers += trackers
    todayTotal += ads + trackers
    let defaults = UserDefaults.standard
    defaults.set(Self.today, forKey: "bro.adblock.day")
    defaults.set(todayTotal, forKey: "bro.adblock.today")
  }

  /// The host or one of its parent domains is listed.
  private func matches(_ host: String, _ domains: Set<String>) -> Bool {
    var name = Substring(host)
    while true {
      if domains.contains(String(name)) { return true }
      guard let dot = name.firstIndex(of: ".") else { return false }
      name = name[name.index(after: dot)...]
      if !name.contains(".") { return false }
    }
  }

  /// Reports, once each, the addresses the page loads or asks for:
  /// elements' sources, fetch and XMLHttpRequest.
  static let countingScript = """
    (() => {
      const seen = new Set();
      let queue = [];
      const add = (u) => {
        if (!u || typeof u !== 'string') return;
        try {
          const url = new URL(u, location.href);
          if (!/^https?:$/.test(url.protocol) || url.hostname === location.hostname) return;
          const key = url.href.split('#')[0];
          if (seen.has(key)) return;
          seen.add(key);
          queue.push(key);
        } catch (e) {}
      };
      const send = () => {
        if (!queue.length) return;
        try { window.webkit.messageHandlers.broResources.postMessage(queue); } catch (e) {}
        queue = [];
      };
      const scan = (root) => {
        root.querySelectorAll && root.querySelectorAll(
          'script[src],img[src],iframe[src],link[href][rel~="stylesheet"],source[src],video[src]'
        ).forEach((e) => add(e.src || e.href));
      };
      const fetch0 = window.fetch;
      if (fetch0) window.fetch = function (input, init) {
        add(typeof input === 'string' ? input : input && input.url);
        return fetch0.apply(this, arguments);
      };
      const open0 = XMLHttpRequest.prototype.open;
      XMLHttpRequest.prototype.open = function (method, url) {
        add(String(url));
        return open0.apply(this, arguments);
      };
      new MutationObserver((records) => {
        for (const r of records) for (const n of r.addedNodes) {
          if (n.nodeType === 1) { add(n.src || n.href); scan(n); }
        }
      }).observe(document, { childList: true, subtree: true });
      document.addEventListener('DOMContentLoaded', () => { scan(document); send(); });
      setInterval(send, 1500);
    })();
    """
}

/// WebKit keeps its message handlers: this one holds the blocker weakly.
private final class MessageProxy: NSObject, WKScriptMessageHandler {
  weak var blocker: Blocker?

  init(blocker: Blocker) { self.blocker = blocker }

  func userContentController(_ controller: WKUserContentController,
                             didReceive message: WKScriptMessage) {
    let urls = message.body as? [String] ?? []
    let webView = message.webView
    MainActor.assumeIsolated {
      blocker?.received(urls, from: webView)
    }
  }
}
