import BroKit
import SwiftUI

/// Pulling the bar up for a new tab: how far the bar, the drop of glass
/// that comes out of it and the page behind have gone, for a finger `dy`
/// points above where it started.
struct Pull: Equatable {
  var dy: CGFloat = 0

  /// Let go past it, a new tab opens.
  static let openDistance: CGFloat = 90
  static let dropSize: CGFloat = 54
  /// Off the bar, a little bigger.
  static let armedDropSize: CGFloat = 59

  var isOn: Bool { dy > 0 }
  var isArmed: Bool { dy >= Self.openDistance }
  /// 0 at rest, 1 where letting go opens.
  var progress: CGFloat { min(1, dy / Self.openDistance) }
  /// The bar follows the finger, less and less.
  var lift: CGFloat { 120 * (1 - exp(-dy / 120)) }
  /// The drop comes out once the bar has left its place.
  var dropProgress: CGFloat { min(1, max(0, (dy - 14) / (Self.openDistance - 14))) }
  /// From the bar's center to the drop's. Near the bar the glass of both
  /// holds together…
  var dropRise: CGFloat { 64 * dropProgress }
  /// …armed, the drop jumps off.
  var jump: CGFloat { isArmed ? 24 : 0 }

  /// Letting go now opens: far enough, or a quick flick up.
  func opens(velocity: CGFloat) -> Bool {
    isArmed || (dy > 24 && velocity < -700)
  }
}

/// The drop: a "+" in glass, filled with the Space's color once letting go
/// opens, with a ring of light going out as it jumps off the bar.
struct PullDrop: View {
  let pull: Pull
  let accent: Color
  @State private var ring = 1.0

  var body: some View {
    let t = pull.dropProgress
    // Its size, not a scale: iOS scales the glass and what is on it from
    // different points, and the "+" ends up off center.
    let size = pull.isArmed ? Pull.armedDropSize : 18 + (Pull.dropSize - 18) * t
    Plus()
      .stroke(pull.isArmed ? .white : accent,
              style: StrokeStyle(lineWidth: 3 * t, lineCap: .round))
      .frame(width: 17 * t, height: 17 * t)
      // A quarter turn, only as it jumps off: halfway, a "+" reads "×".
      .rotationEffect(.degrees(pull.isArmed ? 90 : 0))
      // Not while the drop is still in the bar, over the site's name.
      .opacity(min(1, max(0, (t - 0.4) * 5)))
      .frame(width: size, height: size)
      .glassEffect(.regular.tint(accent.opacity(pull.isArmed ? 0.95 : 0.16)), in: .circle)
      .background {
        Circle()
          .stroke(accent, lineWidth: 2.5 * (1 - ring))
          .scaleEffect(1 + 1.3 * ring)
          .opacity(1 - ring)
      }
      .overlay(alignment: .top) {
        Text("Nouvel onglet")
          .font(.system(size: 16, weight: .semibold))
          .foregroundStyle(Theme.fg)
          .fixedSize()
          .opacity(max(0, (t - 0.5) * 2))
          .offset(y: -34)
      }
      .onChange(of: pull.isArmed) { _, armed in
        guard armed else { return }
        ring = 0
        withAnimation(.easeOut(duration: 0.7)) { ring = 1 }
      }
      .offset(y: -pull.jump)
      .animation(.spring(duration: 0.38, bounce: 0.45), value: pull.isArmed)
      .allowsHitTesting(false)
      .accessibilityHidden(true)
  }
}

/// A "+", drawn: the symbol, scaled on the glass, sits off center.
struct Plus: Shape {
  func path(in rect: CGRect) -> Path {
    var path = Path()
    path.move(to: CGPoint(x: rect.midX, y: rect.minY))
    path.addLine(to: CGPoint(x: rect.midX, y: rect.maxY))
    path.move(to: CGPoint(x: rect.minX, y: rect.midY))
    path.addLine(to: CGPoint(x: rect.maxX, y: rect.midY))
    return path
  }
}

/// The short line on the bar's top: it can be pulled up. Gone as it is.
struct PullHandle: View {
  let accent: Color
  var pull = Pull()

  var body: some View {
    Capsule()
      .fill(accent.opacity(0.5 * max(0, 1 - pull.progress * 4)))
      .frame(width: 28, height: 3)
      .padding(.top, 4)
      .allowsHitTesting(false)
      .accessibilityHidden(true)
  }
}

/// Over the page while the bar is pulled: the ground's color comes up from
/// the bottom, lit by the Space's color and its neighbor on the wheel.
struct PullGlow: View {
  let pull: Pull
  let space: Space

  var body: some View {
    let base = space.accent
    let near = Color(OKLCH(base.l + 0.1, base.c * 0.9, base.h + 42))
    let far = Color(OKLCH(base.l + 0.04, base.c * 0.9, base.h - 38))
    let t = pull.progress
    GeometryReader { geometry in
      let w = geometry.size.width
      ZStack(alignment: .bottom) {
        // Plain under the drop and its name.
        LinearGradient(stops: [.init(color: Theme.group.opacity(0.25), location: 0),
                               .init(color: Theme.group.opacity(0.45), location: 0.36),
                               .init(color: Theme.group.opacity(0.97), location: 0.62)],
                       startPoint: .top, endPoint: .bottom)
        ZStack {
          blob(near, w * 0.9).offset(x: -w * 0.3 * (0.4 + 0.6 * t))
          blob(far, w * 0.9).offset(x: w * 0.3 * (0.4 + 0.6 * t))
          blob(Color(base), w * 0.8).offset(y: -50 * t)
        }
        .frame(width: w)
        .offset(y: w * (0.62 - 0.17 * t))
        .scaleEffect(pull.isArmed ? 1.14 : 1, anchor: .bottom)
        .animation(.spring(duration: 0.5, bounce: 0.3), value: pull.isArmed)
      }
      .frame(width: w, height: geometry.size.height, alignment: .bottom)
    }
    .opacity(t)
    .ignoresSafeArea()
    .allowsHitTesting(false)
    .accessibilityHidden(true)
  }

  /// A round light, soft by its gradient (no blur to redraw at each move).
  private func blob(_ color: Color, _ size: CGFloat) -> some View {
    RadialGradient(colors: [color.opacity(0.6), color.opacity(0.22), color.opacity(0)],
                   center: .center, startRadius: 0, endRadius: size / 2)
      .frame(width: size, height: size)
  }
}

/// Paints the page's corners round as it steps back, over it: the page
/// itself is not clipped (a mask would slow its scrolling for good).
struct PageCorners: Shape {
  /// The bands above and below the safe area, which the page covers too.
  let top: CGFloat
  let bottom: CGFloat

  func path(in rect: CGRect) -> Path {
    let page = CGRect(x: rect.minX, y: rect.minY - top, width: rect.width,
                      height: rect.height + top + bottom)
    var path = Path(page.insetBy(dx: -1, dy: -1))
    path.addPath(Path(roundedRect: page, cornerRadius: 44, style: .continuous))
    return path
  }
}

/// The search screen opening out of the drop: a circle growing from it,
/// its edge lit in the Space's color. It grows once the screen is built
/// (a tenth of a second the first time, the drop waiting, filled): built
/// while opening, it would skip the start.
struct DropOpening: ViewModifier {
  let center: CGPoint
  let accent: Color
  @State private var progress: CGFloat = 0

  func body(content: Content) -> some View {
    content
      .modifier(DropReveal(progress: progress, center: center, accent: accent))
      .task {
        // Two images: the screen's first one is out.
        try? await Task.sleep(for: .milliseconds(34))
        Sounds.open.play()
        withAnimation(.timingCurve(0.3, 0, 0.1, 1, duration: DropReveal.duration)) {
          progress = 1
        }
      }
  }
}

struct DropReveal: ViewModifier, Animatable {
  static let duration = 0.5
  var progress: CGFloat
  /// The drop's center, in the screen's safe area.
  let center: CGPoint
  let accent: Color

  nonisolated var animatableData: CGFloat {
    get { progress }
    set { progress = newValue }
  }

  func body(content: Content) -> some View {
    let circle = Opening(progress: progress, center: center)
    content
      // The drop's color first, the screen coming through as it grows.
      .overlay {
        if progress < 1 {
          accent
            .opacity(max(0, 1 - progress * 3))
            .ignoresSafeArea()
            .allowsHitTesting(false)
        }
      }
      .clipShape(circle)
      .overlay {
        if progress < 1 {
          // Soft by three lines, not a blur: one that big, redrawn at each
          // image, costs too much.
          ZStack {
            circle.stroke(accent.opacity(0.2), lineWidth: 22)
            circle.stroke(accent.opacity(0.35), lineWidth: 13)
            circle.stroke(accent.opacity(0.7), lineWidth: 5)
          }
          .opacity(1 - progress)
          .allowsHitTesting(false)
        }
      }
  }

  struct Opening: Shape {
    let progress: CGFloat
    let center: CGPoint

    func path(in rect: CGRect) -> Path {
      // Open: everything, past the safe area and under the keyboard.
      guard progress < 1 else { return Path(rect.insetBy(dx: -1000, dy: -1000)) }
      // From the top left: the keyboard, coming up, moves the bottom.
      let c = CGPoint(x: rect.minX + center.x, y: rect.minY + center.y)
      let start = Pull.armedDropSize / 2
      let r = start + (hypot(c.x, c.y + 120) + 40 - start) * max(0, progress)
      return Path(ellipseIn: CGRect(x: c.x - r, y: c.y - r, width: 2 * r, height: 2 * r))
    }
  }
}

extension View {
  /// Opens out of the drop, if it was pulled.
  @ViewBuilder func opening(from drop: CGPoint?, accent: Color) -> some View {
    if let drop {
      modifier(DropOpening(center: drop, accent: accent))
        .transition(.asymmetric(insertion: .identity, removal: .opacity))
    } else {
      transition(.opacity)
    }
  }
}
