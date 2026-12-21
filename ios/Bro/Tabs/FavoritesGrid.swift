import BroKit
import SwiftUI

/// The favorites: a 5-column grid of tiles (1 × 1, 2 × 1, 2 × 2), packed
/// as the prototype's CSS grid ("dense": a small tile fills a hole left
/// above).
struct FavoritesGrid: View {
  @Environment(Browser.self) private var browser
  /// A tab being dragged over the grid shows where it would land (i4).
  var dropHighlight: String? = nil
  var showsAddTarget = false

  var body: some View {
    let favorites = browser.favorites(in: browser.activeSpaceID)
    DenseGrid(columns: 5, rowHeight: 58, spacing: 8) {
      ForEach(favorites) { favorite in
        FavoriteTile(favorite: favorite,
                     highlighted: dropHighlight == favorite.id)
          .rowFrame("fav:" + favorite.id)
          .layoutValue(key: GridSpan.self, value: favorite.size.span)
      }
      if showsAddTarget {
        AddFavoriteTile(highlighted: dropHighlight == "")
      }
    }
    .padding(.horizontal, 16)
  }
}

extension Favorite.Size {
  var span: GridSpan.Span {
    switch self {
    case .normal: GridSpan.Span(columns: 1, rows: 1)
    case .wide: GridSpan.Span(columns: 2, rows: 1)
    case .big: GridSpan.Span(columns: 2, rows: 2)
    }
  }

  var iconSize: CGFloat {
    switch self {
    case .normal: 26
    case .wide: 28
    case .big: 44
    }
  }

  var iconRadius: CGFloat {
    switch self {
    case .normal: 6
    case .wide: 6
    case .big: 10
    }
  }
}

struct FavoriteTile: View {
  @Environment(Browser.self) private var browser
  @Environment(\.rowTapInterceptor) private var intercept
  let favorite: Favorite
  var highlighted = false

  var body: some View {
    let tab = browser.tab(forFavorite: favorite.id)
    let url = tab?.url ?? URL(string: favorite.url)
    let active = tab != nil && browser.current === tab
    let frozen = tab == nil || tab!.isFrozen
    let site = Favicons.shared.color(for: url).map { Color($0) } ?? Theme.fg
    let badge = tab.flatMap { Self.unread(in: $0.title) }
    // A tap, not a button: a button takes the long press for itself, and
    // the tile could not be lifted and dragged.
    Group {
      SiteIcon(url: url, size: favorite.size.iconSize,
               radius: favorite.size.iconRadius, dimmed: frozen && !active)
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .background(active ? site.mix(with: Theme.cell, by: 0.87) : Theme.cell,
                    in: .rect(cornerRadius: 18))
        .overlay {
          if active || highlighted {
            RoundedRectangle(cornerRadius: 18)
              .strokeBorder(highlighted ? Theme.amber : site.opacity(0.6),
                            lineWidth: highlighted ? 2 : 1.5)
          }
        }
        .shadow(color: active ? site.opacity(0.18) : .clear, radius: 7, y: 4)
        .overlay(alignment: .topTrailing) {
          if let badge {
            Text("\(badge)")
              .font(.system(size: 11, weight: .semibold))
              .foregroundStyle(.white)
              .padding(.horizontal, 5)
              .frame(minWidth: 18, minHeight: 18)
              .background(Color(OKLCH(0.6, 0.2, 25)), in: .capsule)
              .offset(x: 4, y: -4)
          }
        }
        .scaleEffect(highlighted ? 0.92 : 1)
    }
    .contentShape(.rect(cornerRadius: 18))
    .onTapGesture {
      if let intercept { return intercept() }
      browser.openFavorite(favorite)
    }
    .accessibilityElement(children: .ignore)
    .accessibilityLabel(Text(favorite.title.isEmpty ? favorite.url : favorite.title))
    .accessibilityAddTraits(.isButton)
  }

  /// "(3) Gmail" → 3: the count a site puts in its title.
  static func unread(in title: String) -> Int? {
    guard title.hasPrefix("("), let end = title.firstIndex(of: ")") else {
      return nil
    }
    let digits = title[title.index(after: title.startIndex)..<end]
      .filter(\.isNumber)
    return Int(digits).flatMap { $0 > 0 ? min($0, 999) : nil }
  }
}

/// The empty tile a dragged tab can be dropped on.
struct AddFavoriteTile: View {
  var highlighted: Bool

  var body: some View {
    Image(systemName: "plus")
      .font(.system(size: 20, weight: .semibold))
      .foregroundStyle(Color(OKLCH(0.62, 0.15, 70)))
      .frame(maxWidth: .infinity, maxHeight: .infinity)
      .background(Theme.amber.opacity(highlighted ? 0.16 : 0.07),
                  in: .rect(cornerRadius: 18))
      .overlay(RoundedRectangle(cornerRadius: 18)
        .strokeBorder(Theme.amber.opacity(highlighted ? 1 : 0.55),
                      lineWidth: highlighted ? 2 : 1.5))
      .scaleEffect(highlighted ? 1.06 : 1)
  }
}

extension Color {
  /// `color-mix(in srgb, self (1 - by), other by)`, roughly.
  func mix(with other: Color, by amount: Double) -> Color {
    let a = UIColor(self), b = UIColor(other)
    return Color(uiColor: UIColor { traits in
      let ca = a.resolvedColor(with: traits), cb = b.resolvedColor(with: traits)
      var r1: CGFloat = 0, g1: CGFloat = 0, b1: CGFloat = 0, a1: CGFloat = 0
      var r2: CGFloat = 0, g2: CGFloat = 0, b2: CGFloat = 0, a2: CGFloat = 0
      ca.getRed(&r1, green: &g1, blue: &b1, alpha: &a1)
      cb.getRed(&r2, green: &g2, blue: &b2, alpha: &a2)
      let t = CGFloat(amount)
      return UIColor(red: r1 * (1 - t) + r2 * t, green: g1 * (1 - t) + g2 * t,
                     blue: b1 * (1 - t) + b2 * t, alpha: a1 * (1 - t) + a2 * t)
    })
  }
}

/// How many columns and rows a grid item takes.
struct GridSpan: LayoutValueKey {
  struct Span: Equatable, Sendable {
    var columns: Int
    var rows: Int
  }

  static let defaultValue = Span(columns: 1, rows: 1)
}

/// A grid of fixed-height rows where each item spans some cells, placed in
/// the first free spot from the top left (CSS's `grid-auto-flow: row dense`).
struct DenseGrid: Layout {
  var columns: Int
  var rowHeight: CGFloat
  var spacing: CGFloat

  func sizeThatFits(proposal: ProposedViewSize, subviews: Subviews,
                    cache: inout ()) -> CGSize {
    let width = proposal.width ?? 370
    let rows = placements(subviews).map { $0.row + $0.span.rows }.max() ?? 0
    return CGSize(width: width,
                  height: rows == 0 ? 0
                    : CGFloat(rows) * rowHeight + CGFloat(rows - 1) * spacing)
  }

  func placeSubviews(in bounds: CGRect, proposal: ProposedViewSize,
                     subviews: Subviews, cache: inout ()) {
    let column = (bounds.width - CGFloat(columns - 1) * spacing)
      / CGFloat(columns)
    for (subview, place) in zip(subviews, placements(subviews)) {
      let width = CGFloat(place.span.columns) * column
        + CGFloat(place.span.columns - 1) * spacing
      let height = CGFloat(place.span.rows) * rowHeight
        + CGFloat(place.span.rows - 1) * spacing
      subview.place(
        at: CGPoint(x: bounds.minX + CGFloat(place.column) * (column + spacing),
                    y: bounds.minY + CGFloat(place.row) * (rowHeight + spacing)),
        proposal: ProposedViewSize(width: width, height: height))
    }
  }

  struct Placement {
    var row: Int
    var column: Int
    var span: GridSpan.Span
  }

  func placements(_ subviews: Subviews) -> [Placement] {
    var taken: Set<[Int]> = []
    var result: [Placement] = []
    for subview in subviews {
      var span = subview[GridSpan.self]
      span.columns = min(span.columns, columns)
      var row = 0
      search: while true {
        for column in 0...(columns - span.columns) {
          let cells = (row..<row + span.rows).flatMap { r in
            (column..<column + span.columns).map { [r, $0] }
          }
          if cells.allSatisfy({ !taken.contains($0) }) {
            cells.forEach { taken.insert($0) }
            result.append(Placement(row: row, column: column, span: span))
            break search
          }
        }
        row += 1
      }
    }
    return result
  }
}
