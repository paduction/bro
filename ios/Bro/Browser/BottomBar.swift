import BroKit
import SwiftUI

/// The bar under the page (the prototype's): back, the address pill (shield,
/// site, Space and position, reload), the tabs button.
struct BottomBar: View {
  @Environment(Browser.self) private var browser
  let tab: Tab
  /// The pill dragged sideways (the page follows, the neighbor tab comes
  /// in), then let go.
  var onSwipe: (CGFloat) -> Void = { _ in }
  var onSwipeEnd: (CGFloat, CGFloat) -> Void = { _, _ in }
  /// The pill pulled up (a new tab), let go (its speed), or the touch lost.
  var onPull: (CGFloat) -> Void = { _ in }
  var onPullEnd: (CGFloat) -> Void = { _ in }
  var onDragLost: () -> Void = {}
  var pull = Pull()
  /// While dragged: the page's offset, its width and the neighbor's site
  /// (the pill's site name follows the finger, the neighbor's comes in).
  var swipeDX: CGFloat = 0
  var swipeWidth: CGFloat = 402
  var neighborHost: String?

  /// A private tab's accent: a muted violet.
  static let privateAccent = Color(OKLCH(0.6, 0.07, 285))

  static let height: CGFloat = 50

  var body: some View {
    let accent = tab.record.isPrivate ? Self.privateAccent
      : Theme.accent(browser.space)
    HStack(spacing: 8) {
      Button {
        tab.webView?.goBack()
      } label: {
        Image(systemName: "chevron.left")
          .font(.system(size: 19, weight: .semibold))
          // No page before: clearly off (fg3 alone reads as on over
          // the glass), kept in place so the pill never moves.
          .foregroundStyle(tab.canGoBack ? Theme.fg : Theme.fg3)
          .opacity(tab.canGoBack ? 1 : 0.4)
          .frame(width: Self.height, height: Self.height)
      }
      .disabled(!tab.canGoBack)
      .buttonStyle(CircleGlassStyle())
      .accessibilityLabel(Text("Retour"))

      // The drop's glass and the pill's hold together while close.
      GlassEffectContainer(spacing: 30) {
        ZStack {
          // Always there, behind the pill: made as a pull starts, it would
          // hold it back.
          PullDrop(pull: pull, accent: Theme.accent(browser.space))
            .offset(y: -pull.dropRise)
          pill(accent: accent)
        }
      }
      .offset(y: -pull.lift)

      Button {
        Task { await tab.takeSnapshot() }
        withAnimation(.timingCurve(0.2, 0, 0, 1, duration: 0.3)) {
          browser.screen = .tabs
        }
      } label: {
        TabsIcon()
          .foregroundStyle(Theme.fg)
        .frame(width: Self.height, height: Self.height)
      }
      .buttonStyle(CircleGlassStyle())
      .accessibilityLabel(Text("Onglets"))
    }
    .padding(.horizontal, 14)
  }

  private func pill(accent: Color) -> some View {
    HStack(spacing: 8) {
      Button {
        browser.overlay = .shield
      } label: {
        HStack(spacing: 3) {
          Image(systemName: "shield")
            .font(.system(size: 16, weight: .semibold))
          if tab.blockedCount > 0 {
            Text("\(tab.blockedCount)")
              .font(.system(size: 13, weight: .semibold))
              .monospacedDigit()
          }
        }
        .foregroundStyle(browser.blocker.isDisabled(on: tab.url) ? Theme.fg3
          : Theme.fgToken.mixed(with: tab.record.isPrivate
              ? OKLCH(0.6, 0.07, 285) : browser.space.accent, 0.85))
        .frame(minWidth: 31, minHeight: 40)
        .contentShape(.rect)
      }
      .buttonStyle(.plain)
      .accessibilityLabel(Text("Anti-pub"))
      VStack(spacing: 3) {
        hostLine
        HStack(spacing: 5) {
          Circle().fill(tab.record.isPrivate ? Theme.fg2 : accent)
            .frame(width: 6, height: 6)
          Text(browser.positionLabel)
            .font(.system(size: 11, weight: .medium))
            .monospacedDigit()
            .foregroundStyle(Theme.fg2)
            .lineLimit(1)
        }
      }
      .frame(maxWidth: .infinity, maxHeight: .infinity)
      .contentShape(.rect)
      // A tap opens the search field; a sideways drag changes tab; a pull
      // up opens a new one.
      .modifier(BarDrag(onTap: { browser.search = Browser.Search(newTab: false) },
                        onSwipe: onSwipe, onSwipeEnd: onSwipeEnd, onPull: onPull,
                        onPullEnd: onPullEnd, onLost: onDragLost))
      .accessibilityElement(children: .combine)
      .accessibilityAddTraits(.isButton)
      .accessibilityLabel(Text("Adresse"))
      .accessibilityAction { browser.search = Browser.Search(newTab: false) }
      .accessibilityAction(named: Text("Nouvel onglet")) {
        browser.search = Browser.Search(newTab: true)
      }
      Button {
        tab.reloadOrStop()
      } label: {
        Image(systemName: tab.isLoading ? "xmark" : "arrow.clockwise")
          .font(.system(size: 16, weight: .semibold))
          .foregroundStyle(Theme.fg2)
          .frame(width: 34, height: 34)
      }
      .accessibilityLabel(
        tab.isLoading ? Text("Arrêter") : Text("Recharger"))
    }
    .padding(.leading, 14)
    .padding(.trailing, 8)
    .frame(height: Self.height)
    // Before the glass: added after it, the container's glass covers them.
    .background { LoadingFill(tab: tab, color: accent).id(ObjectIdentifier(tab)) }
    .overlay(alignment: .top) { PullHandle(accent: accent, pull: pull) }
    .glassEffect(.regular.tint(accent.opacity(0.16)), in: .capsule)
    // Lifted while dragged.
    .scaleEffect(swipeDX == 0 ? 1 : 1.04)
    .animation(.snappy(duration: 0.2), value: swipeDX == 0)
  }

  /// The site's name. Dragged, it travels half the page's distance and
  /// fades, the neighbor's coming in from the other side to take its place
  /// as the page does; faded at the edges, never over the buttons.
  private var hostLine: some View {
    let travel = swipeWidth / 2
    let shift = swipeDX / 2
    let progress = min(1, abs(swipeDX) / (swipeWidth * 0.6))
    let edge = swipeDX == 0 ? 0 : 0.12
    return ZStack {
      HStack(spacing: 6) {
        if tab.record.isPrivate {
          MaskIcon(size: 16)
        }
        hostText(tab.host)
      }
      .offset(x: shift)
      .opacity(1 - progress)
      if let neighborHost, swipeDX != 0 {
        hostText(neighborHost)
          .offset(x: shift + (swipeDX < 0 ? travel : -travel))
          .opacity(progress)
      }
    }
    .foregroundStyle(Theme.fg)
    .frame(maxWidth: .infinity)
    .mask {
      LinearGradient(stops: [.init(color: .clear, location: 0),
                             .init(color: .black, location: edge),
                             .init(color: .black, location: 1 - edge),
                             .init(color: .clear, location: 1)],
                     startPoint: .leading, endPoint: .trailing)
    }
  }

  private func hostText(_ host: String) -> some View {
    Text(host.isEmpty ? String(localized: "Nouvel onglet") : host)
      .font(.system(size: 16, weight: .medium))
      .lineLimit(1)
      .truncationMode(.tail)
  }
}

/// A round glass button of the bar: plain glass (interactive glass, redrawn
/// with the bar, can drop a tap), a little smaller while pressed.
struct CircleGlassStyle: ButtonStyle {
  func makeBody(configuration: Configuration) -> some View {
    configuration.label
      .contentShape(.circle)
      .glassEffect(.regular, in: .circle)
      .scaleEffect(configuration.isPressed ? 0.92 : 1)
      .animation(.timingCurve(0.2, 0, 0, 1, duration: 0.2),
                 value: configuration.isPressed)
  }
}

/// The page loading, in the pill: the Space's color flows in from the left,
/// its front soft, a light running over it; full, it fades away. Its own
/// view: it redraws at each image, and redrawing the whole bar would
/// restart its buttons' glass and drop taps.
struct LoadingFill: View {
  let tab: Tab
  let color: Color
  @Environment(\.accessibilityReduceMotion) private var reduceMotion
  @State private var lit = false
  @State private var flow = LoadingFlow()

  var body: some View {
    TimelineView(.animation(paused: !lit)) { context in
      let shown = flow.step(to: context.date, progress: tab.progress, done: !tab.isLoading)
      let light = context.date.timeIntervalSinceReferenceDate
        .truncatingRemainder(dividingBy: 1.5) / 1.5
      Canvas { canvas, size in
        draw(in: canvas, size: size, shown: shown, light: reduceMotion ? nil : light)
      }
    }
    .clipShape(.capsule)
    .opacity(lit ? 1 : 0)
    .onChange(of: tab.isLoading, initial: true) { _, loading in
      if loading {
        flow = LoadingFlow()
        withAnimation(.easeOut(duration: 0.15)) { lit = true }
      } else if lit {
        // Full first.
        withAnimation(.easeIn(duration: 0.4).delay(0.35)) { lit = false }
      }
    }
    .allowsHitTesting(false)
    .accessibilityHidden(true)
  }

  private func draw(in canvas: GraphicsContext, size: CGSize, shown: CGFloat, light: Double?) {
    let soft: CGFloat = 70
    let front = (size.width + soft) * shown
    let left = CGPoint(x: 0, y: 0)
    // The color, deeper toward the front, then gone.
    let fill = Gradient(stops: [
      .init(color: color.opacity(0.2), location: 0),
      .init(color: color.opacity(0.42), location: max(0, 1 - soft / max(front, soft))),
      .init(color: color.opacity(0), location: 1),
    ])
    let filled = CGRect(x: 0, y: 0, width: front, height: size.height)
    canvas.drawLayer { layer in
      layer.fill(Path(filled), with: .linearGradient(
        fill, startPoint: left, endPoint: CGPoint(x: front, y: 0)))
      guard let light else { return }
      // Only over the color, as soft as it at the front.
      layer.blendMode = .sourceAtop
      let band: CGFloat = 110
      let x = -band + (max(front, 120) + band) * light
      let shine = Gradient(colors: [.white.opacity(0), .white.opacity(0.6), .white.opacity(0)])
      layer.fill(Path(CGRect(x: x, y: 0, width: band, height: size.height)),
                 with: .linearGradient(shine, startPoint: CGPoint(x: x, y: 0),
                                       endPoint: CGPoint(x: x + band, y: 0)))
    }
    // The same on the pill's edge, stronger.
    let line = Gradient(stops: [
      .init(color: color, location: 0),
      .init(color: color, location: max(0, 1 - soft / max(front, soft))),
      .init(color: color.opacity(0), location: 1),
    ])
    canvas.stroke(Path(roundedRect: CGRect(origin: .zero, size: size).insetBy(dx: 1, dy: 1),
                       cornerRadius: size.height / 2),
                  with: .linearGradient(line, startPoint: left, endPoint: CGPoint(x: front, y: 0)),
                  lineWidth: 2)
  }
}

/// How full the pill is: WebKit's progress, which stands still then jumps,
/// smoothed; and always a little on its way, slower and slower.
@MainActor private final class LoadingFlow {
  private var start: Date?
  private var last = Date.now
  private var shown: CGFloat = 0

  func step(to now: Date, progress: Double, done: Bool) -> CGFloat {
    if start == nil { (start, last) = (now, now) }
    let own = 0.85 * (1 - exp(-now.timeIntervalSince(start!) / 3.5)) + 0.08
    // At the start, the progress is still the last page's.
    let real = progress < 1 ? progress : 0
    let target = done ? 1 : max(own, real)
    let dt = min(0.1, max(0, now.timeIntervalSince(last)))
    last = now
    shown += (target - shown) * (1 - exp(-dt / (done ? 0.09 : 0.25)))
    return max(0, shown)
  }
}

/// The tabs button's icon (the prototype's, 23 pt on a 24 grid): a square,
/// another's corner behind it. No count: a number there read as a mystery.
struct TabsIcon: View {
  private static let unit: CGFloat = 23 / 24

  var body: some View {
    let u = Self.unit
    ZStack(alignment: .topLeading) {
      Behind()
        .stroke(style: StrokeStyle(lineWidth: 1.8 * u, lineJoin: .round))
      RoundedRectangle(cornerRadius: 3.5 * u)
        .stroke(lineWidth: 1.8 * u)
        .frame(width: 13.5 * u, height: 13.5 * u)
        .offset(x: 3.5 * u, y: 7 * u)
    }
    .frame(width: 23, height: 23, alignment: .topLeading)
  }

  /// "M8 3.5h9a3.5 3.5 0 0 1 3.5 3.5v9", scaled.
  private struct Behind: Shape {
    func path(in rect: CGRect) -> Path {
      let u = rect.width / 24
      var path = Path()
      path.move(to: CGPoint(x: 8 * u, y: 3.5 * u))
      path.addLine(to: CGPoint(x: 17 * u, y: 3.5 * u))
      path.addArc(center: CGPoint(x: 17 * u, y: 7 * u), radius: 3.5 * u,
                  startAngle: .degrees(-90), endAngle: .degrees(0), clockwise: false)
      path.addLine(to: CGPoint(x: 20.5 * u, y: 16 * u))
      return path
    }
  }
}
