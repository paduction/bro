import BroKit
import UIKit
import WebKit

extension Browser: TabDelegate {
  func tabDidChange(_ tab: Tab) {
    if !tab.record.isPrivate, let url = tab.url {
      history.setTitle(tab.title, for: url.absoluteString)
    }
    scheduleSave()
  }

  func tabDidFinishLoading(_ tab: Tab) {
    guard let url = tab.url, let host = url.host() else { return }
    if !tab.record.isPrivate {
      history.add(url: url.absoluteString, title: tab.title)
      scheduleSave()
    }
    // The page's own icon, better than the guessed one.
    tab.webView?.evaluateJavaScript(Favicons.declaredIconsScript) { result, _ in
      let urls = (result as? [String] ?? []).compactMap(URL.init(string:))
      MainActor.assumeIsolated {
        Favicons.shared.pageDeclared(urls, for: host)
      }
    }
  }

  /// A page of the main frame is about to load: the blocker's rules for
  /// its site.
  func tab(_ tab: Tab, willLoad url: URL) {
    guard let controller = tab.webView?.configuration.userContentController
    else { return }
    if blocker.isDisabled(on: url) != blocker.isDisabled(on: tab.url)
      || controller.userScripts.isEmpty
    {
      blocker.apply(to: controller, for: url)
    }
  }

  func tabDidCommit(_ tab: Tab) {
    // Handoff: the Mac (or another device) can continue the page.
    updateActivity()
  }

  func tab(_ tab: Tab?, didStart download: WKDownload) {
    downloads.start(download)
  }

  /// A window the page opens: a new tab of the day, right after this one,
  /// shown.
  func tab(_ tab: Tab, openWindowWith configuration: WKWebViewConfiguration,
           request: URLRequest) -> WKWebView? {
    let record = TabRecord(space: tab.record.space.isEmpty ? activeSpaceID
                             : tab.record.space,
                           url: request.url?.absoluteString ?? "",
                           isPrivate: tab.record.isPrivate)
    let new = Tab(record: record)
    new.delegate = self
    let view = WKWebView(frame: .zero, configuration: configuration)
    new.adopt(view)
    let index = (tabs.firstIndex { $0 === tab }).map { $0 + 1 } ?? 0
    insertTab(new, at: index)
    show(new)
    return view
  }

  func tabDidAskToClose(_ tab: Tab) {
    close(tab, toast: false)
  }

  // MARK: - Handoff

  /// The shown page, for Handoff (Safari or Bro on the Mac picks it up).
  func updateActivity() {
    guard let tab = current, !tab.record.isPrivate, let url = tab.url,
      url.scheme?.hasPrefix("http") == true
    else {
      activity?.invalidate()
      activity = nil
      return
    }
    if activity == nil {
      activity = NSUserActivity(activityType: NSUserActivityTypeBrowsingWeb)
      activity?.isEligibleForHandoff = true
    }
    activity?.webpageURL = url
    activity?.title = tab.title
    activity?.becomeCurrent()
  }
}
