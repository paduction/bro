import SwiftUI
import WebKit

/// Shows a tab's web view; the bar floats over the page's bottom, which
/// WebKit keeps clear (`obscuredContentInsets`: fixed footers included).
struct WebViewHost: UIViewRepresentable {
  let tab: Tab
  var bottomInset: CGFloat
  /// The page pulled down past its top, let go (PageScrollWatcher).
  var onPull: (CGFloat) -> Void = { _ in }
  var onPullEnd: (CGFloat) -> Void = { _ in }
  /// Scrolling down hides the bar, scrolling up brings it back.
  var onBarHidden: (Bool) -> Void = { _ in }

  func makeCoordinator() -> PageScrollWatcher { PageScrollWatcher() }

  func makeUIView(context: Context) -> UIView {
    let host = UIView()
    host.backgroundColor = .clear
    return host
  }

  static func dismantleUIView(_ host: UIView, coordinator: PageScrollWatcher) {
    coordinator.detach()
  }

  func updateUIView(_ host: UIView, context: Context) {
    let watcher = context.coordinator
    watcher.onPull = onPull
    watcher.onPullEnd = onPullEnd
    watcher.onBarHidden = onBarHidden
    watcher.attach(tab.webView)
    guard let webView = tab.webView else {
      host.subviews.forEach { $0.removeFromSuperview() }
      return
    }
    if webView.superview !== host {
      host.subviews.forEach { $0.removeFromSuperview() }
      // Back from the mini player: full size again.
      webView.removeFromSuperview()
      webView.transform = .identity
      webView.translatesAutoresizingMaskIntoConstraints = false
      host.addSubview(webView)
      NSLayoutConstraint.activate([
        webView.leadingAnchor.constraint(equalTo: host.leadingAnchor),
        webView.trailingAnchor.constraint(equalTo: host.trailingAnchor),
        webView.topAnchor.constraint(equalTo: host.topAnchor),
        webView.bottomAnchor.constraint(equalTo: host.bottomAnchor),
      ])
    }
    var insets = webView.obscuredContentInsets
    if insets.bottom != bottomInset {
      insets.bottom = bottomInset
      webView.obscuredContentInsets = insets
    }
  }
}
