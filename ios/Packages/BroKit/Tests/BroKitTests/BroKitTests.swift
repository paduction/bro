import Foundation
import Testing

@testable import BroKit

@Suite struct AddressInputTests {
  let google = SearchEngine.google

  @Test func addresses() {
    #expect(AddressInput.resolve("lemonde.fr", engine: google)?.absoluteString
      == "https://lemonde.fr")
    #expect(AddressInput.resolve(" fr.wikipedia.org/wiki/Lisbonne ",
      engine: google)?.absoluteString == "https://fr.wikipedia.org/wiki/Lisbonne")
    #expect(AddressInput.resolve("http://example.com", engine: google)?
      .absoluteString == "http://example.com")
    #expect(AddressInput.resolve("localhost:8000/a", engine: google)?
      .absoluteString == "http://localhost:8000/a")
    #expect(AddressInput.resolve("127.0.0.1:8772", engine: google)?
      .absoluteString == "http://127.0.0.1:8772")
  }

  @Test func searches() {
    #expect(AddressInput.resolve("café lisbonne", engine: google)?
      .absoluteString == "https://www.google.com/search?q=caf%C3%A9%20lisbonne")
    #expect(AddressInput.resolve("a&b", engine: .duckDuckGo)?.absoluteString
      == "https://duckduckgo.com/?q=a%26b")
    // Not an address: no dot, a number for an extension, a version.
    #expect(AddressInput.resolve("bro", engine: google)?.host() == "www.google.com")
    #expect(AddressInput.resolve("3.14", engine: google)?.host() == "www.google.com")
    #expect(AddressInput.resolve("  ", engine: google) == nil)
  }

  @Test func displayHost() {
    #expect(AddressInput.displayHost(URL(string: "https://www.timeout.com/x"))
      == "timeout.com")
    #expect(AddressInput.displayHost(URL(string: "https://app.slack.com"))
      == "slack.com")
    #expect(AddressInput.displayHost(URL(string: "https://fr.wikipedia.org"))
      == "fr.wikipedia.org")
    #expect(AddressInput.displayHost(nil) == "")
  }

  @Test func editableText() {
    #expect(AddressInput.editableText(URL(string:
      "https://fr.wikipedia.org/wiki/Wikip%C3%A9dia:Accueil_principal"))
      == "https://fr.wikipedia.org/wiki/Wikipédia:Accueil_principal")
    #expect(AddressInput.editableText(nil) == "")
    // Typed back, it opens the same page.
    let url = AddressInput.resolve(
      "https://fr.wikipedia.org/wiki/Wikipédia", engine: .google)
    #expect(url?.absoluteString == "https://fr.wikipedia.org/wiki/Wikip%C3%A9dia")
  }
}

@Suite struct OKLCHTests {
  func close(_ a: (r: Double, g: Double, b: Double),
             _ b: (Double, Double, Double)) -> Bool {
    abs(a.r - b.0) < 0.01 && abs(a.g - b.1) < 0.01 && abs(a.b - b.2) < 0.01
  }

  @Test func references() {
    #expect(close(OKLCH(1, 0, 0).sRGB, (1, 1, 1)))
    #expect(close(OKLCH(0, 0, 0).sRGB, (0, 0, 0)))
    // CSS Color 4: sRGB red.
    #expect(close(OKLCH(0.62796, 0.25768, 29.234).sRGB, (1, 0, 0)))
    // Display P3 white is white too.
    #expect(close(OKLCH(1, 0, 0).displayP3, (1, 1, 1)))
  }

  @Test func mixesLikeCSS() {
    let accent = OKLCH.accent(hue: 295)
    let cell = OKLCH(0.999, 0.001, 260)
    let tinted = OKLCH.mix(accent, 0.13, cell)
    #expect(abs(tinted.l - (0.13 * 0.62 + 0.87 * 0.999)) < 1e-9)
    #expect(abs(tinted.c - (0.13 * 0.17 + 0.87 * 0.001)) < 1e-9)
    // A grey keeps the color's hue.
    #expect(OKLCH.mix(accent, 0.5, OKLCH(1, 0, 0)).h == 295)
    // Across 0°: the short way.
    #expect(abs(OKLCH.mix(OKLCH(0.5, 0.1, 350), 0.5, OKLCH(0.5, 0.1, 10)).h) < 1e-9)
  }

  @Test func spaceColors() {
    // Perso's purple: more blue than red, little green.
    let perso = OKLCH.accent(hue: 295).sRGB
    #expect(perso.b > perso.r && perso.r > perso.g)
    #expect(OKLCH.spaceHues.count == 7)
  }
}

@Suite struct SpaceTests {
  @Test func codableLikeTheMac() throws {
    let json = #"{"id":"s1","name":"Perso","hue":295,"search":"duckduckgo.com"}"#
    let space = try JSONDecoder().decode(Space.self, from: Data(json.utf8))
    #expect(space.name == "Perso" && space.hue == 295)
    #expect(space.searchEngine == .duckDuckGo)
    #expect(Space(name: "x", hue: 1).searchEngine == .google)
  }
}
