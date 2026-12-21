import SwiftUI

/// A bar's touch, the same under a page and in the Tabs view: a tap, or a
/// drag sideways (the neighbor comes in) or up (a new tab). One gesture:
/// with a tap of its own beside it, a short drag let go also tapped. The
/// way the finger went first holds until it lifts.
struct BarDrag: ViewModifier {
  let onTap: () -> Void
  let onSwipe: (CGFloat) -> Void
  let onSwipeEnd: (_ translation: CGFloat, _ velocity: CGFloat) -> Void
  let onPull: (CGFloat) -> Void
  let onPullEnd: (_ velocity: CGFloat) -> Void
  /// The system took the touch: no end comes, all goes back in place.
  let onLost: () -> Void

  private enum Axis { case side, up }
  @State private var axis: Axis?
  @GestureState private var dragging = false

  /// Less than this, it is a tap.
  private static let slop: CGFloat = 6

  func body(content: Content) -> some View {
    content
      .gesture(drag)
      .onChange(of: dragging) { _, now in
        guard !now, axis != nil else { return }
        axis = nil
        onLost()
      }
  }

  private var drag: some Gesture {
    // On the screen: the bar itself moves with the finger.
    DragGesture(minimumDistance: 0, coordinateSpace: .global)
      .updating($dragging) { _, on, _ in on = true }
      .onChanged { value in
        let move = value.translation
        guard axis != nil || hypot(move.width, move.height) >= Self.slop else { return }
        let way = axis ?? (-move.height > abs(move.width) ? .up : .side)
        if axis == nil { axis = way }
        switch way {
        case .side: onSwipe(move.width)
        case .up: onPull(max(0, -move.height - Self.slop))
        }
      }
      .onEnded { value in
        let way = axis
        axis = nil
        if way == nil {
          onTap()
        } else if way == .up {
          onPullEnd(value.velocity.height)
        } else {
          onSwipeEnd(value.translation.width,
                     (value.predictedEndTranslation.width
                       - value.translation.width) * 4)
        }
      }
  }
}

/// A bar being pulled up for a new tab. An object: only what shows the pull
/// redraws as it moves.
@MainActor @Observable
final class BarPull {
  private(set) var pull = Pull()
  /// The drop jumps off: letting go opens a new tab.
  @ObservationIgnored private lazy var tick = UIImpactFeedbackGenerator(style: .medium)

  func move(_ dy: CGFloat) {
    // Woken up as the pull starts: the tick comes on time.
    if !pull.isOn { tick.prepare() }
    let wasArmed = pull.isArmed
    pull.dy = dy
    if pull.isArmed, !wasArmed {
      tick.impactOccurred()
      Sounds.drop.play()
    }
  }

  /// Let go: the new tab's search, opening out of the drop, or nil (too
  /// soon). `bar`: the bar's center at rest, from the safe area's top left.
  func end(velocity: CGFloat, bar: CGPoint, reduceMotion: Bool) -> Browser.Search? {
    guard pull.opens(velocity: velocity) else {
      withAnimation(.spring(duration: 0.42, bounce: 0.28)) { reset() }
      return nil
    }
    let drop = CGPoint(x: bar.x, y: bar.y - pull.lift - pull.dropRise - pull.jump)
    // With the drop, it sounds as the opening starts (DropOpening).
    if reduceMotion { Sounds.open.play() }
    // Back in place, once covered.
    Task {
      try? await Task.sleep(for: .seconds(DropReveal.duration + 0.15))
      reset()
    }
    return Browser.Search(newTab: true, drop: reduceMotion ? nil : drop)
  }

  func reset() { pull.dy = 0 }
}
