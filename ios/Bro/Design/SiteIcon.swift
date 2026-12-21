import BroKit
import Observation
import SwiftUI
import UIKit

/// Site icons, fetched from the sites themselves (never from a third
/// party): the icon the page declares, else its apple-touch-icon or
/// favicon.ico. Kept in Caches, by host.
@MainActor @Observable
final class Favicons {
  static let shared = Favicons()

  private var images: [String: UIImage] = [:]
  /// The icon's average color, for a favorite's ring.
  private var colors: [String: UIColor] = [:]
  @ObservationIgnored private var tried: Set<String> = []
  @ObservationIgnored private let folder = Store.caches.appending(path: "Favicons")

  func image(for url: URL?) -> UIImage? {
    guard let host = url?.host() else { return nil }
    if let image = images[host] { return image }
    if !tried.contains(host) {
      tried.insert(host)
      if let image = UIImage(contentsOfFile: file(host).path)
        ?? Bundle.main.url(forResource: host, withExtension: "png", subdirectory: "SiteIcons")
          .flatMap({ UIImage(contentsOfFile: $0.path) })
      {
        set(image, for: host)
        // Now: the view asking is being drawn, and would not be again.
        return image
      } else {
        Task { await fetch(host: host, candidates: Self.defaultCandidates(host)) }
      }
    }
    return nil
  }

  func color(for url: URL?) -> UIColor? {
    // Its icon first: the color comes from it.
    guard let host = url?.host(), image(for: url) != nil else { return nil }
    return colors[host]
  }

  /// The icons a loaded page declares (the largest first is tried first).
  func pageDeclared(_ candidates: [URL], for host: String) {
    guard !candidates.isEmpty else { return }
    let current = images[host]
    // A small or missing icon gives way to the page's own.
    if let current, current.size.width * current.scale >= 64 { return }
    Task { await fetch(host: host, candidates: candidates, replace: true) }
  }

  private func fetch(host: String, candidates: [URL], replace: Bool = false)
    async
  {
    for url in candidates {
      var request = URLRequest(url: url)
      request.timeoutInterval = 10
      guard let (data, response) = try? await URLSession.shared.data(for: request),
        (response as? HTTPURLResponse)?.statusCode == 200,
        let image = UIImage(data: data), image.size.width >= 8
      else { continue }
      if replace, let current = images[host],
        current.size.width * current.scale >= image.size.width * image.scale
      {
        return
      }
      set(image, for: host)
      try? FileManager.default.createDirectory(
        at: folder, withIntermediateDirectories: true)
      try? image.pngData()?.write(to: file(host), options: .atomic)
      return
    }
  }

  private func set(_ image: UIImage, for host: String) {
    images[host] = image
    colors[host] = image.averageColor
  }

  private func file(_ host: String) -> URL {
    folder.appending(path: host + ".png")
  }

  static func defaultCandidates(_ host: String) -> [URL] {
    ["https://\(host)/apple-touch-icon.png", "https://\(host)/favicon.ico"]
      .compactMap(URL.init(string:))
  }

  /// Finds the icons a page declares, the largest first.
  static let declaredIconsScript = """
    (() => {
      const links = [...document.querySelectorAll(
        'link[rel~="icon"], link[rel="apple-touch-icon"], link[rel="apple-touch-icon-precomposed"]')];
      const size = l => {
        if (l.rel.includes('apple-touch-icon')) return 180;
        const s = (l.sizes && l.sizes.value || '').split('x')[0];
        return parseInt(s) || 16;
      };
      return links.filter(l => !/\\.svg(\\?|$)/i.test(l.href))
        .sort((a, b) => size(b) - size(a)).map(l => l.href).slice(0, 3);
    })()
    """
}

extension UIImage {
  /// The mean of its opaque pixels.
  var averageColor: UIColor? {
    guard let cgImage else { return nil }
    let size = 8
    var pixels = [UInt8](repeating: 0, count: size * size * 4)
    guard let context = CGContext(
      data: &pixels, width: size, height: size, bitsPerComponent: 8,
      bytesPerRow: size * 4, space: CGColorSpaceCreateDeviceRGB(),
      bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)
    else { return nil }
    context.draw(cgImage, in: CGRect(x: 0, y: 0, width: size, height: size))
    var r = 0.0, g = 0.0, b = 0.0, n = 0.0
    for i in stride(from: 0, to: pixels.count, by: 4) where pixels[i + 3] > 200 {
      r += Double(pixels[i])
      g += Double(pixels[i + 1])
      b += Double(pixels[i + 2])
      n += 1
    }
    guard n > 0 else { return nil }
    return UIColor(red: r / n / 255, green: g / n / 255, blue: b / n / 255,
                   alpha: 1)
  }
}

/// A site's icon, or its initial on a tinted square while there is none.
struct SiteIcon: View {
  let url: URL?
  var size: CGFloat = 20
  var radius: CGFloat? = nil
  var dimmed = false

  var body: some View {
    Group {
      if let image = Favicons.shared.image(for: url) {
        Image(uiImage: image)
          .resizable()
          .interpolation(.high)
          .aspectRatio(contentMode: .fit)
      } else {
        let host = AddressInput.displayHost(url)
        let hue = host.unicodeScalars.reduce(0) { ($0 &* 31 &+ Int($1.value)) % 360 }
        RoundedRectangle(cornerRadius: radius ?? size / 4)
          .fill(Color(OKLCH(0.62, 0.12, Double(hue))))
          .overlay {
            Text(host.first.map { String($0).uppercased() } ?? "•")
              .font(.system(size: size * 0.55, weight: .semibold))
              .foregroundStyle(.white)
          }
      }
    }
    .frame(width: size, height: size)
    .clipShape(RoundedRectangle(cornerRadius: radius ?? size / 4))
    .grayscale(dimmed ? 1 : 0)
    .opacity(dimmed ? 0.4 : 1)
    // The title next to it says the site; VoiceOver doesn't read the letter.
    .accessibilityHidden(true)
  }
}
