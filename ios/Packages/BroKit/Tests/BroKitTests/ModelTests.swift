import Foundation
import Testing

@testable import BroKit

/// The Mac's prefs, as shared/fixtures/mac-spaces.json keeps them.
struct MacFixture: Decodable {
  var spaces: [Space]
  var favorites: [Favorite]

  static func load() throws -> MacFixture {
    let url = URL(fileURLWithPath: #filePath)
      .deletingLastPathComponent()  // BroKitTests
      .appendingPathComponent("../../../../../shared/fixtures/mac-spaces.json")
      .standardized
    return try JSONDecoder().decode(MacFixture.self, from: Data(contentsOf: url))
  }
}

@Suite struct MacFormatTests {
  @Test func readsTheMacsSpaces() throws {
    let mac = try MacFixture.load()
    #expect(mac.spaces.map(\.name) == ["Perso", "Travail"])
    let perso = mac.spaces[0]
    #expect(perso.partition.isEmpty)
    #expect(perso.pinned.count == 2)
    #expect(perso.pinned[0].isFolder && perso.pinned[0].children.count == 2)
    #expect(perso.pinned.find("p3")?.renamed == true)
    #expect(perso.pinned.sites.map(\.id) == ["p2", "p3", "p1"])
    let travail = mac.spaces[1]
    #expect(travail.searchEngine == .duckDuckGo)
    #expect(travail.icon == "briefcase")
    #expect(travail.partition == travail.id)
  }

  @Test func readsTheMacsFavorites() throws {
    let mac = try MacFixture.load()
    #expect(mac.favorites.map(\.size) == [.big, .normal, .wide])
    #expect(mac.favorites[2].space == mac.spaces[1].id)
  }

  @Test func writesTheMacsKeys() throws {
    let mac = try MacFixture.load()
    let data = try JSONEncoder().encode(mac.spaces[0])
    let json = try #require(
      try JSONSerialization.jsonObject(with: data) as? [String: Any])
    #expect(json["own_favorites"] as? Bool == false)
    let pinned = try #require(json["pinned"] as? [[String: Any]])
    #expect(pinned[0]["folder"] as? Bool == true)
    #expect(pinned[1]["url"] as? String == "https://www.revolut.com/")
    #expect(pinned[1]["folder"] == nil)
  }
}

@Suite struct PinnedTreeTests {
  func tree() -> [PinnedEntry] {
    var folder = PinnedEntry.folder(title: "Voyage")
    folder.id = "f"
    var a = PinnedEntry.site(title: "A", url: "https://a.fr")
    a.id = "a"
    var b = PinnedEntry.site(title: "B", url: "https://b.fr")
    b.id = "b"
    folder.children = [a]
    return [folder, b]
  }

  @Test func addInsertTake() {
    var t = tree()
    var c = PinnedEntry.site(title: "C", url: "https://c.fr")
    c.id = "c"
    t.insert(c, next: "a", after: true)
    #expect(t.sites.map(\.id) == ["a", "c", "b"])
    #expect(t.parent(of: "c")?.id == "f")
    let taken = t.take("c")
    #expect(taken?.id == "c" && t.sites.map(\.id) == ["a", "b"])
    t.add(taken!, toFolder: "f")
    #expect(t.find("f")?.children.map(\.id) == ["a", "c"])
    t.add(PinnedEntry.site(title: "D", url: ""), toFolder: "b")  // not a folder
    #expect(t.count == 3)
  }

  @Test func dissolveKeepsTheSites() {
    var t = tree()
    let dissolved = t.dissolve("f")
    #expect(dissolved)
    #expect(t.map(\.id) == ["a", "b"])
  }

  @Test func foldersStopNesting() {
    var t: [PinnedEntry] = []
    var ids: [String] = []
    for level in 0..<4 {
      var folder = PinnedEntry.folder(title: "\(level)")
      folder.id = "f\(level)"
      t.add(folder, toFolder: ids.last)
      ids.append(folder.id)
    }
    // The fourth level would be too deep: it goes to the root.
    #expect(t.depth(of: "f2") == 2)
    #expect(t.depth(of: "f3") == 0)
  }
}

@Suite struct SignInsTests {
  @Test func everySpaceSharesTheActiveOnesWin() {
    var spaces = [
      Space(id: "perso", name: "Perso", hue: 295),
      Space(id: "travail", name: "Travail", hue: 250, partition: "travail"),
      Space(id: "client", name: "Client", hue: 155, partition: "travail"),
      Space(id: "jeux", name: "Jeux", hue: 30, partition: "jeux"),
    ]
    let poured = spaces.shareSignIns(active: "travail")
    #expect(poured == ["jeux", "travail"])
    #expect(spaces.filter { !$0.partition.isEmpty }.isEmpty)
    // Once: nothing left to pour.
    let again = spaces.shareSignIns(active: "travail")
    #expect(again.isEmpty)
  }
}

@Suite struct StateTests {
  @Test func savesAndLoads() throws {
    var state = BrowserState.firstStart(perso: "Perso", travail: "Travail")
    #expect(state.spaces.filter { !$0.partition.isEmpty }.isEmpty)
    let tab = TabRecord(space: state.spaces[0].id, url: "https://a.fr")
    let secret = TabRecord(space: state.spaces[0].id, url: "https://b.fr",
                           isPrivate: true)
    state.tabs = [tab, secret]
    state.shown[state.spaces[0].id] = tab.id
    let url = FileManager.default.temporaryDirectory
      .appendingPathComponent("bro-state-\(UUID()).json")
    defer { try? FileManager.default.removeItem(at: url) }
    try state.save(to: url)
    let loaded = try #require(BrowserState.load(from: url))
    #expect(loaded.tabs.map(\.id) == [tab.id])  // private tabs aren't kept
    #expect(loaded.shown[state.spaces[0].id] == tab.id)
  }

  @Test func repairsWhatPointsNowhere() {
    var state = BrowserState.firstStart(perso: "P", travail: "T")
    state.tabs = [TabRecord(space: "gone", url: "https://a.fr")]
    state.activeSpace = "gone"
    state.shown = ["gone": "x"]
    state.repair()
    #expect(state.tabs.isEmpty && state.shown.isEmpty)
    #expect(state.activeSpace == state.spaces[0].id)
  }

  @Test func freeHue() {
    let spaces = [Space(name: "a", hue: 295), Space(name: "b", hue: 250)]
    #expect(Space.freeHue(among: spaces) == 205)
  }
}

@Suite struct HistoryTests {
  @Test func oneVisitPerAddress() {
    var h = History()
    h.add(url: "https://a.fr", title: "Café de Lisbonne")
    h.add(url: "https://b.fr", title: "B")
    h.add(url: "https://a.fr", title: "")
    #expect(h.visits.map(\.url) == ["https://a.fr", "https://b.fr"])
    #expect(h.visits[0].count == 2 && h.visits[0].title == "Café de Lisbonne")
    h.add(url: "about:blank", title: "")
    #expect(h.visits.count == 2)
  }

  @Test func searchesWithoutAccents() {
    var h = History()
    h.add(url: "https://a.fr", title: "Café de Lisbonne")
    h.add(url: "https://carris.pt", title: "Réseau")
    #expect(h.search("cafe").map(\.url) == ["https://a.fr"])
    #expect(h.search("carris").map(\.url) == ["https://carris.pt"])
    #expect(h.search("  ").isEmpty)
    let title = "Café de Lisbonne"
    let r = SearchText.range(of: "lisb", in: title)
    #expect(r.map { String(title[$0]) } == "Lisb")
  }

  @Test func keepsTheLimit() {
    var h = History()
    h.limit = 3
    for i in 0..<5 { h.add(url: "https://\(i).fr", title: "") }
    #expect(h.visits.map(\.url) == ["https://4.fr", "https://3.fr", "https://2.fr"])
  }
}
