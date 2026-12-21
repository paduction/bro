import BroKit
import SwiftUI

/// The Tabs view: the Space's name and dots, the favorites, then one page
/// per Space (swipe sideways to change). Rows swipe (right: favorite;
/// left: Space, close), and lift on a long press to be dropped elsewhere.
struct TabsView: View {
  @Environment(Browser.self) private var browser
  @State private var width: CGFloat = 402
  @State private var pageDX: CGFloat = 0
  @State private var pageHeights: [String: CGFloat] = [:]
  /// The list's visible height: its content is at least as tall, so a
  /// swipe anywhere changes Space, even when the Space is empty.
  @State private var listHeight: CGFloat = 0
  /// The pan's target, decided where it began.
  @State private var panMode: PanMode?
  @State private var swiped: (id: String, offset: CGFloat)?
  @State private var swipeBase: CGFloat = 0
  @State private var drag: Drag?
  @State private var frames = RowFrameStore()
  /// The list's scroll: it follows a lifted row held near an edge.
  @State private var scroll = ScrollPosition()
  /// The scroll's offset and its bounds (ScrollPosition's terms).
  @State private var scrollY: CGFloat = 0
  @State private var scrollRange: ClosedRange<CGFloat> = 0...0
  @State private var autoScroll: Task<Void, Never>?
  /// The screen's origin in the window, for the list's gestures.
  @State private var tabsOrigin: CGPoint = .zero
  /// A swipe is going on or just ended: the row under it must not take it
  /// for a tap.
  @State private var swiping = false
  /// The bar pulled up, for a new tab.
  @State private var puller = BarPull()
  @Environment(\.accessibilityReduceMotion) private var reduceMotion

  /// Let go past it, a page's swipe changes Space.
  static let changeDistance: CGFloat = 70

  enum PanMode: Equatable {
    case page
    case row(String)
  }

  struct Drag {
    var item: Browser.Item
    var rowID: String
    /// The finger, on screen ("tabs").
    var point: CGPoint
    var over: String?
    /// The finger in the list at its last move, and the scroll then: the
    /// list may scroll under a finger that holds still.
    var inList: CGPoint = .zero
    var scrollAtMove: CGFloat = 0
    /// The finger moved since the lift: the list may scroll under it (not
    /// for a row lifted where it lies, low on the screen).
    var moved = false
    var start: CGPoint = .zero
  }

  var body: some View {
    // The width the window gives, not the list's own: the pages are that
    // wide, so measuring the list would keep an old width (the iPhone Duo
    // changes it, closed or open).
    GeometryReader { geometry in
      ZStack(alignment: .bottom) {
        ground
        list
          .overlay(alignment: .top) { statusBand(geometry.safeAreaInsets.top) }
          .modifier(PullBack(puller: puller))
        TabsGlow(puller: puller, space: browser.space)
        bottomLayer(geometry.size)
        ghostLayer
      }
      .frame(width: geometry.size.width, height: geometry.size.height)
      .onGeometryChange(for: CGPoint.self) { $0.frame(in: .global).origin } action: {
        tabsOrigin = $0
      }
      .onChange(of: geometry.size.width, initial: true) { _, w in width = w }
    }
    .coordinateSpace(.named("tabs"))
    .environment(\.rowFrames, frames)
    .environment(\.rowTapInterceptor, interceptor)
    .sensoryFeedback(.impact(weight: .medium), trigger: drag?.rowID)
  }

  private var interceptor: (@MainActor () -> Void)? {
    if swiping { return {} }
    guard swiped != nil else { return nil }
    return {
      withAnimation(.timingCurve(0.2, 0, 0, 1, duration: 0.24)) { swiped = nil }
    }
  }

  private var ground: some View {
    Theme.tabsGround(browser.space)
      .ignoresSafeArea()
      .animation(.easeOut(duration: 0.18), value: browser.space.hue)
  }

  /// The list scrolls under the status bar's band, not through it (`top`:
  /// the band's height, above the view).
  private func statusBand(_ top: CGFloat) -> some View {
    Theme.tabsGround(browser.space)
      .frame(height: top)
      .offset(y: -top)
      .allowsHitTesting(false)
  }

  private var list: some View {
    ScrollView {
      VStack(spacing: 18) {
        header(browser.space)
        FavoritesGrid(dropHighlight: favoriteDropHighlight,
                      showsAddTarget: draggingTab)
          .rowFrame(draggingTab ? "fav" : "")
        pager
      }
      .padding(.top, 8)
      .padding(.bottom, 120)
      .frame(maxWidth: .infinity, minHeight: listHeight, alignment: .top)
      .contentShape(.rect)
      .background(ListGestures(pan: pan, press: longPress, screenOrigin: tabsOrigin))
      // The rows' space: it scrolls with them, so they do not move in it.
      .coordinateSpace(.named("list"))
    }
    .onGeometryChange(for: CGFloat.self) { $0.size.height } action: { listHeight = $0 }
    .scrollPosition($scroll)
    .onScrollGeometryChange(for: [CGFloat].self) { geo in
      [geo.contentOffset.y, -geo.contentInsets.top,
       geo.contentSize.height + geo.contentInsets.bottom - geo.containerSize.height]
    } action: { _, values in
      scrollY = values[0]
      scrollRange = values[1]...max(values[1], values[2])
    }
    .scrollIndicators(.hidden)
    .scrollDisabled(drag != nil)
  }

  @ViewBuilder private func bottomLayer(_ size: CGSize) -> some View {
    if let drag {
      // Not touched: the finger only points at it while dragging, and as it
      // slides away after a drop it would take the next touch.
      DropTargets(item: drag.item, over: drag.over)
        .allowsHitTesting(false)
        .transition(.move(edge: .bottom).combined(with: .opacity))
    } else {
      TabsBar(puller: puller, pageDX: pageDX, width: width,
              onSwipe: swipePages, onSwipeEnd: endPages,
              onPullEnd: { velocity in
                let bar = CGPoint(x: size.width / 2,
                                  y: size.height - TabsBar.bottom - TabsBar.height / 2)
                if let search = puller.end(velocity: velocity, bar: bar,
                                           reduceMotion: reduceMotion) {
                  browser.search = search
                }
              },
              onDragLost: {
                withAnimation(.timingCurve(0.2, 0, 0, 1, duration: 0.23)) {
                  pageDX = 0
                  puller.reset()
                }
              })
    }
  }

  @ViewBuilder private var ghostLayer: some View {
    if let drag {
      Ghost(item: drag.item)
        .position(x: min(max(drag.point.x + 65, 123), width - 123),
                  y: drag.point.y - 45)
        .allowsHitTesting(false)
    }
  }

  // MARK: - Header, pages, bottom bar

  private func header(_ space: Space) -> some View {
    HStack(spacing: 12) {
      Text(space.name)
        .font(.system(size: 30, weight: .bold))
        .tracking(-0.6)
        .lineLimit(1)
        .minimumScaleFactor(0.7)
        .frame(maxWidth: .infinity, alignment: .leading)
        .contentTransition(.opacity)
      HStack(spacing: 5) {
        ForEach(browser.spaces) { s in
          let on = s.id == space.id
          Capsule()
            .fill(on ? Theme.accent(s) : Theme.fg3)
            .frame(width: on ? 18 : 6, height: 6)
            .padding(.vertical, 10)
            .contentShape(.rect)
            .onTapGesture { goToSpace(s.id) }
        }
      }
      HStack(spacing: 10) {
        openTabsButton(space)
        Button {
          browser.overlay = .appMenu
        } label: {
          Image(systemName: "ellipsis")
            .font(.system(size: 16, weight: .bold))
            .foregroundStyle(Theme.fg)
            .frame(width: 36, height: 36)
            .background(Theme.field, in: .circle)
        }
        .accessibilityLabel(Text("Menu"))
      }
      .padding(.leading, 6)
    }
    .padding(.horizontal, 22)
    .padding(.top, 2)
  }

  /// The Space's open tabs only, or all: the Mac's eye, crossed out on the
  /// Space's color while only the open ones show.
  private func openTabsButton(_ space: Space) -> some View {
    let openOnly = browser.openOnly.contains(space.id)
    return Button {
      withAnimation(.easeOut(duration: 0.15)) {
        swiped = nil
        if openOnly {
          browser.openOnly.remove(space.id)
        } else {
          browser.openOnly.insert(space.id)
        }
      }
    } label: {
      Image(systemName: openOnly ? "eye.slash" : "eye")
        .font(.system(size: 15, weight: .semibold))
        .contentTransition(.symbolEffect(.replace))
        .foregroundStyle(openOnly ? Theme.accentText(space) : Theme.fg)
        .frame(width: 36, height: 36)
        .background(openOnly ? Theme.accent(space).opacity(0.18) : Theme.field,
                    in: .circle)
    }
    .accessibilityLabel(openOnly ? Text("Afficher tous les onglets")
                          : Text("Afficher seulement les onglets ouverts"))
  }

  private var pager: some View {
    let index = browser.spaceIndex
    let height = pageHeights[browser.space.id] ?? 0
    return HStack(alignment: .top, spacing: 0) {
      ForEach(browser.spaces) { space in
        SpacePage(space: space,
                  swiped: swiped,
                  dragged: drag?.rowID,
                  dropTarget: drag?.over,
                  onSwipeAction: { row, action in perform(action, on: row, in: space) })
          .frame(width: width)
          .fixedSize(horizontal: false, vertical: true)
          .onGeometryChange(for: CGFloat.self) { $0.size.height } action: {
            pageHeights[space.id] = $0
          }
      }
    }
    .offset(x: -CGFloat(index) * width + pageDX)
    .frame(width: width, height: max(height, 1), alignment: .topLeading)
    .clipped()
  }

  // MARK: - Spaces

  private func goToSpace(_ id: String) {
    withAnimation(.timingCurve(0.2, 0, 0, 1, duration: 0.3)) {
      swiped = nil
      pageDX = 0
      browser.switchSpace(to: id)
    }
  }

  /// A sideways swipe, on the list or on the bar: the pages follow.
  private func swipePages(_ dx: CGFloat) {
    let i = browser.spaceIndex
    let has = dx < 0 ? i < browser.spaces.count - 1 : i > 0
    pageDX = has ? dx : dx * 0.25
  }

  private func endPages(_ dx: CGFloat, _ velocity: CGFloat) {
    let i = browser.spaceIndex
    var next = i
    if dx < -Self.changeDistance || velocity < -600, i < browser.spaces.count - 1 { next += 1 }
    if dx > Self.changeDistance || velocity > 600, i > 0 { next -= 1 }
    goToSpace(browser.spaces[next].id)
  }

  // MARK: - Swipes

  /// UIKit's pan, not a SwiftUI drag: a drag on the list held its scroll
  /// back (with many tabs, a swipe up often did not scroll).
  private var pan: HorizontalPan {
    HorizontalPan(
      shouldBegin: { point in
        guard drag == nil else { return false }
        // On a row, away from the screen's edges: the row's swipe; else the
        // page's (as in the prototype).
        if point.x > 22, point.x < width - 22,
          let id = rowID(at: point, kinds: ["p:", "t:", "f:"])
        {
          panMode = .row(id)
          swipeBase = swiped?.id == id ? swiped!.offset : 0
          if swiped?.id != id { swiped = nil }
        } else {
          panMode = .page
        }
        return true
      },
      onChanged: { dx in
        swiping = true
        switch panMode {
        case .page:
          swipePages(dx)
        case .row(let id):
          var x = swipeBase + dx
          if id.hasPrefix("f:") { x = min(0, x) }
          if x > 130 { x = 130 + (x - 130) * 0.3 }
          if x < -156 { x = -156 + (x + 156) * 0.3 }
          swiped = (id, x)
        case nil:
          break
        }
      },
      onEnded: { dx, velocity in
        switch panMode {
        case .page:
          endPages(dx, velocity)
        case .row(let id):
          let x = swiped?.offset ?? 0
          withAnimation(.timingCurve(0.2, 0, 0, 1, duration: 0.24)) {
            if x > 100, !id.hasPrefix("f:") {
              swiped = nil
              if let item = item(for: id) { browser.addFavorite(item) }
            } else if x < -70 {
              swiped = (id, -156)
            } else {
              swiped = nil
            }
          }
        case nil:
          break
        }
        panMode = nil
        Task {
          try? await Task.sleep(for: .milliseconds(350))
          swiping = false
        }
      })
  }

  private func perform(_ action: SpacePage.SwipeAction, on row: Row,
                       in space: Space) {
    withAnimation(.timingCurve(0.2, 0, 0, 1, duration: 0.24)) { swiped = nil }
    switch (action, row) {
    case (.favorite, _):
      if let item = row.item { browser.addFavorite(item) }
    case (.space, _):
      if let item = row.item { browser.overlay = .menu(item) }
    case (.close, _):
      if let item = row.item { browser.closeItem(item) }
    case (.rename, .folder(let entry, _, _)):
      browser.overlay = .folderEditor(space: space.id, folder: entry.id)
    case (.delete, .folder(let entry, _, _)):
      browser.overlay = .deleteFolder(entry.id)
    default:
      break
    }
  }

  // MARK: - Long press, drag and drop

  private var draggingTab: Bool {
    if let drag, case .favorite = drag.item { return false }
    return drag != nil
  }

  private var favoriteDropHighlight: String? {
    guard let over = drag?.over else { return nil }
    if over == "fav" { return "" }
    return over.hasPrefix("fav:") ? String(over.dropFirst(4)) : nil
  }

  private var longPress: LongPressDrag {
    LongPressDrag(
      onLift: { inList, point in
        if let id = rowID(at: inList, kinds: ["p:", "t:"]), let item = item(for: id) {
          swiped = nil
          lift(Drag(item: item, rowID: id, point: point), at: inList)
          return true
        }
        if let id = rowID(at: inList, kinds: ["fav:"]) {
          let item = Browser.Item.favorite(String(id.dropFirst(4)))
          lift(Drag(item: item, rowID: id, point: point), at: inList)
          return true
        }
        return false
      },
      onMove: { inList, point in
        drag?.point = point
        if let start = drag?.start, hypot(point.x - start.x, point.y - start.y) > 12 {
          drag?.moved = true
        }
        drag?.inList = inList
        drag?.scrollAtMove = scrollY
        drag?.over = dropTarget(at: inList, screen: point)
      },
      onDrop: { inList, point in
        guard let current = drag else { return }
        let target = dropTarget(at: inList, screen: point)
        let moved = hypot(point.x - current.point.x, point.y - current.point.y) > 0
          || target != nil
        land()
        if let target {
          browser.drop(current.item, on: target)
        } else if !moved || current.over == nil, case .favorite = current.item,
          abs(point.y - current.point.y) < 8
        {
          // A press without a drag: the favorite's menu.
          browser.overlay = .menu(current.item)
        }
      },
      onCancel: { land() })
  }

  private func lift(_ new: Drag, at inList: CGPoint) {
    var new = new
    new.inList = inList
    new.scrollAtMove = scrollY
    new.start = new.point
    withAnimation(.snappy) { drag = new }
    autoScroll?.cancel()
    autoScroll = Task { @MainActor in
      while !Task.isCancelled, drag != nil {
        try? await Task.sleep(for: .milliseconds(16))
        stepAutoScroll()
      }
    }
  }

  private func land() {
    autoScroll?.cancel()
    autoScroll = nil
    withAnimation(.snappy) { drag = nil }
  }

  /// A lifted row held near the list's top, or just above the drop
  /// targets: the list scrolls, faster nearer the edge.
  private func stepAutoScroll() {
    guard let current = drag, current.moved else { return }
    let top: CGFloat = 90
    let targets = frames.frames.filter { $0.key.hasPrefix("drop:") }
      .map(\.value.minY).min().map { $0 - 50 } ?? listHeight
    let bottom = targets - 80
    var dy: CGFloat = 0
    if current.point.y < top {
      dy = -min(16, (top - current.point.y) / 5 + 2)
    } else if current.point.y > bottom, current.point.y < targets {
      dy = min(16, (current.point.y - bottom) / 5 + 2)
    }
    guard dy != 0 else { return }
    let y = min(max(scrollY + dy, scrollRange.lowerBound), scrollRange.upperBound)
    guard abs(y - scrollY) > 0.5 else { return }
    scroll.scrollTo(y: y)
    scrollY = y
    var inList = current.inList
    inList.y += y - current.scrollAtMove
    drag?.over = dropTarget(at: inList, screen: current.point)
  }

  /// The row (of `kinds`) under `point`.
  private func rowID(at point: CGPoint, kinds: [String]) -> String? {
    frames.frames.first { id, frame in
      kinds.contains { id.hasPrefix($0) } && frame.contains(point)
    }?.key
  }

  private func item(for rowID: String) -> Browser.Item? {
    let id = String(rowID.dropFirst(2))
    if rowID.hasPrefix("p:") { return .pinned(id) }
    if rowID.hasPrefix("t:") { return .tab(id) }
    if rowID.hasPrefix("f:") { return .folder(id) }
    return nil
  }

  /// What a dragged item is over: a target of the bar (`screen`, on
  /// screen), a favorite, the grid, Épinglés, a folder, the day's tabs
  /// (`point`, in the list).
  private func dropTarget(at point: CGPoint, screen: CGPoint) -> String? {
    let f = frames.frames
    if let chip = f.first(where: { $0.key.hasPrefix("drop:") && $0.value.contains(screen) }) {
      return String(chip.key.dropFirst(5))
    }
    guard let drag else { return nil }
    if draggingTab {
      if let tile = f.first(where: { $0.key.hasPrefix("fav:") && $0.value.contains(point) }) {
        return tile.key
      }
      if f["fav"]?.contains(point) == true { return "fav" }
    }
    if let folder = f.first(where: {
      ($0.key.hasPrefix("f:") || $0.key.hasPrefix("h:")) && $0.value.contains(point)
    }) {
      return "f:" + folder.key.dropFirst(2)
    }
    if let pin = f.first(where: { $0.key.hasPrefix("pin:") && $0.value.contains(point) }) {
      return pin.key
    }
    // A tab of the day over another: before or after it (not where it is).
    if drag.rowID.hasPrefix("t:"),
      let row = f.first(where: { $0.key.hasPrefix("t:") && $0.value.contains(point) })
    {
      guard row.key != drag.rowID else { return nil }
      let before = point.y < row.value.midY
      let ids = browser.todayTabs(in: browser.activeSpaceID).map { "t:" + $0.id }
      if let i = ids.firstIndex(of: row.key), let d = ids.firstIndex(of: drag.rowID),
        before ? i == d + 1 : i == d - 1
      {
        return nil
      }
      return (before ? "before:" : "after:") + row.key
    }
    // A tab of the day is there already.
    if !drag.rowID.hasPrefix("t:"),
      let today = f.first(where: { $0.key.hasPrefix("today:") && $0.value.contains(point) })
    {
      return today.key
    }
    return nil
  }
}

/// Tapping a row while another shows its actions only closes them.
struct RowTapInterceptor: EnvironmentKey {
  static let defaultValue: (@MainActor () -> Void)? = nil
}

extension EnvironmentValues {
  var rowTapInterceptor: (@MainActor () -> Void)? {
    get { self[RowTapInterceptor.self] }
    set { self[RowTapInterceptor.self] = newValue }
  }
}

/// The lifted row, under the finger.
struct Ghost: View {
  @Environment(Browser.self) private var browser
  let item: Browser.Item

  var body: some View {
    let (url, title) = browser.describe(item)
    HStack(spacing: 10) {
      SiteIcon(url: url, size: 20, radius: 5)
      Text(title).font(.system(size: 15, weight: .medium)).lineLimit(1)
      Spacer(minLength: 0)
    }
    .padding(.horizontal, 14)
    .frame(width: 230, height: 50)
    .background(Theme.cell, in: .rect(cornerRadius: 16))
    .shadow(color: .black.opacity(0.28), radius: 20, y: 14)
    .rotationEffect(.degrees(-2))
  }
}

/// While a row is lifted: where it can go.
struct DropTargets: View {
  @Environment(Browser.self) private var browser
  let item: Browser.Item
  let over: String?

  var body: some View {
    VStack(alignment: .leading, spacing: 10) {
      Text("Déposer sur")
        .font(.system(size: 13, weight: .semibold))
        .foregroundStyle(Theme.fg2)
        .padding(.horizontal, 6)
      FlowLayout(spacing: 8) {
        ForEach(browser.dropTargets(for: item), id: \.key) { target in
          let on = over == target.key
          HStack(spacing: 8) {
            target.icon
              .foregroundStyle(on ? .white : target.color)
            Text(target.label)
              .font(.system(size: 15, weight: .medium))
              .foregroundStyle(on ? .white : Theme.fg)
          }
          .padding(.horizontal, 15)
          .frame(height: 44)
          .background(on ? target.color : Theme.cell, in: .capsule)
          .overlay(Capsule().strokeBorder(Theme.hair, lineWidth: 1))
          .scaleEffect(on ? 1.06 : 1)
          .animation(.timingCurve(0.2, 0, 0, 1, duration: 0.15), value: on)
          .rowFrame("drop:" + target.key, in: "tabs")
        }
      }
    }
    .padding(14)
    .frame(maxWidth: .infinity, alignment: .leading)
    .glassEffect(.regular, in: .rect(cornerRadius: 30))
    .padding(.horizontal, 12)
    .padding(.bottom, 4)
  }
}

/// Items on lines, wrapping.
struct FlowLayout: Layout {
  var spacing: CGFloat

  func sizeThatFits(proposal: ProposedViewSize, subviews: Subviews,
                    cache: inout ()) -> CGSize {
    let width = proposal.width ?? 360
    let rows = arrange(subviews, width: width)
    let height = rows.last.map { $0.y + $0.height } ?? 0
    return CGSize(width: width, height: height)
  }

  func placeSubviews(in bounds: CGRect, proposal: ProposedViewSize,
                     subviews: Subviews, cache: inout ()) {
    for row in arrange(subviews, width: bounds.width) {
      for (index, x) in row.items {
        subviews[index].place(at: CGPoint(x: bounds.minX + x, y: bounds.minY + row.y),
                              proposal: .unspecified)
      }
    }
  }

  private func arrange(_ subviews: Subviews, width: CGFloat)
    -> [(y: CGFloat, height: CGFloat, items: [(Int, CGFloat)])]
  {
    var rows: [(y: CGFloat, height: CGFloat, items: [(Int, CGFloat)])] = []
    var x: CGFloat = 0, y: CGFloat = 0, height: CGFloat = 0
    var items: [(Int, CGFloat)] = []
    for (index, subview) in subviews.enumerated() {
      let size = subview.sizeThatFits(.unspecified)
      if x > 0, x + size.width > width {
        rows.append((y, height, items))
        y += height + spacing
        x = 0
        height = 0
        items = []
      }
      items.append((index, x))
      x += size.width + spacing
      height = max(height, size.height)
    }
    if !items.isEmpty { rows.append((y, height, items)) }
    return rows
  }
}


