import BroKit
import SwiftUI
import WebKit

/// Watches a page's scrolling: pulled down from its top (a reload), and
/// going down or up (the bar slips away, comes back). WebKit keeps the
/// scroll view's delegate: its offset is observed, its pan followed.
@MainActor
final class PageScrollWatcher: NSObject {
  /// How far the page is pulled down past its top, finger on it.
  var onPull: (CGFloat) -> Void = { _ in }
  /// Let go: how far it was.
  var onPullEnd: (CGFloat) -> Void = { _ in }
  /// The bar slips away (true) or comes back.
  var onBarHidden: (Bool) -> Void = { _ in }

  private weak var scrollView: UIScrollView?
  private var observation: NSKeyValueObservation?
  private var pageObservation: NSKeyValueObservation?
  /// The pan started with the page at its top: pulling it down reloads.
  private var fromTop = false
  private var pulled: CGFloat = 0
  private var lastY: CGFloat = 0
  /// Scrolled the same way since the last turn, in points (+ down the page).
  private var run: CGFloat = 0
  private var barHidden = false

  /// Scrolled that far one way, the bar goes or comes back.
  static let turn: CGFloat = 28

  func attach(_ webView: WKWebView?) {
    let view = webView?.scrollView
    guard view !== scrollView else { return }
    detach()
    guard let view else { return }
    scrollView = view
    lastY = view.contentOffset.y
    view.panGestureRecognizer.addTarget(self, action: #selector(panned(_:)))
    observation = view.observe(\.contentOffset, options: [.new]) { [weak self] view, _ in
      MainActor.assumeIsolated { self?.scrolled(view) }
    }
    // Another page: the bar is back.
    pageObservation = webView?.observe(\.url, options: [.new]) { [weak self] _, _ in
      MainActor.assumeIsolated { self?.showBar() }
    }
  }

  func detach() {
    scrollView?.panGestureRecognizer.removeTarget(self, action: #selector(panned(_:)))
    observation = nil
    pageObservation = nil
    scrollView = nil
    if pulled > 0 { pulled = 0; onPull(0) }
    fromTop = false
    run = 0
    setBarHidden(false)
  }

  /// Back on screen: a new page.
  func showBar() {
    run = 0
    setBarHidden(false)
  }

  private func top(_ view: UIScrollView) -> CGFloat { -view.adjustedContentInset.top }

  private func bottom(_ view: UIScrollView) -> CGFloat {
    max(top(view), view.contentSize.height - view.bounds.height + view.adjustedContentInset.bottom)
  }

  @objc private func panned(_ pan: UIPanGestureRecognizer) {
    guard let view = scrollView else { return }
    switch pan.state {
    case .began:
      fromTop = view.contentOffset.y <= top(view) + 1 && !view.isZooming
    case .ended, .cancelled, .failed:
      if fromTop, pulled > 0 {
        let distance = pulled
        pulled = 0
        onPullEnd(distance)
      }
      fromTop = false
    default:
      break
    }
  }

  private func scrolled(_ view: UIScrollView) {
    let y = view.contentOffset.y
    // Pulled down past the top, the finger still on the page.
    if fromTop, view.isTracking {
      let distance = max(0, top(view) - y)
      if distance != pulled {
        pulled = distance
        onPull(distance)
      }
    }

    let top = top(view), bottom = bottom(view)
    let clamped = min(max(y, top), bottom)
    let delta = clamped - lastY
    lastY = clamped
    // Only the visitor's scrolling, on a page longer than the screen.
    guard view.isDragging || view.isDecelerating, !view.isZooming,
      bottom - top > 2 * Self.turn
    else { return }
    // At the top or at the end: the bar is there.
    if clamped <= top + 8 || clamped >= bottom - 2 {
      run = 0
      setBarHidden(false)
      return
    }
    if delta > 0 {
      run = max(0, run) + delta
    } else if delta < 0 {
      run = min(0, run) + delta
    }
    if run > Self.turn {
      setBarHidden(true)
    } else if run < -Self.turn {
      setBarHidden(false)
    }
  }

  private func setBarHidden(_ hidden: Bool) {
    guard hidden != barHidden else { return }
    barHidden = hidden
    onBarHidden(hidden)
  }
}

/// Pulling the page down to reload it: how far, and whether letting go
/// reloads.
struct RefreshPull: Equatable {
  var dy: CGFloat = 0

  /// Past the page's top (already slowed down by the scroll view's bounce).
  static let reloadDistance: CGFloat = 72

  var isOn: Bool { dy > 0 }
  var isArmed: Bool { dy >= Self.reloadDistance }
  var progress: CGFloat { min(1, dy / Self.reloadDistance) }
  /// The drop comes out once the page has left its place.
  var dropProgress: CGFloat { min(1, max(0, (dy - 8) / (Self.reloadDistance - 8))) }
}

/// The drop over the page's top as it is pulled down: a turning arrow in
/// glass, filled with the Space's color once letting go reloads, with a
/// ring of light as it does (as the bar's "+"). While the page reloads,
/// the arrow turns on.
struct RefreshDrop: View {
  let pull: RefreshPull
  let refreshing: Bool
  let accent: Color
  @State private var ring = 1.0

  var body: some View {
    let on = pull.isArmed || refreshing
    let t = refreshing ? 1 : pull.dropProgress
    let size = on ? Pull.armedDropSize : 18 + (Pull.dropSize - 18) * t
    TimelineView(.animation(paused: !refreshing)) { context in
      let spin = refreshing
        ? context.date.timeIntervalSinceReferenceDate.truncatingRemainder(dividingBy: 0.8) / 0.8 * 360
        : 0
      Image(systemName: "arrow.clockwise")
        .font(.system(size: 20, weight: .bold))
        .foregroundStyle(on ? .white : accent)
        .scaleEffect(0.3 + 0.7 * t)
        // The arrow turns with the pull, then on its own.
        .rotationEffect(.degrees(pull.progress * 240 + spin))
        .opacity(min(1, max(0, (t - 0.3) * 4)))
    }
    .frame(width: size, height: size)
    .glassEffect(.regular.tint(accent.opacity(on ? 0.95 : 0.16)), in: .circle)
    .background {
      Circle()
        .stroke(accent, lineWidth: 2.5 * (1 - ring))
        .scaleEffect(1 + 1.3 * ring)
        .opacity(1 - ring)
    }
    .onChange(of: pull.isArmed) { _, armed in
      guard armed, !refreshing else { return }
      ring = 0
      withAnimation(.easeOut(duration: 0.7)) { ring = 1 }
    }
    .offset(y: on ? 10 : 0)
    .animation(.spring(duration: 0.38, bounce: 0.45), value: on)
    .allowsHitTesting(false)
    .accessibilityHidden(true)
  }
}

/// Over the page's top while it is pulled down: the Space's color and its
/// neighbors on the wheel, coming down from the top.
struct RefreshGlow: View {
  let progress: CGFloat
  let space: Space

  var body: some View {
    let base = space.accent
    let near = Color(OKLCH(base.l + 0.1, base.c * 0.9, base.h + 42))
    let far = Color(OKLCH(base.l + 0.04, base.c * 0.9, base.h - 38))
    GeometryReader { geometry in
      let w = geometry.size.width
      ZStack {
        blob(near, w * 0.9).offset(x: -w * 0.3 * (0.4 + 0.6 * progress))
        blob(far, w * 0.9).offset(x: w * 0.3 * (0.4 + 0.6 * progress))
        blob(Color(base), w * 0.8).offset(y: 40 * progress)
      }
      .frame(width: w)
      .offset(y: -w * (0.62 - 0.17 * progress))
      .frame(width: w, height: geometry.size.height, alignment: .top)
    }
    .opacity(progress)
    .ignoresSafeArea()
    .allowsHitTesting(false)
    .accessibilityHidden(true)
  }

  private func blob(_ color: Color, _ size: CGFloat) -> some View {
    RadialGradient(colors: [color.opacity(0.55), color.opacity(0.2), color.opacity(0)],
                   center: .center, startRadius: 0, endRadius: size / 2)
      .frame(width: size, height: size)
  }
}

/// The reload pulled from the page: the drop's state, the tick as it arms.
@MainActor @Observable
final class PageRefresher {
  private(set) var pull = RefreshPull()
  private(set) var refreshing = false
  @ObservationIgnored private lazy var tick = UIImpactFeedbackGenerator(style: .medium)
  @ObservationIgnored private var task: Task<Void, Never>?

  func move(_ dy: CGFloat) {
    guard !refreshing else { return }
    if !pull.isOn { tick.prepare() }
    let wasArmed = pull.isArmed
    pull.dy = dy
    if pull.isArmed, !wasArmed {
      tick.impactOccurred()
      Sounds.drop.play()
    }
  }

  /// Let go: past the distance, the page reloads and the drop turns until
  /// it is loaded (a little while at least, at most a few seconds).
  func end(_ dy: CGFloat, tab: Tab) {
    guard !refreshing else { return }
    guard dy >= RefreshPull.reloadDistance else {
      withAnimation(.spring(duration: 0.4, bounce: 0.25)) { pull.dy = 0 }
      return
    }
    tab.webView?.reload()
    withAnimation(.spring(duration: 0.4, bounce: 0.3)) {
      refreshing = true
      pull.dy = 0
    }
    task?.cancel()
    task = Task { [weak self, weak tab] in
      try? await Task.sleep(for: .milliseconds(700))
      for _ in 0..<60 where tab?.isLoading == true && !Task.isCancelled {
        try? await Task.sleep(for: .milliseconds(100))
      }
      guard !Task.isCancelled else { return }
      withAnimation(.spring(duration: 0.35, bounce: 0)) { self?.refreshing = false }
    }
  }

  /// Another tab: nothing pulled, nothing turning.
  func reset() {
    task?.cancel()
    pull.dy = 0
    refreshing = false
  }
}
