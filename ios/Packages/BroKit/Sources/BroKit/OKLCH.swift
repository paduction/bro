import Foundation

/// The design system's colors are OKLCH (as in the prototype); iOS draws
/// Display P3. Same math as CSS Color 4.
public struct OKLCH: Hashable, Sendable {
  public var l: Double
  public var c: Double
  public var h: Double  // Degrees.

  public init(_ l: Double, _ c: Double, _ h: Double) {
    self.l = l
    self.c = c
    self.h = h
  }

  /// A Space's color: its hue at the design system's lightness and chroma.
  public static func accent(hue: Int) -> OKLCH { OKLCH(0.62, 0.17, Double(hue)) }

  /// The 7 hues a Space can take, in the editor's order.
  public static let spaceHues = [295, 250, 205, 155, 85, 45, 15]

  /// CSS's `color-mix(in oklch, a p%, b)`: `p` of `a`, the rest of `b`. A
  /// grey (no chroma) takes the other's hue.
  public static func mix(_ a: OKLCH, _ p: Double, _ b: OKLCH) -> OKLCH {
    var ha = a.h, hb = b.h
    if a.c < 0.0001 { ha = hb }
    if b.c < 0.0001 { hb = ha }
    // The shorter way round the hue circle.
    var d = hb - ha
    if d > 180 { d -= 360 } else if d < -180 { d += 360 }
    var h = ha + (1 - p) * d
    h = h.truncatingRemainder(dividingBy: 360)
    if h < 0 { h += 360 }
    return OKLCH(a.l * p + b.l * (1 - p), a.c * p + b.c * (1 - p), h)
  }

  /// Gamma-encoded sRGB, 0…1, clamped (outside sRGB: the nearest edge).
  public var sRGB: (r: Double, g: Double, b: Double) {
    let (r, g, b) = linearSRGB
    return (Self.encode(r), Self.encode(g), Self.encode(b))
  }

  /// Gamma-encoded Display P3, 0…1, clamped: the iPhone's own gamut.
  public var displayP3: (r: Double, g: Double, b: Double) {
    let (r, g, b) = linearSRGB
    let pr = 0.8224621 * r + 0.1775380 * g
    let pg = 0.0331941 * r + 0.9668058 * g
    let pb = 0.0170827 * r + 0.0723974 * g + 0.9105199 * b
    return (Self.encode(pr), Self.encode(pg), Self.encode(pb))
  }

  var linearSRGB: (Double, Double, Double) {
    let radians = h * .pi / 180
    let a = c * cos(radians)
    let b = c * sin(radians)
    let l1 = pow(l + 0.3963377774 * a + 0.2158037573 * b, 3)
    let m1 = pow(l - 0.1055613458 * a - 0.0638541728 * b, 3)
    let s1 = pow(l - 0.0894841775 * a - 1.2914855480 * b, 3)
    return (
      4.0767416621 * l1 - 3.3077115913 * m1 + 0.2309699292 * s1,
      -1.2684380046 * l1 + 2.6097574011 * m1 - 0.3413193965 * s1,
      -0.0041960863 * l1 - 0.7034186147 * m1 + 1.7076147010 * s1
    )
  }

  static func encode(_ x: Double) -> Double {
    let v = x <= 0.0031308 ? 12.92 * x : 1.055 * pow(x, 1 / 2.4) - 0.055
    return min(1, max(0, v))
  }
}
