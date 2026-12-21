import BroKit
import SwiftUI
import WebKit

extension Browser {
  /// The tabs left alone longer than this sleep (the "Gel des onglets"
  /// setting; nil: never).
  var freezeDelay: Duration? {
    let minutes = freezeMinutes
    return minutes > 0 ? .seconds(minutes * 60) : nil
  }

  /// The setting, in minutes (0: never).
  var freezeMinutes: Int {
    _ = freezeSettingChanged
    return UserDefaults.standard.object(forKey: "bro.freezeMinutes") as? Int ?? 20
  }

  /// Forgets the visited pages (the tabs stay).
  func clearHistory() {
    history.removeAll()
    // On the other devices too.
    cloud?.clearHistory()
    scheduleSave()
    showToast(String(localized: "Historique effacé"))
  }

  func setFreezeMinutes(_ minutes: Int) {
    UserDefaults.standard.set(minutes, forKey: "bro.freezeMinutes")
    freezeSettingChanged.toggle()
  }

  /// Once a minute: the tabs left long ago sleep (never the shown one, one
  /// playing, or the mini player's).
  func startFreezing() {
    freezeTimer?.invalidate()
    freezeTimer = Timer.scheduledTimer(withTimeInterval: 60, repeats: true) {
      [weak self] _ in
      MainActor.assumeIsolated { self?.freezeIdleTabs() }
    }
  }

  func freezeIdleTabs() {
    guard let delay = freezeDelay else { return }
    let limit = Date.now.addingTimeInterval(-TimeInterval(delay.components.seconds))
    for tab in tabs where !tab.isFrozen && tab !== current && tab !== miniPlayer
      && !tab.isPlaying && tab.record.lastShown < limit
    {
      freeze(tab)
    }
  }

  // MARK: - Media

  /// Leaving a tab: if its video or sound plays, it goes on in the mini
  /// player (its web view stays awake).
  func leaving(_ tab: Tab) {
    tab.record.lastShown = .now
    guard let view = tab.webView else { return }
    Task {
      let state = await view.requestMediaPlaybackState()
      guard state == .playing, current !== tab else { return }
      tab.isPlaying = true
      miniPlayer = tab
      followMiniPlayer()
    }
  }

  /// The mini player's progress, every second, while it shows.
  private func followMiniPlayer() {
    miniPlayerTask?.cancel()
    miniPlayerTask = Task {
      while !Task.isCancelled, let tab = miniPlayer, let view = tab.webView {
        let result = try? await view.evaluateJavaScript(Self.mediaScript)
        if let values = result as? [Double], values.count == 2, values[1] > 0 {
          miniPlayerProgress = values[0] / values[1]
        } else if result is NSNull || result == nil {
          // Nothing plays anymore: the mini player goes.
          let state = await view.requestMediaPlaybackState()
          if state != .playing {
            tab.isPlaying = false
            miniPlayer = nil
          }
        }
        try? await Task.sleep(for: .seconds(1))
      }
    }
  }

  /// The mini player's ✕: the sound stops.
  func closeMiniPlayer() {
    guard let tab = miniPlayer else { return }
    tab.webView?.evaluateJavaScript(
      "document.querySelectorAll('video,audio').forEach(m => m.pause())")
    tab.isPlaying = false
    miniPlayer = nil
    miniPlayerTask?.cancel()
  }

  /// Back to the playing tab (the mini player's tap).
  func openMiniPlayer() {
    guard let tab = miniPlayer else { return }
    miniPlayer = nil
    miniPlayerTask?.cancel()
    show(tab)
  }

  /// The playing media's position and length.
  static let mediaScript = """
    (() => {
      const m = [...document.querySelectorAll('video,audio')].find(m => !m.paused);
      return m ? [m.currentTime, m.duration || 0] : null;
    })()
    """
}

/// The mini player: the playing tab's page, small, over the corner; a tap
/// brings it back, ✕ stops it.
struct MiniPlayer: View {
  @Environment(Browser.self) private var browser
  let tab: Tab

  var body: some View {
    ZStack(alignment: .topLeading) {
      if let view = tab.webView {
        MiniPage(webView: view)
      }
      Button {
        browser.closeMiniPlayer()
      } label: {
        Image(systemName: "xmark")
          .font(.system(size: 11, weight: .bold))
          .foregroundStyle(.white)
          .frame(width: 26, height: 26)
          .background(.black.opacity(0.45), in: .circle)
      }
      .padding(8)
      .accessibilityLabel(Text("Arrêter"))
      VStack {
        Spacer()
        GeometryReader { geometry in
          ZStack(alignment: .leading) {
            Capsule().fill(.white.opacity(0.25))
            Capsule().fill(.white)
              .frame(width: geometry.size.width * browser.miniPlayerProgress)
          }
        }
        .frame(height: 3)
        .padding(.horizontal, 10)
        .padding(.bottom, 9)
      }
      .allowsHitTesting(false)
    }
    .frame(width: 214, height: 120)
    .background(Color(OKLCH(0.22, 0.005, 260)))
    .clipShape(.rect(cornerRadius: 16))
    .overlay(RoundedRectangle(cornerRadius: 16).strokeBorder(.white.opacity(0.14), lineWidth: 0.5))
    .shadow(color: .black.opacity(0.4), radius: 20, y: 16)
    .contentShape(.rect(cornerRadius: 16))
    .onTapGesture { browser.openMiniPlayer() }
    .accessibilityLabel(Text(tab.title))
    .accessibilityAddTraits(.isButton)
  }
}

/// The playing page, scaled down into the mini player (the web view keeps
/// its size: the page doesn't relayout).
private struct MiniPage: UIViewRepresentable {
  let webView: WKWebView

  func makeUIView(context: Context) -> UIView {
    let host = UIView()
    host.clipsToBounds = true
    host.isUserInteractionEnabled = false
    return host
  }

  func updateUIView(_ host: UIView, context: Context) {
    let width = host.window?.bounds.width ?? 402
    if webView.superview !== host {
      webView.removeFromSuperview()
      webView.translatesAutoresizingMaskIntoConstraints = true
      host.addSubview(webView)
    }
    let scale = 214 / width
    webView.transform = .identity
    webView.frame = CGRect(x: 0, y: 0, width: width, height: 120 / scale)
    webView.transform = CGAffineTransform(scaleX: scale, y: scale)
    webView.frame.origin = .zero
  }
}
