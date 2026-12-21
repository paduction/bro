import Foundation
import WebKit

/// Downloads go to Bro's folder in the Files app (On my iPhone › Bro ›
/// Downloads); a notification says when each one is there.
@MainActor
final class Downloads: NSObject, WKDownloadDelegate {
  /// Says a download is done or failed (the browser's notification).
  var onMessage: ((String) -> Void)?
  private var names: [ObjectIdentifier: String] = [:]

  /// "Téléchargements" or "Downloads", in the app's language; the one
  /// already there goes on when the language changes.
  static let folder: URL = {
    let names = [String(localized: "Téléchargements"), "Téléchargements", "Downloads"]
    let folders = names.map { URL.documentsDirectory.appending(path: $0) }
    return folders.first { FileManager.default.fileExists(atPath: $0.path) } ?? folders[0]
  }()

  func start(_ download: WKDownload) {
    download.delegate = self
  }

  func download(_ download: WKDownload,
                decideDestinationUsing response: URLResponse,
                suggestedFilename: String) async -> URL? {
    try? FileManager.default.createDirectory(
      at: Self.folder, withIntermediateDirectories: true)
    let destination = Self.unique(Self.folder.appending(path: suggestedFilename))
    names[ObjectIdentifier(download)] = destination.lastPathComponent
    onMessage?(String(localized: "Téléchargement de « \(destination.lastPathComponent) »…"))
    return destination
  }

  func downloadDidFinish(_ download: WKDownload) {
    let name = names.removeValue(forKey: ObjectIdentifier(download)) ?? ""
    onMessage?(String(localized: "« \(name) » est dans Fichiers › Bro"))
  }

  func download(_ download: WKDownload, didFailWithError error: Error,
                resumeData: Data?) {
    let name = names.removeValue(forKey: ObjectIdentifier(download)) ?? ""
    onMessage?(String(localized: "Échec du téléchargement de « \(name) »"))
  }

  /// "fichier.pdf", else "fichier 2.pdf", "fichier 3.pdf"…
  static func unique(_ url: URL) -> URL {
    var candidate = url
    var n = 2
    let base = url.deletingPathExtension().lastPathComponent
    let ext = url.pathExtension
    while FileManager.default.fileExists(atPath: candidate.path) {
      let name = ext.isEmpty ? "\(base) \(n)" : "\(base) \(n).\(ext)"
      candidate = url.deletingLastPathComponent().appending(path: name)
      n += 1
    }
    return candidate
  }
}
