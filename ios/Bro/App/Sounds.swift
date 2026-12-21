import AudioToolbox
import Foundation

/// The gestures' sounds (scripts/ios-sounds.py makes them), each started
/// with the animation it goes with. System sounds: quiet when the phone is
/// on silent, over the music without stopping it, and nothing to do with
/// the pages' own sound (whose session plays even on silent).
@MainActor enum Sounds: String, CaseIterable {
  /// The "+" jumps off the bar; the new tab opens out of it.
  case drop, open
  /// The page slides away, for the next or the previous tab.
  case next, previous

  static let key = "bro.sounds"

  private static var loaded: [Sounds: SystemSoundID] = [:]

  /// Ahead of the first gesture: reading them then would come late.
  static func load() {
    UserDefaults.standard.register(defaults: [key: true])
    guard loaded.isEmpty else { return }
    for sound in allCases {
      guard let url = Bundle.main.url(forResource: sound.rawValue, withExtension: "caf")
      else { continue }
      var id: SystemSoundID = 0
      if AudioServicesCreateSystemSoundID(url as CFURL, &id) == kAudioServicesNoError {
        loaded[sound] = id
      }
    }
  }

  func play() {
    guard UserDefaults.standard.bool(forKey: Self.key), let id = Self.loaded[self]
    else { return }
    AudioServicesPlaySystemSound(id)
  }
}
