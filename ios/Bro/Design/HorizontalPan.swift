import SwiftUI
import UIKit

/// A horizontal swipe that leaves vertical scrolling alone: it begins only
/// when the finger moves more sideways than up or down (UIKit's pan, which a
/// SwiftUI drag inside a scroll view would not be).
struct HorizontalPan {
  /// Where the swipe began, in the list; false: not this swipe.
  var shouldBegin: (CGPoint) -> Bool = { _ in true }
  var onChanged: (_ translation: CGFloat) -> Void
  var onEnded: (_ translation: CGFloat, _ velocity: CGFloat) -> Void
}

/// A long press that turns into a drag: the finger lifts an item, moves
/// it, drops it. Each callback gets the finger in the list, then on screen.
struct LongPressDrag {
  var duration: TimeInterval = 0.38
  /// The press lifted something at that point; false: nothing there.
  var onLift: (CGPoint, CGPoint) -> Bool
  var onMove: (CGPoint, CGPoint) -> Void
  var onDrop: (CGPoint, CGPoint) -> Void
  var onCancel: () -> Void
}

/// A scrolling list's swipe and long press, put on its scroll view as soon
/// as the list is on screen. Place it as the background of the scroll
/// view's content: its points are in that content ("in the list"), and on
/// screen less `screenOrigin` (the screen view's origin in the window).
///
/// Not SwiftUI's UIGestureRecognizerRepresentable: after launch, it made its
/// recognizers only at the second touch, so the first swipe or long press
/// in the list was lost, and the scroll could wait for it.
struct ListGestures: UIViewRepresentable {
  var pan: HorizontalPan
  var press: LongPressDrag
  var screenOrigin: CGPoint

  func makeUIView(context: Context) -> Probe {
    let probe = Probe()
    probe.isUserInteractionEnabled = false
    probe.gestures = self
    return probe
  }

  func updateUIView(_ probe: Probe, context: Context) {
    probe.gestures = self
  }

  final class Probe: UIView, UIGestureRecognizerDelegate {
    var gestures: ListGestures?
    private let pan = UIPanGestureRecognizer()
    private let press = UILongPressGestureRecognizer()
    private weak var host: UIScrollView?

    override init(frame: CGRect) {
      super.init(frame: frame)
      pan.maximumNumberOfTouches = 1
      pan.delegate = self
      pan.addTarget(self, action: #selector(panned))
      press.allowableMovement = 8
      press.addTarget(self, action: #selector(pressed))
    }

    required init?(coder: NSCoder) { fatalError("init(coder:) is not used") }

    /// On the enclosing scroll view while on screen.
    override func didMoveToWindow() {
      super.didMoveToWindow()
      host?.removeGestureRecognizer(pan)
      host?.removeGestureRecognizer(press)
      host = nil
      guard window != nil else { return }
      var view = superview
      while let v = view, !(v is UIScrollView) { view = v.superview }
      guard let scroll = view as? UIScrollView else { return }
      press.minimumPressDuration = gestures?.press.duration ?? 0.38
      scroll.addGestureRecognizer(pan)
      scroll.addGestureRecognizer(press)
      host = scroll
    }

    /// The finger in the list, then on screen.
    private func points(_ recognizer: UIGestureRecognizer) -> (CGPoint, CGPoint) {
      let inWindow = recognizer.location(in: nil)
      let origin = gestures?.screenOrigin ?? .zero
      return (recognizer.location(in: self),
              CGPoint(x: inWindow.x - origin.x, y: inWindow.y - origin.y))
    }

    @objc private func panned() {
      guard let gestures else { return }
      let dx = pan.translation(in: nil).x
      switch pan.state {
      case .began, .changed:
        gestures.pan.onChanged(dx)
      case .ended, .cancelled, .failed:
        gestures.pan.onEnded(dx, pan.velocity(in: nil).x)
      default:
        break
      }
    }

    @objc private func pressed() {
      guard let gestures else { return }
      let (point, screen) = points(press)
      switch press.state {
      case .began:
        if !gestures.press.onLift(point, screen) {
          // Nothing to lift: let the press go.
          press.isEnabled = false
          press.isEnabled = true
        }
      case .changed:
        gestures.press.onMove(point, screen)
      case .ended:
        gestures.press.onDrop(point, screen)
      case .cancelled, .failed:
        gestures.press.onCancel()
      default:
        break
      }
    }

    override func gestureRecognizerShouldBegin(_ recognizer: UIGestureRecognizer)
      -> Bool
    {
      guard recognizer === pan, let gestures else { return true }
      let v = pan.velocity(in: nil)
      guard abs(v.x) > abs(v.y) * 1.2 else { return false }
      // Where the finger landed: where it is, less how far it went.
      let now = pan.location(in: self)
      let moved = pan.translation(in: nil)
      return gestures.pan.shouldBegin(CGPoint(x: now.x - moved.x, y: now.y - moved.y))
    }

    /// The scroll waits: this swipe gives up at once on a vertical move,
    /// and the scroll goes on.
    func gestureRecognizer(
      _ recognizer: UIGestureRecognizer,
      shouldBeRequiredToFailBy other: UIGestureRecognizer
    ) -> Bool {
      recognizer === pan && other === host?.panGestureRecognizer
    }
  }
}
