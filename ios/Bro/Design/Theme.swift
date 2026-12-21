import BroKit
import SwiftUI

extension Color {
  /// An OKLCH color of the design system, drawn in Display P3.
  init(_ oklch: OKLCH, opacity: Double = 1) {
    let p3 = oklch.displayP3
    self.init(.displayP3, red: p3.r, green: p3.g, blue: p3.b, opacity: opacity)
  }

  /// One color in light mode, another in dark mode.
  init(light: Color, dark: Color) {
    self.init(
      uiColor: UIColor { traits in
        UIColor(traits.userInterfaceStyle == .dark ? dark : light)
      })
  }

  /// One OKLCH color in light mode, another in dark mode.
  init(light: OKLCH, dark: OKLCH) {
    self.init(light: Color(light), dark: Color(dark))
  }
}

/// A token of the prototype: its light and dark values (LT and DK in its
/// script).
struct Token {
  let light: OKLCH
  let dark: OKLCH
  var opacity: (light: Double, dark: Double) = (1, 1)

  var color: Color {
    Color(light: Color(light, opacity: opacity.light),
          dark: Color(dark, opacity: opacity.dark))
  }

  /// `color-mix(in oklch, accent p%, token)`.
  func mixed(with accent: OKLCH, _ p: Double) -> Color {
    Color(light: Color(OKLCH.mix(accent, p, light), opacity: opacity.light),
          dark: Color(OKLCH.mix(accent, p, dark), opacity: opacity.dark))
  }
}

enum Theme {
  static let fgToken = Token(light: OKLCH(0.22, 0.006, 260),
                             dark: OKLCH(0.95, 0.003, 260))
  static let groupToken = Token(light: OKLCH(0.955, 0.004, 260),
                                dark: OKLCH(0.12, 0.004, 260))
  static let cellToken = Token(light: OKLCH(0.999, 0.001, 260),
                               dark: OKLCH(0.21, 0.005, 260))

  static let fg = fgToken.color
  static let fg2 = Color(light: OKLCH(0.44, 0.008, 260),
                         dark: OKLCH(0.76, 0.006, 260))
  static let fg3 = Color(light: OKLCH(0.53, 0.008, 260),
                         dark: OKLCH(0.62, 0.008, 260))
  static let hair = Color(light: Color(OKLCH(0.25, 0.01, 260), opacity: 0.12),
                          dark: Color(OKLCH(1, 0, 0), opacity: 0.1))
  static let field = Color(light: Color(OKLCH(0.25, 0.01, 260), opacity: 0.07),
                           dark: Color(OKLCH(1, 0, 0), opacity: 0.09))
  static let web = Color(light: OKLCH(0.995, 0.002, 90),
                         dark: OKLCH(0.19, 0.004, 260))
  static let group = groupToken.color
  static let cell = cellToken.color
  /// The prototype's red (close, delete).
  static let danger = Color(OKLCH(0.58, 0.2, 27))
  static let dangerFill = Color(OKLCH(0.6, 0.2, 27))
  /// Favorites and the drop targets: amber.
  static let amber = Color(OKLCH(0.68, 0.17, 70))

  static func accent(_ space: Space) -> Color { Color(space.accent) }

  /// Links and actions: `color-mix(in oklch, accent 85%, fg)`.
  static func accentText(_ space: Space) -> Color {
    fgToken.mixed(with: space.accent, 0.85)
  }

  /// The shown tab's row: `color-mix(in oklch, accent 13%, cell)`.
  static func accentCell(_ space: Space) -> Color {
    cellToken.mixed(with: space.accent, 0.13)
  }

  /// The Tabs view's ground: `color-mix(in oklch, accent 6%, group)`.
  static func tabsGround(_ space: Space) -> Color {
    groupToken.mixed(with: space.accent, 0.06)
  }
}
