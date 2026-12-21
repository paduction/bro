import UIKit
import WebKit

/// A tab's web view delegate: what happens around loads, windows the page
/// opens, downloads, its alerts. Tells the browser.
@MainActor
final class TabNavigation: NSObject, WKNavigationDelegate, WKUIDelegate {
  weak var tab: Tab?

  private var delegate: TabDelegate? { tab?.delegate }

  // MARK: - Loading

  func webView(_ webView: WKWebView,
               decidePolicyFor action: WKNavigationAction,
               preferences: WKWebpagePreferences)
    async -> (WKNavigationActionPolicy, WKWebpagePreferences)
  {
    guard let url = action.request.url, let tab else { return (.allow, preferences) }
    // Other apps' links: mail, phone, App Store…
    if let scheme = url.scheme?.lowercased(),
      !["http", "https", "about", "data", "blob", "file", "javascript"].contains(scheme)
    {
      if await UIApplication.shared.canOpenURL(url) {
        await UIApplication.shared.open(url)
      }
      return (.cancel, preferences)
    }
    if action.shouldPerformDownload {
      return (.download, preferences)
    }
    if action.targetFrame?.isMainFrame ?? false {
      delegate?.tab(tab, willLoad: url)
    }
    return (.allow, preferences)
  }

  func webView(_ webView: WKWebView,
               decidePolicyFor response: WKNavigationResponse)
    async -> WKNavigationResponsePolicy
  {
    // What WebKit can't show (an archive, an installer…) is downloaded.
    if !response.canShowMIMEType { return .download }
    if let http = response.response as? HTTPURLResponse,
      let disposition = http.value(forHTTPHeaderField: "Content-Disposition"),
      disposition.lowercased().hasPrefix("attachment")
    {
      return .download
    }
    return .allow
  }

  func webView(_ webView: WKWebView, didCommit navigation: WKNavigation!) {
    guard let tab else { return }
    tab.blockedAds = 0
    tab.blockedTrackers = 0
    delegate?.tabDidCommit(tab)
  }

  func webView(_ webView: WKWebView, navigationAction: WKNavigationAction,
               didBecome download: WKDownload) {
    delegate?.tab(tab, didStart: download)
  }

  func webView(_ webView: WKWebView, navigationResponse: WKNavigationResponse,
               didBecome download: WKDownload) {
    delegate?.tab(tab, didStart: download)
  }

  func webView(_ webView: WKWebView, didFailProvisionalNavigation navigation: WKNavigation!,
               withError error: Error) {
    showError(error, in: webView)
  }

  func webView(_ webView: WKWebView, didFail navigation: WKNavigation!,
               withError error: Error) {
    showError(error, in: webView)
  }

  func webViewWebContentProcessDidTerminate(_ webView: WKWebView) {
    // iOS took the page's memory back: it reloads.
    webView.reload()
  }

  /// A page that can't load says why, in Bro's words.
  private func showError(_ error: Error, in webView: WKWebView) {
    let nsError = error as NSError
    // Cancelled (another load began), or a download, or a blocked frame.
    guard nsError.code != NSURLErrorCancelled, nsError.code != 102,
      nsError.domain != "WebKitErrorDomain" || nsError.code != 104
    else { return }
    let failing = (nsError.userInfo[NSURLErrorFailingURLErrorKey] as? URL)
    let message: String
    switch nsError.code {
    case NSURLErrorNotConnectedToInternet, NSURLErrorNetworkConnectionLost:
      message = String(localized: "Pas de connexion à Internet.")
    case NSURLErrorCannotFindHost, NSURLErrorDNSLookupFailed:
      message = String(localized: "Ce site est introuvable. Vérifiez l’adresse.")
    case NSURLErrorTimedOut:
      message = String(localized: "Le site met trop de temps à répondre.")
    case NSURLErrorServerCertificateUntrusted, NSURLErrorServerCertificateHasBadDate,
      NSURLErrorServerCertificateHasUnknownRoot, NSURLErrorServerCertificateNotYetValid,
      NSURLErrorSecureConnectionFailed:
      message = String(localized: "La connexion à ce site n’est pas sûre : Bro ne l’ouvre pas.")
    default:
      message = nsError.localizedDescription
    }
    let host = failing?.host() ?? ""
    let html = """
      <!doctype html><meta name="viewport" content="width=device-width">
      <style>
        body { font: -apple-system-body; margin: 0; padding: 120px 28px;
               color: #2a2c33; background: #fbfbfa; }
        @media (prefers-color-scheme: dark) { body { color: #eceef2; background: #222326; } }
        h1 { font-size: 24px; margin: 0 0 8px; }
        p { color: #6b6e78; font-size: 16px; line-height: 1.4; }
      </style>
      <h1>\(host.isEmpty ? String(localized: "Page indisponible") : host)</h1>
      <p>\(message)</p>
      """
    webView.loadHTMLString(html, baseURL: failing)
  }

  // MARK: - Windows, alerts

  /// A link or script opening a window: a new tab next to this one.
  func webView(_ webView: WKWebView,
               createWebViewWith configuration: WKWebViewConfiguration,
               for action: WKNavigationAction,
               windowFeatures: WKWindowFeatures) -> WKWebView? {
    guard let tab else { return nil }
    return delegate?.tab(tab, openWindowWith: configuration, request: action.request)
  }

  func webViewDidClose(_ webView: WKWebView) {
    guard let tab else { return }
    delegate?.tabDidAskToClose(tab)
  }

  func webView(_ webView: WKWebView,
               runJavaScriptAlertPanelWithMessage message: String,
               initiatedByFrame frame: WKFrameInfo) async {
    await present(title: frame.request.url?.host() ?? "", message: message,
                  choices: [(String(localized: "OK"), .default)])
  }

  func webView(_ webView: WKWebView,
               runJavaScriptConfirmPanelWithMessage message: String,
               initiatedByFrame frame: WKFrameInfo) async -> Bool {
    await present(title: frame.request.url?.host() ?? "", message: message,
                  choices: [(String(localized: "Annuler"), .cancel),
                            (String(localized: "OK"), .default)]) == 1
  }

  func webView(_ webView: WKWebView,
               runJavaScriptTextInputPanelWithPrompt prompt: String,
               defaultText: String?,
               initiatedByFrame frame: WKFrameInfo) async -> String? {
    await withCheckedContinuation { continuation in
      let alert = UIAlertController(title: frame.request.url?.host(),
                                    message: prompt, preferredStyle: .alert)
      alert.addTextField { $0.text = defaultText }
      alert.addAction(UIAlertAction(title: String(localized: "Annuler"),
                                    style: .cancel) { _ in
        continuation.resume(returning: nil)
      })
      alert.addAction(UIAlertAction(title: String(localized: "OK"), style: .default) { _ in
        continuation.resume(returning: alert.textFields?.first?.text)
      })
      if !Self.presentOnTop(alert) { continuation.resume(returning: nil) }
    }
  }

  /// Camera and microphone: iOS asks (once per site and session).
  func webView(_ webView: WKWebView,
               decideMediaCapturePermissionsFor origin: WKSecurityOrigin,
               initiatedBy frame: WKFrameInfo,
               type: WKMediaCaptureType) async -> WKPermissionDecision {
    .prompt
  }

  private func present(title: String, message: String,
                       choices: [(String, UIAlertAction.Style)]) async -> Int {
    await withCheckedContinuation { continuation in
      let alert = UIAlertController(title: title, message: message,
                                    preferredStyle: .alert)
      for (index, choice) in choices.enumerated() {
        alert.addAction(UIAlertAction(title: choice.0, style: choice.1) { _ in
          continuation.resume(returning: index)
        })
      }
      if !Self.presentOnTop(alert) { continuation.resume(returning: 0) }
    }
  }

  /// Shows a UIKit controller over everything; false when there's no window.
  @discardableResult
  static func presentOnTop(_ controller: UIViewController) -> Bool {
    guard let scene = UIApplication.shared.connectedScenes
      .compactMap({ $0 as? UIWindowScene }).first,
      var top = scene.keyWindow?.rootViewController
    else { return false }
    while let presented = top.presentedViewController { top = presented }
    top.present(controller, animated: true)
    return true
  }
}
