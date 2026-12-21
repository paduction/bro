import BroKit
import Observation
import WebKit

/// An open tab. Its web view lives only while needed: a frozen tab has
/// none, just its history (`Store.interactionState`) and a snapshot, and
/// wakes up where it was.
@MainActor @Observable
final class Tab: Identifiable {
  let id: String
  var record: TabRecord
  private(set) var webView: WKWebView?
  private(set) var title: String
  private(set) var url: URL?
  private(set) var isLoading = false
  private(set) var progress = 0.0
  private(set) var canGoBack = false
  /// The page's own color (its theme-color, else its background), behind
  /// the status bar.
  private(set) var topColor: UIColor?
  /// The page as last seen, for a frozen tab's preview.
  var snapshot: UIImage?
  /// Ads and trackers blocked on the page (Blocker's count).
  var blockedAds = 0
  var blockedTrackers = 0
  var blockedCount: Int { blockedAds + blockedTrackers }
  /// Its video or sound plays (the mini player, the row's speaker).
  var isPlaying = false

  @ObservationIgnored private var observations: [NSKeyValueObservation] = []
  @ObservationIgnored weak var delegate: TabDelegate?
  @ObservationIgnored private let navigation = TabNavigation()

  init(record: TabRecord) {
    self.record = record
    id = record.id
    title = record.title
    url = URL(string: record.url)
    navigation.tab = self
  }

  var isFrozen: Bool { webView == nil }
  var host: String { AddressInput.displayHost(url) }

  /// Gives the tab a web view (the page comes back from its saved history,
  /// else from its address).
  func wake(configuration: WKWebViewConfiguration, state: Data?) {
    guard webView == nil else { return }
    adopt(WKWebView(frame: .zero, configuration: configuration))
    if let state {
      webView?.interactionState = state
    } else if let url {
      webView?.load(URLRequest(url: url))
    }
  }

  /// Takes a web view WebKit made (a window the page opened), or a new one.
  func adopt(_ view: WKWebView) {
    view.allowsBackForwardNavigationGestures = true
    view.allowsLinkPreview = true
    view.isInspectable = true
    view.navigationDelegate = navigation
    view.uiDelegate = navigation
    webView = view
    observe(view)
  }

  /// Releases the web view, keeping what brings the page back.
  func freeze() -> Data? {
    guard let view = webView else { return nil }
    let state = view.interactionState as? Data
    observations.removeAll()
    view.stopLoading()
    view.removeFromSuperview()
    webView = nil
    isLoading = false
    progress = 0
    return state
  }

  /// The saved history of a live tab (nil for a frozen one).
  var interactionState: Data? { webView?.interactionState as? Data }

  func load(_ url: URL) {
    self.url = url
    record.url = url.absoluteString
    webView?.load(URLRequest(url: url))
  }

  func reloadOrStop() {
    if isLoading {
      webView?.stopLoading()
    } else {
      webView?.reload()
    }
  }

  func takeSnapshot() async {
    guard let view = webView, view.bounds.width > 0 else { return }
    let config = WKSnapshotConfiguration()
    config.snapshotWidth = NSNumber(value: Double(view.bounds.width))
    snapshot = try? await view.takeSnapshot(configuration: config)
  }

  private func observe(_ view: WKWebView) {
    // KVO calls back on the main thread, where WebKit lives.
    func watch<V>(_ path: KeyPath<WKWebView, V>,
                  _ update: @escaping @MainActor (Tab, WKWebView) -> Void) {
      observations.append(
        view.observe(path, options: [.initial, .new]) { [weak self] view, _ in
          MainActor.assumeIsolated {
            if let self, self.webView === view { update(self, view) }
          }
        })
    }
    watch(\.title) { tab, view in
      guard let title = view.title, !title.isEmpty else { return }
      tab.title = title
      tab.record.title = title
      tab.delegate?.tabDidChange(tab)
    }
    watch(\.url) { tab, view in
      guard let url = view.url else { return }
      tab.url = url
      tab.record.url = url.absoluteString
      tab.delegate?.tabDidChange(tab)
    }
    watch(\.isLoading) { tab, view in
      tab.isLoading = view.isLoading
      if !view.isLoading { tab.delegate?.tabDidFinishLoading(tab) }
    }
    watch(\.estimatedProgress) { $0.progress = $1.estimatedProgress }
    watch(\.canGoBack) { $0.canGoBack = $1.canGoBack }
    watch(\.themeColor) { $0.topColor = $1.themeColor ?? $1.underPageBackgroundColor }
    watch(\.underPageBackgroundColor) {
      $0.topColor = $1.themeColor ?? $1.underPageBackgroundColor
    }
  }
}

@MainActor
protocol TabDelegate: AnyObject {
  func tabDidChange(_ tab: Tab)
  func tabDidFinishLoading(_ tab: Tab)
  func tab(_ tab: Tab, willLoad url: URL)
  func tabDidCommit(_ tab: Tab)
  func tab(_ tab: Tab?, didStart download: WKDownload)
  func tab(_ tab: Tab, openWindowWith configuration: WKWebViewConfiguration,
           request: URLRequest) -> WKWebView?
  func tabDidAskToClose(_ tab: Tab)
}
