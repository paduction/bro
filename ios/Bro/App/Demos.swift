import BroKit
import SwiftUI

// The gestures, played in a loop with the app's own pieces: a finger on a
// page or on the Tabs view. Drawn from the time alone, so a loop always
// plays the same. With less motion asked for, one still moment.

/// Plays `scene` (the time in the loop, the size) over and over.
struct DemoStage<Scene: View>: View {
  /// The loop, in seconds, and the moment that tells the gesture best.
  let length: Double
  let still: Double
  @ViewBuilder let scene: (Double, CGSize) -> Scene
  @Environment(\.accessibilityReduceMotion) private var reduceMotion
  @State private var start = Date.now

  var body: some View {
    GeometryReader { geometry in
      if reduceMotion {
        scene(still, geometry.size)
      } else {
        TimelineView(.animation) { context in
          scene(max(0, context.date.timeIntervalSince(start))
                  .truncatingRemainder(dividingBy: length),
                geometry.size)
        }
      }
    }
    .background(Theme.group)
    .allowsHitTesting(false)
    .accessibilityHidden(true)
  }
}

/// From 0 to 1 between two moments, eased.
private func ramp(_ t: Double, _ from: Double, _ to: Double,
                  _ curve: UnitCurve = .easeInOut) -> CGFloat {
  curve.value(at: min(1, max(0, (t - from) / (to - from))))
}

private func mix(_ a: CGFloat, _ b: CGFloat, _ p: CGFloat) -> CGFloat { a + (b - a) * p }

private func mix(_ a: CGRect, _ b: CGRect, _ p: CGFloat) -> CGRect {
  CGRect(x: mix(a.minX, b.minX, p), y: mix(a.minY, b.minY, p),
         width: mix(a.width, b.width, p), height: mix(a.height, b.height, p))
}

/// Slides let go: fast, then settling (the app's own curve).
private let settle = UnitCurve.bezier(startControlPoint: UnitPoint(x: 0.2, y: 0),
                                      endControlPoint: UnitPoint(x: 0, y: 1))

/// The finger: comes down (`on`, 0 to 1) and follows `point`; `held`, a
/// ring closes around it (a long press).
private struct Finger: View {
  let on: CGFloat
  let point: CGPoint
  var held: CGFloat = 0

  var body: some View {
    Circle()
      .fill(Theme.fg.opacity(0.22))
      .overlay(Circle().strokeBorder(.white.opacity(0.75), lineWidth: 2))
      .shadow(color: .black.opacity(0.2), radius: 6, y: 2)
      .frame(width: 40, height: 40)
      .overlay {
        Circle()
          .trim(from: 0, to: held)
          .stroke(Theme.fg.opacity(0.55), style: StrokeStyle(lineWidth: 3, lineCap: .round))
          .rotationEffect(.degrees(-90))
          .frame(width: 52, height: 52)
          .opacity(held < 1 ? 1 : 0)
      }
      .scaleEffect(1.5 - 0.5 * on)
      .opacity(on)
      .position(point)
  }
}

// MARK: - On a page

/// A page: a picture and lines.
private struct DemoPage: View {
  let tint: Color
  let width: CGFloat
  var lines: [CGFloat] = [0.94, 1, 0.72, 0.9, 0.97, 0.6, 0.86]

  var body: some View {
    VStack(alignment: .leading, spacing: 14) {
      RoundedRectangle(cornerRadius: 18)
        .fill(tint.opacity(0.18))
        .frame(height: 96)
      ForEach(Array(lines.enumerated()), id: \.offset) { _, w in
        Capsule().fill(Theme.field).frame(width: (width - 40) * w, height: 10)
      }
      Spacer(minLength: 0)
    }
    .padding(20)
    .frame(width: width)
    .background(Theme.web)
  }
}

/// The bar, pulled up or dragged sideways (`slide`: 0 on `host`, 1 on
/// `neighbor`).
private struct DemoBar: View {
  let space: Space
  var pull = Pull()
  var slide: CGFloat = 0
  var host = "browith.me"
  var neighbor = ""

  static let bottom: CGFloat = 24

  var body: some View {
    HStack(spacing: 8) {
      button { Image(systemName: "chevron.left").font(.system(size: 19, weight: .semibold)) }
      GlassEffectContainer(spacing: 30) {
        ZStack {
          if pull.isOn {
            PullDrop(pull: pull, accent: Theme.accent(space))
              .offset(y: -pull.dropRise)
          }
          pill
        }
      }
      .offset(y: -pull.lift)
      button { TabsIcon() }
    }
    .foregroundStyle(Theme.fg)
    .padding(.horizontal, 14)
    .padding(.bottom, Self.bottom)
  }

  private func button(@ViewBuilder _ icon: () -> some View) -> some View {
    icon()
      .frame(width: BottomBar.height, height: BottomBar.height)
      .glassEffect(.regular, in: .circle)
  }

  private var pill: some View {
    let accent = Theme.accent(space)
    return HStack {
      Image(systemName: "shield").font(.system(size: 16, weight: .semibold))
        .foregroundStyle(Theme.accentText(space))
      VStack(spacing: 3) {
        ZStack {
          Text(verbatim: host).offset(x: -110 * slide).opacity(1 - slide * 1.6)
          if !neighbor.isEmpty {
            Text(verbatim: neighbor).offset(x: 110 * (1 - slide)).opacity(slide * 1.6 - 0.6)
          }
        }
        .font(.system(size: 16, weight: .medium))
        HStack(spacing: 5) {
          Circle().fill(accent).frame(width: 6, height: 6)
          Text(verbatim: neighbor.isEmpty ? space.name
               : "\(space.name) · \(slide < 0.5 ? 2 : 3)/5")
            .font(.system(size: 11, weight: .medium)).foregroundStyle(Theme.fg2)
            .monospacedDigit()
        }
      }
      .lineLimit(1)
      .frame(maxWidth: .infinity)
      .clipped()
      Image(systemName: "arrow.clockwise").font(.system(size: 16, weight: .semibold))
        .foregroundStyle(Theme.fg2)
    }
    .padding(.horizontal, 15)
    .frame(height: BottomBar.height)
    .overlay(alignment: .top) { PullHandle(accent: accent, pull: pull) }
    .glassEffect(.regular.tint(accent.opacity(0.16)), in: .capsule)
  }
}

/// The bar pulled up, let go: a new tab.
struct PullDemo: View {
  let space: Space

  /// The loop, in seconds.
  private enum Time {
    static let touch = 0.6, pull = 1.0, top = 2.2, release = 2.75
    static let opened = 3.3, close = 4.7, end = 5.1
  }
  private static let reach: CGFloat = 122

  var body: some View {
    DemoStage(length: Time.end, still: Time.release - 0.1, scene: scene)
  }

  private func scene(at t: Double, size: CGSize) -> some View {
    // Back in place once the new tab covers it.
    let dy = Self.reach * ramp(t, Time.pull, Time.top)
    let pull = Pull(dy: t < Time.opened ? dy : 0)
    let bar = size.height - DemoBar.bottom - BottomBar.height / 2
    let drop = CGPoint(x: size.width / 2, y: bar - pull.lift - pull.dropRise - pull.jump)
    let opening = ramp(t, Time.release, Time.opened,
                       .bezier(startControlPoint: UnitPoint(x: 0.3, y: 0),
                               endControlPoint: UnitPoint(x: 0.1, y: 1)))
    let on = ramp(t, Time.touch, Time.pull - 0.1)
      * (1 - ramp(t, Time.release, Time.release + 0.2))
    return ZStack(alignment: .bottom) {
      DemoPage(tint: Theme.accent(space), width: size.width)
        .frame(height: size.height, alignment: .top)
        .clipShape(.rect(cornerRadius: 30 * pull.progress))
        .scaleEffect(1 - 0.09 * pull.progress)
        .offset(y: -pull.lift * 0.45)
      if pull.isOn {
        PullGlow(pull: pull, space: space)
      }
      DemoBar(space: space, pull: pull)
      Finger(on: on, point: CGPoint(x: size.width / 2 + 62, y: bar + 10 - dy * 0.72))
      if t >= Time.release {
        newTab
          .frame(width: size.width, height: size.height)
          .background(Theme.group)
          .modifier(DropReveal(progress: opening, center: t < Time.opened ? drop : .zero,
                               accent: Theme.accent(space)))
          .opacity(1 - ramp(t, Time.close, Time.end))
      }
    }
    .frame(width: size.width, height: size.height)
  }

  private var newTab: some View {
    VStack(alignment: .leading, spacing: 12) {
      Spacer(minLength: 0)
      VStack(spacing: 0) {
        ForEach([0.62, 0.48, 0.7], id: \.self) { w in
          HStack(spacing: 12) {
            RoundedRectangle(cornerRadius: 6).fill(Theme.accent(space).opacity(0.35))
              .frame(width: 22, height: 22)
            Capsule().fill(Theme.field).frame(width: 260 * w, height: 10)
            Spacer(minLength: 0)
          }
          .padding(.horizontal, 16)
          .frame(height: 50)
        }
      }
      .background(Theme.cell, in: .rect(cornerRadius: 22))
      HStack(spacing: 10) {
        Image(systemName: "magnifyingglass")
          .font(.system(size: 16, weight: .medium))
          .foregroundStyle(Theme.fg2)
        Text("Onglets, historique, actions…")
          .font(.system(size: 16))
          .foregroundStyle(Theme.fg3)
          .lineLimit(1)
        Spacer(minLength: 0)
      }
      .padding(.horizontal, 16)
      .frame(height: 50)
      .background(Theme.cell, in: .capsule)
      .overlay(Capsule().strokeBorder(Theme.accent(space).opacity(0.45), lineWidth: 1.5))
    }
    .padding(.horizontal, 14)
    .padding(.bottom, DemoBar.bottom)
  }
}

/// A slide there and back, for the two sideways demos: how far the next
/// page is in (0 to 1), and the finger's way.
private struct ThereAndBack {
  static let length = 5.4
  static let still = 1.5
  let t: Double
  let width: CGFloat
  /// How far the finger goes.
  static let reach: CGFloat = 150

  var slide: CGFloat {
    let part = Self.reach / width
    let there = part * ramp(t, 1, 1.65) + (1 - part) * ramp(t, 1.75, 2.05, settle)
    let back = part * ramp(t, 3.4, 4.05) + (1 - part) * ramp(t, 4.15, 4.45, settle)
    return there - back
  }
  var on: CGFloat {
    ramp(t, 0.6, 0.9) * (1 - ramp(t, 1.75, 1.95))
      + ramp(t, 3, 3.3) * (1 - ramp(t, 4.15, 4.35))
  }
  /// From the middle.
  var fingerX: CGFloat {
    t < 2.5 ? Self.reach / 2 - Self.reach * ramp(t, 1, 1.65)
      : -Self.reach / 2 + Self.reach * ramp(t, 3.4, 4.05)
  }
}

/// The bar dragged sideways: the next tab, then back.
struct SwitchTabDemo: View {
  let space: Space

  var body: some View {
    DemoStage(length: ThereAndBack.length, still: ThereAndBack.still) { t, size in
      let move = ThereAndBack(t: t, width: size.width)
      let second = Color(OKLCH(0.7, 0.13, space.accent.h + 130))
      ZStack(alignment: .bottom) {
        DemoPage(tint: Theme.accent(space), width: size.width)
          .offset(x: -size.width * move.slide)
        DemoPage(tint: second, width: size.width, lines: [0.6, 0.9, 1, 0.82, 0.95, 0.7, 0.4])
          .shadow(color: .black.opacity(move.slide > 0 && move.slide < 1 ? 0.16 : 0),
                  radius: 16, x: -14)
          .offset(x: size.width * (1 - move.slide))
        DemoBar(space: space, slide: move.slide, neighbor: "wikipedia.org")
        Finger(on: move.on,
               point: CGPoint(x: size.width / 2 + move.fingerX,
                              y: size.height - DemoBar.bottom - BottomBar.height / 2 + 8))
      }
      .frame(width: size.width, height: size.height)
    }
  }
}

// MARK: - On the Tabs view

/// A site of the demo: a drawn icon, no one's logo.
private struct DemoSite {
  let icon: String
  let hue: Double
  var color: Color { Color(OKLCH(0.64, 0.16, hue)) }

  static let video = DemoSite(icon: "play.fill", hue: 25)
  static let mail = DemoSite(icon: "envelope.fill", hue: 250)
  static let calendar = DemoSite(icon: "calendar", hue: 150)
  static let recipes = DemoSite(icon: "fork.knife", hue: 55)
  static let music = DemoSite(icon: "music.note", hue: 330)
  static let news = DemoSite(icon: "newspaper.fill", hue: 200)
  static let code = DemoSite(icon: "chevron.left.forwardslash.chevron.right", hue: 285)
  static let chart = DemoSite(icon: "chart.bar.fill", hue: 170)
}

/// Where things are in the demo's Tabs view.
private struct TabsLayout {
  let width: CGFloat
  static let side: CGFloat = 14
  static let gap: CGFloat = 8
  static let gridTop: CGFloat = 58
  static let tile: CGFloat = 54
  static let row: CGFloat = 44
  /// From the grid's bottom to the section's title, then to the rows.
  static let titleGap: CGFloat = 12
  static let rowsGap: CGFloat = 38

  var column: CGFloat { (width - 2 * Self.side - 4 * Self.gap) / 5 }

  func tile(_ column: Int, _ columns: Int = 1, _ rows: Int = 1) -> CGRect {
    CGRect(x: Self.side + CGFloat(column) * (self.column + Self.gap), y: Self.gridTop,
           width: CGFloat(columns) * self.column + CGFloat(columns - 1) * Self.gap,
           height: CGFloat(rows) * Self.tile + CGFloat(rows - 1) * Self.gap)
  }

  static let gridBottom = gridTop + tile
  static func rowMid(_ i: Int) -> CGFloat {
    gridBottom + rowsGap + row * (CGFloat(i) + 0.5)
  }
}

private struct DemoTile: View {
  let site: DemoSite
  let frame: CGRect
  var scale: CGFloat = 1
  var opacity: CGFloat = 1
  /// Bigger on a big tile.
  var iconSize: CGFloat = 21

  var body: some View {
    Image(systemName: site.icon)
      .font(.system(size: iconSize, weight: .semibold))
      .foregroundStyle(site.color)
      .frame(width: frame.width, height: frame.height)
      .background(Theme.cell, in: .rect(cornerRadius: 16))
      .scaleEffect(scale)
      .opacity(opacity)
      .position(x: frame.midX, y: frame.midY)
  }
}

/// The header: the Space's name and the dots, between two Spaces.
private struct DemoHeader: View {
  let space: Space
  var other: Space?
  var slide: CGFloat = 0

  var body: some View {
    HStack {
      ZStack(alignment: .leading) {
        // One after the other: both at once would be unreadable.
        Text(space.name).opacity(1 - slide * 2)
        if let other { Text(other.name).opacity(slide * 2 - 1) }
      }
      .font(.system(size: 25, weight: .bold))
      .tracking(-0.5)
      .lineLimit(1)
      .foregroundStyle(Theme.fg)
      Spacer()
      HStack(spacing: 5) {
        dot(space, 1 - slide)
        dot(other ?? space, slide)
        dot(space, 0)
      }
    }
    .padding(.horizontal, 20)
    .frame(height: TabsLayout.gridTop - 8)
    .frame(maxHeight: .infinity, alignment: .top)
  }

  private func dot(_ space: Space, _ on: CGFloat) -> some View {
    Capsule()
      .fill(Theme.fg3)
      .overlay(Capsule().fill(Theme.accent(space)).opacity(on))
      .frame(width: 6 + 12 * on, height: 6)
  }
}

/// The day's tabs; one of them can be swiped, lifted or gone.
private struct DemoRows: View {
  let space: Space
  let sites: [DemoSite]
  /// The row the demo is about.
  var moved = -1
  var offset: CGFloat = 0
  var opacity: CGFloat = 1
  /// 1: gone, the next ones up in its place.
  var gone: CGFloat = 0

  private static let widths: [CGFloat] = [0.62, 0.8, 0.5, 0.7, 0.58]

  var body: some View {
    VStack(alignment: .leading, spacing: TabsLayout.rowsGap - TabsLayout.titleGap - 18) {
      Text("Aujourd’hui")
        .font(.system(size: 14, weight: .semibold))
        .foregroundStyle(Theme.fg2)
        .padding(.horizontal, 6)
        .frame(height: 18)
      VStack(spacing: 0) {
        ForEach(Array(sites.enumerated()), id: \.offset) { i, site in
          row(i, site)
            .opacity(i == moved ? opacity : 1)
            .frame(height: TabsLayout.row * (i == moved ? 1 - gone : 1), alignment: .top)
            .clipped()
        }
      }
      .background(Theme.cell, in: .rect(cornerRadius: 20))
      .clipShape(.rect(cornerRadius: 20))
    }
    .padding(.horizontal, TabsLayout.side)
  }

  private func row(_ i: Int, _ site: DemoSite) -> some View {
    ZStack(alignment: .leading) {
      if i == moved, offset > 0 {
        HStack(spacing: 8) {
          Image(systemName: "star").font(.system(size: 16, weight: .semibold))
          Text("Favori").font(.system(size: 14, weight: .semibold)).fixedSize()
        }
        .foregroundStyle(.white)
        .padding(.leading, 18)
        .frame(width: offset, height: TabsLayout.row, alignment: .leading)
        .background(offset > 100 ? Theme.amber : Color(OKLCH(0.78, 0.11, 75)), in: .rect)
        .clipped()
      }
      HStack(spacing: 12) {
        Image(systemName: site.icon)
          .font(.system(size: 14, weight: .semibold))
          .foregroundStyle(site.color)
          .frame(width: 20)
        Capsule().fill(i == moved ? site.color.opacity(0.4) : Theme.field)
          .frame(width: 190 * Self.widths[i % Self.widths.count], height: 9)
        Spacer(minLength: 0)
      }
      .padding(.horizontal, 16)
      .frame(height: TabsLayout.row)
      .background(i == 0 ? Theme.accentCell(space) : Theme.cell, in: .rect)
      .offset(x: i == moved ? offset : 0)
    }
    .frame(height: TabsLayout.row)
    .overlay(alignment: .top) { if i > 0 { Theme.hair.frame(height: 0.5) } }
  }
}

/// In at the loop's start, out at its end.
private func loopFade(_ t: Double, _ length: Double) -> CGFloat {
  ramp(t, 0, 0.3) * (1 - ramp(t, length - 0.35, length))
}

/// Comes in a little too big, then right.
private let pop = UnitCurve.bezier(startControlPoint: UnitPoint(x: 0.3, y: 1.6),
                                   endControlPoint: UnitPoint(x: 0.5, y: 1))

private let demoButtons: [DemoSite] = [.video, .mail, .calendar]
private let demoTabs: [DemoSite] = [.news, .recipes, .chart, .code]

/// A tab held, then dropped on the "+" among the buttons.
struct AddButtonDemo: View {
  let space: Space

  var body: some View {
    DemoStage(length: 6, still: 2.6) { t, size in
      let layout = TabsLayout(width: size.width)
      let target = layout.tile(3)
      let from = CGPoint(x: 96, y: TabsLayout.rowMid(1))
      let way = ramp(t, 1.6, 2.5)
      let finger = CGPoint(x: mix(from.x, target.midX, way), y: mix(from.y, target.midY + 4, way))
      let lifted = ramp(t, 1.2, 1.4) * (1 - ramp(t, 3, 3.2))
      let over = t > 2.35 && t < 3
      let landed = ramp(t, 3, 3.35, pop)
      ZStack(alignment: .topLeading) {
        Theme.tabsGround(space)
        DemoHeader(space: space)
        ForEach(Array(demoButtons.enumerated()), id: \.offset) { i, site in
          DemoTile(site: site, frame: layout.tile(i))
        }
        AddFavoriteTile(highlighted: over)
          .frame(width: target.width, height: target.height)
          .position(x: target.midX, y: target.midY)
          .opacity(lifted)
        if t >= 3 {
          DemoTile(site: .recipes, frame: target, scale: landed)
        }
        DemoRows(space: space, sites: demoTabs, moved: 1, opacity: 1 - 0.65 * ramp(t, 1.2, 1.4),
                 gone: ramp(t, 3, 3.35))
          .offset(y: TabsLayout.gridBottom + TabsLayout.titleGap)
        ghost
          .scaleEffect(t < 3 ? 0.9 + 0.1 * lifted : 0.3 + 0.7 * lifted)
          .opacity(lifted)
          // Off the finger, as in the app; into the tile once let go.
          .position(x: finger.x + 42 * (t < 3 ? 1 : lifted),
                    y: finger.y - 38 * (t < 3 ? lifted : 1) * (t < 3 ? 1 : lifted))
        Finger(on: ramp(t, 0.4, 0.65) * (1 - ramp(t, 3, 3.2)), point: finger,
               held: ramp(t, 0.65, 1.2, .linear))
      }
      .opacity(loopFade(t, 6))
    }
  }

  private var ghost: some View {
    HStack(spacing: 10) {
      Image(systemName: DemoSite.recipes.icon)
        .font(.system(size: 14, weight: .semibold))
        .foregroundStyle(DemoSite.recipes.color)
      Capsule().fill(DemoSite.recipes.color.opacity(0.4)).frame(width: 84, height: 9)
    }
    .padding(.horizontal, 14)
    .frame(height: 42)
    .background(Theme.cell, in: .rect(cornerRadius: 14))
    .shadow(color: .black.opacity(0.28), radius: 14, y: 8)
    .rotationEffect(.degrees(-2))
  }
}

/// A button held, let go: its sizes; the biggest one.
struct ResizeButtonDemo: View {
  let space: Space

  var body: some View {
    DemoStage(length: 6.4, still: 2.9) { t, size in
      let layout = TabsLayout(width: size.width)
      let grown = ramp(t, 3.55, 4, pop)
      let moved = min(1, ramp(t, 3.55, 3.9, settle))
      let sheet = ramp(t, 1.55, 1.85, settle) * (1 - ramp(t, 3.25, 3.5))
      let pressed = ramp(t, 0.65, 0.9) * (1 - ramp(t, 1.4, 1.55))
      let first = layout.tile(0)
      let option = CGPoint(x: size.width - 14 - (size.width - 48) / 6, y: size.height - 84)
      ZStack(alignment: .topLeading) {
        Theme.tabsGround(space)
        DemoHeader(space: space)
        DemoTile(site: .video, frame: mix(first, layout.tile(0, 2, 2), grown),
                 scale: 1 - 0.07 * pressed, iconSize: 21 + 17 * moved)
        DemoTile(site: .mail, frame: mix(layout.tile(1), layout.tile(2), moved))
        DemoTile(site: .calendar, frame: mix(layout.tile(2), layout.tile(3), moved))
        DemoRows(space: space, sites: demoTabs)
          .offset(y: TabsLayout.gridBottom + TabsLayout.titleGap
                    + (TabsLayout.tile + TabsLayout.gap) * moved)
        Color.black.opacity(0.22 * sheet)
        HStack(spacing: 10) {
          ForEach(Favorite.Size.allCases, id: \.self) { size in
            SizeOption(size: size, selected: size == (t < 2.95 ? .normal : .big),
                       accent: Theme.accent(space)) {}
          }
        }
        .padding(14)
        .background(Theme.group, in: .rect(cornerRadius: 30))
        .padding(.bottom, 6)
        .padding(.horizontal, 4)
        .frame(maxHeight: .infinity, alignment: .bottom)
        .offset(y: 190 * (1 - sheet))
        Finger(on: ramp(t, 0.4, 0.65) * (1 - ramp(t, 1.4, 1.55)),
               point: CGPoint(x: first.midX, y: first.midY + 6),
               held: ramp(t, 0.65, 1.2, .linear))
        Finger(on: ramp(t, 2.5, 2.8) * (1 - ramp(t, 3, 3.2)), point: option)
      }
      .opacity(loopFade(t, 6.4))
    }
  }
}

/// The Tabs view slid sideways, off the rows: the next Space, then back.
struct SwitchSpaceDemo: View {
  let space: Space
  let other: Space

  var body: some View {
    DemoStage(length: ThereAndBack.length, still: ThereAndBack.still) { t, size in
      let layout = TabsLayout(width: size.width)
      let move = ThereAndBack(t: t, width: size.width)
      ZStack(alignment: .topLeading) {
        Theme.tabsGround(space)
        Theme.tabsGround(other).opacity(move.slide)
        DemoHeader(space: space, other: other, slide: move.slide)
        // The buttons are every Space's: they stay.
        ForEach(Array(demoButtons.enumerated()), id: \.offset) { i, site in
          DemoTile(site: site, frame: layout.tile(i))
        }
        Group {
          DemoRows(space: space, sites: demoTabs)
            .offset(x: -size.width * move.slide)
          DemoRows(space: other, sites: [.code, .chart, .music])
            .offset(x: size.width * (1 - move.slide))
        }
        .offset(y: TabsLayout.gridBottom + TabsLayout.titleGap)
        Finger(on: move.on,
               point: CGPoint(x: size.width / 2 + move.fingerX,
                              y: TabsLayout.gridBottom + TabsLayout.titleGap + 10))
      }
      .frame(width: size.width, height: size.height)
    }
  }
}

/// A tab's row swiped right, to the star: a button.
struct AddFavoriteDemo: View {
  let space: Space

  var body: some View {
    DemoStage(length: 5.4, still: 1.85) { t, size in
      let layout = TabsLayout(width: size.width)
      let way = 128 * ramp(t, 1, 1.8)
      let landed = ramp(t, 2.25, 2.6, pop)
      ZStack(alignment: .topLeading) {
        Theme.tabsGround(space)
        DemoHeader(space: space)
        ForEach(Array(demoButtons.enumerated()), id: \.offset) { i, site in
          DemoTile(site: site, frame: layout.tile(i))
        }
        if t >= 2.25 {
          DemoTile(site: .recipes, frame: layout.tile(3), scale: landed)
        }
        DemoRows(space: space, sites: demoTabs, moved: 1,
                 offset: way * (1 - ramp(t, 2.1, 2.35, settle)),
                 gone: ramp(t, 2.3, 2.6))
          .offset(y: TabsLayout.gridBottom + TabsLayout.titleGap)
        Finger(on: ramp(t, 0.5, 0.8) * (1 - ramp(t, 2.1, 2.3)),
               point: CGPoint(x: 92 + way, y: TabsLayout.rowMid(1) + 4))
      }
      .opacity(loopFade(t, 5.4))
    }
  }
}
