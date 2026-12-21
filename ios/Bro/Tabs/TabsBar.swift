import BroKit
import SwiftUI

/// The Tabs view's bar: "+", the search of the shown Space, back to the
/// page. The search drags like the bar under a page: sideways the Spaces
/// change (its name follows), up it opens a new tab.
struct TabsBar: View {
  @Environment(Browser.self) private var browser
  let puller: BarPull
  /// The Spaces' pages while dragged, and their width.
  let pageDX: CGFloat
  let width: CGFloat
  let onSwipe: (CGFloat) -> Void
  let onSwipeEnd: (CGFloat, CGFloat) -> Void
  let onPullEnd: (CGFloat) -> Void
  let onDragLost: () -> Void
  /// The finger is on the bar, not on the list.
  @State private var lifted = false

  static let height: CGFloat = 50
  static let bottom: CGFloat = 8

  var body: some View {
    let space = browser.space
    let pull = puller.pull
    HStack(spacing: 8) {
      Button {
        browser.search = Browser.Search(newTab: true)
      } label: {
        Image(systemName: "plus")
          .font(.system(size: 20, weight: .medium))
          .foregroundStyle(Theme.fg)
          .frame(width: Self.height, height: Self.height)
      }
      .glassEffect(.regular.interactive(), in: .circle)
      .simultaneousGesture(LongPressGesture(minimumDuration: 0.45).onEnded { _ in
        browser.overlay = .plusMenu
      })
      .accessibilityLabel(Text("Nouvel onglet"))

      // The drop's glass and the search's hold together while close.
      GlassEffectContainer(spacing: 30) {
        ZStack {
          // Gone at rest: through the untinted glass, it showed.
          PullDrop(pull: pull, accent: Theme.accent(space))
            .scaleEffect(pull.isOn ? 1 : 0.01)
            .offset(y: -pull.dropRise)
          searchPill(space, pull: pull)
        }
      }
      .offset(y: -pull.lift)

      Button {
        browser.done()
      } label: {
        Image(systemName: "checkmark")
          .font(.system(size: 19, weight: .bold))
          .foregroundStyle(.white)
          .frame(width: Self.height, height: Self.height)
          .background(Theme.accent(space), in: .circle)
          .shadow(color: .black.opacity(0.18), radius: 12, y: 8)
      }
      .accessibilityLabel(Text("Revenir à la page"))
    }
    .padding(.horizontal, 14)
    .padding(.bottom, Self.bottom)
    // A tick when letting go would change Space.
    .sensoryFeedback(.selection, trigger: willChange) { _, now in now }
  }

  private var willChange: Bool {
    guard lifted, abs(pageDX) > TabsView.changeDistance else { return false }
    return browser.spaces.indices.contains(browser.spaceIndex + (pageDX < 0 ? 1 : -1))
  }

  private func searchPill(_ space: Space, pull: Pull) -> some View {
    HStack(spacing: 8) {
      Image(systemName: "magnifyingglass").font(.system(size: 16, weight: .medium))
      names
    }
    .foregroundStyle(Theme.fg2)
    .padding(.horizontal, 16)
    .frame(height: Self.height)
    .overlay(alignment: .top) { PullHandle(accent: Theme.accent(space), pull: pull) }
    .contentShape(.capsule)
    .modifier(BarDrag(
      onTap: { browser.search = Browser.Search(newTab: true) },
      onSwipe: { dx in
        lifted = true
        onSwipe(dx)
      },
      onSwipeEnd: { dx, velocity in
        lifted = false
        onSwipeEnd(dx, velocity)
      },
      onPull: puller.move,
      onPullEnd: onPullEnd,
      onLost: {
        lifted = false
        onDragLost()
      }))
    .accessibilityElement(children: .ignore)
    .accessibilityAddTraits(.isButton)
    .accessibilityLabel(Text("Rechercher dans \(space.name)"))
    .accessibilityAction { browser.search = Browser.Search(newTab: true) }
    // Plain glass: interactive, it can drop a tap (CircleGlassStyle).
    .glassEffect(.regular, in: .capsule)
    // Lifted while dragged.
    .scaleEffect(lifted ? 1.04 : 1)
    .animation(.snappy(duration: 0.2), value: lifted)
  }

  /// Each Space's "Rechercher dans…", side by side: they go with the pages
  /// (half as far), the one leaving fades as the next comes in.
  private var names: some View {
    let position = CGFloat(browser.spaceIndex) - pageDX / max(width, 1)
    let edge = pageDX == 0 ? 0 : 0.1
    return ZStack(alignment: .leading) {
      ForEach(Array(browser.spaces.enumerated()), id: \.element.id) { i, space in
        let away = CGFloat(i) - position
        Text("Rechercher dans \(space.name)")
          .font(.system(size: 16))
          .lineLimit(1)
          .frame(maxWidth: .infinity, alignment: .leading)
          .offset(x: away * width / 2)
          .opacity(max(0, 1 - abs(away) / 0.6))
      }
    }
    .mask {
      LinearGradient(stops: [.init(color: pageDX == 0 ? .black : .clear, location: 0),
                             .init(color: .black, location: edge),
                             .init(color: .black, location: 1 - edge),
                             .init(color: pageDX == 0 ? .black : .clear, location: 1)],
                     startPoint: .leading, endPoint: .trailing)
    }
  }
}

/// The Tabs view's list stepping back while the bar is pulled, as the page
/// does.
struct PullBack: ViewModifier {
  let puller: BarPull
  @Environment(\.accessibilityReduceMotion) private var reduceMotion

  func body(content: Content) -> some View {
    let pull = puller.pull
    content
      .scaleEffect(reduceMotion ? 1 : 1 - 0.09 * pull.progress)
      .offset(y: reduceMotion ? 0 : -pull.lift * 0.45)
  }
}

/// The glow under the Tabs view's bar; its own view, for BarPull.
struct TabsGlow: View {
  let puller: BarPull
  let space: Space

  var body: some View { PullGlow(pull: puller.pull, space: space) }
}
