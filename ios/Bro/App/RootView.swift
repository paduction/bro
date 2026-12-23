import BroKit
import SwiftUI

/// The screens (the page, the Tabs view, the settings), the search field
/// and the overlays above them.
struct RootView: View {
  @Environment(Browser.self) private var browser

  var body: some View {
    ZStack {
      BrowseView()
        // The search field's keyboard is not the page's: the bar stays put.
        .ignoresSafeArea(browser.search == nil ? [] : .keyboard)
      if browser.shownScreen == .tabs {
        TabsView()
          .ignoresSafeArea(browser.search == nil ? [] : .keyboard)
          .transition(.opacity.combined(with: .scale(scale: 1.04)))
      }
      if browser.shownScreen == .settings {
        SettingsView()
          .transition(.move(edge: .trailing))
      }
      // Not under the tour or the tutorials after it: its field would take
      // the keyboard. It opens when they close.
      if let search = browser.search, !browser.showOnboarding, !showsTutorial {
        CommandBar(search: search,
                   text: search.newTab ? ""
                     : AddressInput.editableText(browser.current?.url))
          .opening(from: search.drop, accent: Theme.accent(browser.space))
          .id(search)
      }
      if let playing = browser.miniPlayer, browser.search == nil {
        VStack {
          Spacer()
          HStack {
            Spacer()
            MiniPlayer(tab: playing)
          }
        }
        .padding(.trailing, 14)
        .padding(.bottom, 108 - 34)
        .transition(.scale(scale: 0.8, anchor: .bottomTrailing).combined(with: .opacity))
      }
      OverlayHost()
      if browser.showOnboarding {
        Onboarding { tutorials in
          withAnimation(.easeOut(duration: 0.3)) {
            browser.showOnboarding = false
            if tutorials { browser.overlay = .tutorial(Tutorial.allCases[0]) }
          }
        }
        .transition(.opacity)
        .zIndex(2)
      }
      if let toast = browser.toast {
        ToastView(text: toast)
          .transition(.move(edge: toastIsLow ? .bottom : .top).combined(with: .opacity))
          .padding(.top, 8)
          .padding(.bottom, toastBottom)
          .frame(maxHeight: .infinity, alignment: toastIsLow ? .bottom : .top)
          .allowsHitTesting(false)
      }
    }
    .task(id: newsFits) {
      guard newsFits else { return }
      // The page first, then the news over it.
      try? await Task.sleep(for: .seconds(0.9))
      guard !Task.isCancelled else { return }
      browser.newsIsDue = false
      withAnimation(.snappy) { browser.overlay = .news }
    }
    .animation(.timingCurve(0.2, 0, 0, 1, duration: 0.25), value: browser.shownScreen)
    .animation(.easeOut(duration: 0.18), value: browser.search)
    .animation(.snappy, value: browser.toast)
    .animation(.snappy, value: browser.miniPlayer?.id)
    .preferredColorScheme(browser.showOnboarding ? .dark : browser.appearance.scheme)
  }

  /// In the Tabs view, the Space's name and its dots are at the top: the
  /// message goes over the bottom bar instead.
  private var toastIsLow: Bool {
    browser.shownScreen == .tabs && browser.search == nil && browser.overlay == nil
  }

  /// Over the Tabs view's bar, and the mini player if there is one.
  private var toastBottom: CGFloat {
    browser.miniPlayer == nil ? 70 : 74 + 120 + 12
  }

  private var showsTutorial: Bool {
    if case .tutorial = browser.overlay { true } else { false }
  }

  /// After an update, once a page is there with nothing over it (its bar
  /// is what the news is about).
  private var newsFits: Bool {
    browser.newsIsDue && !browser.showOnboarding && browser.shownScreen == .browse
      && browser.search == nil && browser.overlay == nil && browser.current != nil
  }
}

/// The page in full, the bar floating over its bottom. Dragging the bar's
/// pill sideways slides the page away and the neighbor tab in.
struct BrowseView: View {
  @Environment(Browser.self) private var browser
  @State private var swipeDX: CGFloat = 0
  @State private var neighbor: Browser.Page?
  @State private var width: CGFloat = 402
  @State private var willChange = false
  /// The page just slid in, kept over the real one while it draws itself
  /// (a tenth of a second, white otherwise).
  @State private var arrived: Browser.Page?
  @State private var arrival: Task<Void, Never>?
  /// The bar pulled up, for a new tab.
  @State private var puller = BarPull()
  /// The page pulled down, to reload it.
  @State private var refresher = PageRefresher()
  /// Scrolled down the page: the bar has slipped away.
  @State private var barHidden = false
  @Environment(\.accessibilityReduceMotion) private var reduceMotion

  /// The bar's distance to the screen's bottom (the prototype's 30 pt).
  static let barBottom: CGFloat = 30

  var body: some View {
    GeometryReader { geometry in
      let safeBottom = geometry.safeAreaInsets.bottom
      let pull = puller.pull
      ZStack(alignment: .bottom) {
        if let tab = browser.current {
          // Behind the page when it steps back.
          Theme.group.ignoresSafeArea()
          ZStack {
            Color(uiColor: tab.topColor ?? .systemBackground)
              .ignoresSafeArea()
            WebViewHost(tab: tab,
                        bottomInset: Self.barBottom + BottomBar.height + 10,
                        onPull: refresher.move,
                        onPullEnd: { refresher.end($0, tab: tab) },
                        onBarHidden: { hidden in
                          withAnimation(.spring(duration: 0.35, bounce: 0.1)) {
                            barHidden = hidden
                          }
                        })
              .offset(x: swipeDX)
            if let arrived {
              NeighborPage(page: arrived)
                .frame(width: width)
                .allowsHitTesting(false)
                .accessibilityHidden(true)
                .transition(.opacity)
            }
            if let neighbor, swipeDX != 0 {
              NeighborPage(page: neighbor)
                .frame(width: width)
                .offset(x: swipeDX + (swipeDX < 0 ? width : -width))
                .shadow(color: .black.opacity(0.16), radius: 16, x: swipeDX < 0 ? -14 : 14)
            }
          }
          .ignoresSafeArea(.container, edges: .bottom)
          .overlay {
            // There before the first pull, unseen: made as it starts, it
            // would hold it back.
            if !reduceMotion {
              PageCorners(top: geometry.safeAreaInsets.top, bottom: 0)
                .fill(Theme.group, style: FillStyle(eoFill: true))
                .ignoresSafeArea(.container, edges: .bottom)
                .opacity(pull.isOn ? 1 : 0)
                .allowsHitTesting(false)
            }
          }
          .scaleEffect(reduceMotion ? 1 : 1 - 0.09 * pull.progress)
          .offset(y: reduceMotion ? 0 : -pull.lift * 0.45)
          PullGlow(pull: pull, space: browser.space)
          if !reduceMotion {
            RefreshGlow(progress: refresher.refreshing ? 0.7 : refresher.pull.progress,
                        space: browser.space)
          }
          if refresher.pull.isOn || refresher.refreshing {
            RefreshDrop(pull: refresher.pull, refreshing: refresher.refreshing,
                        accent: tab.record.isPrivate ? BottomBar.privateAccent
                          : Theme.accent(browser.space))
              // In the band the page leaves as it comes down.
              .position(x: geometry.size.width / 2,
                        y: max(Pull.dropSize / 2 + 6, refresher.pull.dy / 2))
              .transition(.scale(scale: 0.3).combined(with: .opacity))
          }
          BottomBar(tab: tab, onSwipe: swipe, onSwipeEnd: endSwipe,
                    onPull: puller.move,
                    onPullEnd: { endPull($0, in: geometry) },
                    onDragLost: dragLost, pull: pull,
                    swipeDX: swipeDX, swipeWidth: width, neighborHost: neighborHost)
            // A tick when letting go would change tab.
            .sensoryFeedback(.selection, trigger: willChange) { _, now in now }
            .padding(.bottom, max(0, Self.barBottom - safeBottom))
            .environment(\.colorScheme,
                         tab.record.isPrivate ? .dark : colorScheme)
            // Down the page, out of the way: scrolling back up brings it.
            .offset(y: barHidden ? BottomBar.height + Self.barBottom + 20 : 0)
            .opacity(barHidden ? 0 : 1)
            .allowsHitTesting(!barHidden)
            .accessibilityHidden(barHidden)
        } else {
          Theme.web.ignoresSafeArea()
        }
      }
      .onAppear {
        width = geometry.size.width
        Sounds.load()
      }
      .onChange(of: browser.current?.id) {
        refresher.reset()
        barHidden = false
      }
      .onChange(of: geometry.size.width) { _, w in width = w }
    }
  }

  @Environment(\.colorScheme) private var colorScheme

  // MARK: - Pulling up for a new tab

  private func endPull(_ velocity: CGFloat, in geometry: GeometryProxy) {
    let safeBottom = geometry.safeAreaInsets.bottom
    let bar = CGPoint(x: geometry.size.width / 2,
                      y: geometry.size.height - max(0, Self.barBottom - safeBottom)
                        - BottomBar.height / 2)
    if let search = puller.end(velocity: velocity, bar: bar, reduceMotion: reduceMotion) {
      browser.search = search
    }
  }

  private func dragLost() {
    willChange = false
    withAnimation(.timingCurve(0.2, 0, 0, 1, duration: 0.23)) {
      swipeDX = 0
      puller.reset()
    }
  }

  // MARK: - Swiping between tabs

  /// The neighbor's site, for the bar.
  private var neighborHost: String? {
    switch neighbor {
    case .tab(let tab): tab.host
    case .pinned(let entry):
      AddressInput.displayHost(browser.tab(forPinned: entry.id)?.url ?? URL(string: entry.url))
    case nil: nil
    }
  }

  private func swipe(_ dx: CGFloat) {
    if arrived != nil {
      arrival?.cancel()
      arrived = nil
    }
    let next = browser.neighbor(after: dx < 0)
    neighbor = next
    swipeDX = next != nil ? max(-width, min(width, dx))
      : max(-40, min(40, dx * 0.25))
    willChange = next != nil && abs(dx) > Self.changeDistance
  }

  /// Let go past it, the drag changes tab.
  static let changeDistance: CGFloat = 90

  private func endSwipe(_ dx: CGFloat, _ velocity: CGFloat) {
    willChange = false
    let curve = Animation.timingCurve(0.2, 0, 0, 1, duration: 0.23)
    guard let next = neighbor,
      abs(dx) > Self.changeDistance || (abs(velocity) > 600 && velocity.sign == dx.sign)
    else {
      withAnimation(curve) { swipeDX = 0 }
      return
    }
    (dx < 0 ? Sounds.next : .previous).play()
    withAnimation(curve) {
      swipeDX = dx < 0 ? -width : width
    } completion: {
      arrived = next
      browser.show(next)
      swipeDX = 0
      neighbor = nil
      arrival?.cancel()
      arrival = Task {
        try? await Task.sleep(for: .milliseconds(220))
        guard !Task.isCancelled else { return }
        withAnimation(.easeOut(duration: 0.12)) { arrived = nil }
      }
    }
  }
}

/// The tab coming in while the bar is dragged: its last image, or its site
/// and title.
struct NeighborPage: View {
  @Environment(Browser.self) private var browser
  let page: Browser.Page

  var body: some View {
    let (url, title, snapshot): (URL?, String, UIImage?) = {
      switch page {
      case .tab(let tab):
        return (tab.url, tab.title, tab.snapshot)
      case .pinned(let entry):
        let tab = browser.tab(forPinned: entry.id)
        return (tab?.url ?? URL(string: entry.url),
                entry.renamed ? entry.title : (tab?.title ?? entry.title),
                tab?.snapshot)
      }
    }()
    // In an overlay, clipped: the image's own size must not widen the
    // screen (the bar would go past its edges).
    Theme.web
      .overlay(alignment: .top) {
        if let snapshot {
          Image(uiImage: snapshot)
            .resizable()
            .aspectRatio(contentMode: .fill)
        } else {
          VStack(alignment: .leading, spacing: 18) {
            HStack(spacing: 10) {
              Text(AddressInput.displayHost(url).uppercased())
                .font(.system(size: 13, weight: .bold))
                .tracking(0.6)
              Spacer()
              SiteIcon(url: url, size: 22, radius: 5)
            }
            Text(title)
              .font(.system(size: 28, weight: .bold, design: .serif))
              .foregroundStyle(Theme.fg)
            ForEach(0..<6, id: \.self) { i in
              Capsule().fill(Theme.field)
                .frame(width: [300, 340, 260, 320, 280, 200][i], height: 10)
            }
          }
          .foregroundStyle(Theme.fg)
          .padding(.horizontal, 22)
          .padding(.top, 16)
        }
      }
      .clipped()
    .ignoresSafeArea(.container, edges: .bottom)
  }
}
