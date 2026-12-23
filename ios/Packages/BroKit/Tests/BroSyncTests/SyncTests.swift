import Foundation
import Testing

@testable import BroKit
@testable import BroSync

@Suite struct OrderKeyTests {
  @Test func keysFitBetween() {
    let a = OrderKey.between(nil, nil)
    let b = OrderKey.between(a, nil)
    let c = OrderKey.between(nil, a)
    let d = OrderKey.between(a, b)
    #expect(c < a && a < d && d < b)
    // Always room, even squeezed many times on the same side.
    var low = a
    for _ in 0..<50 {
      let next = OrderKey.between(low, b)
      #expect(low < next && next < b)
      low = next
    }
    #expect(OrderKey.between("0", "1") > "0")
    #expect(OrderKey.between("0", "1") < "1")
  }

  @Test func aMoveRewritesOneKey() {
    let ids = ["a", "b", "c", "d", "e"]
    let keys = OrderKey.assign(ids, existing: [:])
    #expect(ids.map { keys[$0]! } == ids.map { keys[$0]! }.sorted())
    // "e" to the front: only its key changes.
    let moved = OrderKey.assign(["e", "a", "b", "c", "d"], existing: keys)
    #expect(moved.filter { keys[$0.key] != $0.value }.map(\.key) == ["e"])
    #expect(moved["e"]! < moved["a"]!)
    // A new element in the middle: only its key is new.
    let inserted = OrderKey.assign(["a", "b", "x", "c", "d", "e"], existing: keys)
    #expect(inserted.filter { keys[$0.key] != $0.value }.map(\.key) == ["x"])
    #expect(inserted["b"]! < inserted["x"]! && inserted["x"]! < inserted["c"]!)
  }
}

@Suite struct SyncTests {
  @Test func stateToRecordsAndBack() {
    var replica = SyncReplica(device: "mac")
    let sample = SyncSnapshot.sample()
    replica.record(sample, now: .at(0))
    #expect(replica.recordsToSave.count == 2 + 5 + 2 + 1)
    let back = replica.snapshot(local: sample)
    #expect(back == sample)
  }

  @Test func aSecondDeviceGetsEverything() {
    let cloud = FakeCloud()
    var mac = Device("mac", state: .sample())
    mac.join(cloud, at: .at(0))
    var iphone = Device("iphone")
    iphone.join(cloud, at: .at(1))
    #expect(iphone.state.spaces.map(\.name) == ["Perso", "Travail"])
    #expect(iphone.state.spaces[0].pinned.map(\.id) == ["f1", "p3"])
    #expect(iphone.state.spaces[0].pinned[0].children.map(\.title) == ["Vols", "Appart"])
    #expect(iphone.state.favorites.map(\.title) == ["Gmail", "YouTube"])
    #expect(iphone.state.favorites[0].size == .big)
    #expect(iphone.state.settings == ["adblock": "on"])
    // A Space new here shares the app's sign-ins.
    #expect(iphone.state.spaces[1].partition == "")
  }

  /// The profile a Mac chose for a Space goes to every device, with the
  /// favorites its Spaces share; "" (back to the common one) too.
  @Test func aSpacesProfileGoesEverywhere() {
    let cloud = FakeCloud()
    var mac = Device("mac", state: .sample())
    mac.join(cloud, at: .at(0))
    var iphone = Device("iphone")
    iphone.join(cloud, at: .at(1))
    #expect(iphone.state.spaces[1].profile == nil)
    #expect(iphone.state.spaces[1].favoritesScope == "")

    mac.edit(at: .at(2)) {
      $0.spaces[1].profile = "p1"
      $0.favorites.append(Favorite(title: "Figma", url: "https://figma.com",
                                   space: "profile:p1"))
    }
    mac.sync(cloud)
    iphone.sync(cloud)
    let travail = iphone.state.spaces[1]
    #expect(travail.profile == "p1")
    #expect(iphone.state.favorites.filter { $0.space == travail.favoritesScope }
      .map(\.title) == ["Figma"])

    // A change made on the iPhone leaves it.
    iphone.edit(at: .at(3)) { $0.spaces[1].name = "Bureau" }
    iphone.sync(cloud)
    mac.sync(cloud)
    #expect(mac.state.spaces[1].name == "Bureau")
    #expect(mac.state.spaces[1].profile == "p1")

    mac.edit(at: .at(4)) { $0.spaces[1].profile = "" }
    mac.sync(cloud)
    iphone.sync(cloud)
    #expect(iphone.state.spaces[1].profile == "")
    #expect(iphone.state.spaces[1].favoritesScope == "")
  }

  /// Two devices offline change the same pinned site: one renames it, the
  /// other moves it into a folder. Both changes stay.
  @Test func twoChangesToOneElementBothStay() {
    let cloud = FakeCloud()
    var mac = Device("mac", state: .sample())
    mac.join(cloud, at: .at(0))
    var iphone = Device("iphone")
    iphone.join(cloud, at: .at(1))

    mac.edit(at: .at(2)) { $0.spaces[0].pinned.update("p3") { $0.title = "Ma banque" } }
    iphone.edit(at: .at(3)) {
      let banque = $0.spaces[0].pinned.take("p3")!
      $0.spaces[0].pinned.add(banque, toFolder: "f1")
    }
    mac.sync(cloud)
    iphone.sync(cloud)
    mac.sync(cloud)
    for device in [mac, iphone] {
      let perso = device.state.spaces[0]
      #expect(perso.pinned.map(\.id) == ["f1"])
      #expect(perso.pinned[0].children.map(\.title) == ["Vols", "Appart", "Ma banque"])
    }
  }

  @Test func theLaterChangeOfAFieldWins() {
    let cloud = FakeCloud()
    var mac = Device("mac", state: .sample())
    mac.join(cloud, at: .at(0))
    var iphone = Device("iphone")
    iphone.join(cloud, at: .at(1))
    iphone.edit(at: .at(5)) { $0.spaces[1].name = "Boulot" }
    mac.edit(at: .at(4)) { $0.spaces[1].name = "Job" }
    mac.sync(cloud)
    iphone.sync(cloud)
    mac.sync(cloud)
    #expect(mac.state.spaces[1].name == "Boulot")
    #expect(iphone.state.spaces[1].name == "Boulot")
  }

  @Test func aDeletionWinsOverAChange() {
    let cloud = FakeCloud()
    var mac = Device("mac", state: .sample())
    mac.join(cloud, at: .at(0))
    var iphone = Device("iphone")
    iphone.join(cloud, at: .at(1))
    mac.edit(at: .at(2)) { _ = $0.spaces[0].pinned.take("p3") }
    iphone.edit(at: .at(3)) { $0.spaces[0].pinned.update("p3") { $0.title = "Banque !" } }
    iphone.sync(cloud)
    // The iPhone's change arrives before the Mac's deletion leaves: it
    // doesn't bring the site back, not even for a moment.
    mac.pull(cloud)
    #expect(mac.state.spaces[0].pinned.find("p3") == nil)
    mac.push(cloud)
    mac.sync(cloud)
    iphone.sync(cloud)
    #expect(mac.state.spaces[0].pinned.find("p3") == nil)
    #expect(iphone.state.spaces[0].pinned.find("p3") == nil)
  }

  /// A folder deleted on the Mac while the iPhone puts a site in it comes
  /// back, with that site only.
  @Test func aFolderThatGotANewSiteComesBack() {
    let cloud = FakeCloud()
    var mac = Device("mac", state: .sample())
    mac.join(cloud, at: .at(0))
    var iphone = Device("iphone")
    iphone.join(cloud, at: .at(1))
    mac.edit(at: .at(2)) { _ = $0.spaces[0].pinned.take("f1") }
    iphone.edit(at: .at(3)) {
      $0.spaces[0].pinned.add(.init(id: "p9", title: "Hôtel", url: "https://hotel.pt",
                                    isFolder: false, expanded: true, hue: nil,
                                    renamed: false, children: []), toFolder: "f1")
    }
    mac.sync(cloud)
    iphone.sync(cloud)
    mac.sync(cloud)
    for device in [mac, iphone] {
      let folder = device.state.spaces[0].pinned.find("f1")
      #expect(folder?.children.map(\.id) == ["p9"])
    }
  }

  @Test func twoMovesAtOnceBothHold() {
    let cloud = FakeCloud()
    var mac = Device("mac", state: .sample())
    mac.join(cloud, at: .at(0))
    var iphone = Device("iphone")
    iphone.join(cloud, at: .at(1))
    // Mac: YouTube first. iPhone: a new favorite last.
    mac.edit(at: .at(2)) { $0.favorites.reverse() }
    iphone.edit(at: .at(3)) { $0.favorites.append(Favorite(id: "fav3", title: "Notion", url: "https://notion.so")) }
    mac.sync(cloud)
    iphone.sync(cloud)
    mac.sync(cloud)
    #expect(mac.state.favorites.map(\.title) == ["YouTube", "Gmail", "Notion"])
    #expect(iphone.state.favorites.map(\.title) == ["YouTube", "Gmail", "Notion"])
  }

  /// The iPhone made its own Perso before syncing: it becomes the Mac's,
  /// keeps its sign-ins, and its own sites join the Mac's.
  @Test func theFirstSyncMatchesDuplicates() {
    let cloud = FakeCloud()
    var mac = Device("mac", state: .sample())
    mac.join(cloud, at: .at(0))
    let iphoneState = SyncSnapshot(
      spaces: [
        Space(id: "ip-perso", name: "perso", hue: 25, partition: "", pinned: [
          .init(id: "ip-b", title: "Banque", url: "https://BANQUE.fr/", isFolder: false,
                expanded: true, hue: nil, renamed: false, children: []),
          .init(id: "ip-c", title: "Cinéma", url: "https://cine.fr", isFolder: false,
                expanded: true, hue: nil, renamed: false, children: []),
        ]),
        Space(id: "ip-sport", name: "Sport", hue: 155),
      ],
      favorites: [Favorite(id: "ip-gmail", title: "Mail", url: "https://mail.google.com")],
      settings: ["adblock": "off", "reader.size": "3"])
    var iphone = Device("iphone", state: iphoneState)
    iphone.join(cloud, at: .at(1))
    mac.sync(cloud)

    #expect(iphone.ids["ip-perso"] == "perso")
    #expect(iphone.ids["ip-b"] == "p3")
    #expect(iphone.ids["ip-gmail"] == "fav1")
    for device in [mac, iphone] {
      #expect(device.state.spaces.map(\.name) == ["Perso", "Travail", "Sport"])
      #expect(device.state.spaces[0].pinned.sites.map(\.title) == ["Vols", "Appart", "Banque", "Cinéma"])
      #expect(device.state.favorites.map(\.title) == ["Gmail", "YouTube"])
      // The server's setting stays; the new one joins.
      #expect(device.state.settings == ["adblock": "on", "reader.size": "3"])
    }
    // Perso's sign-ins on the iPhone stay where they were.
    #expect(iphone.state.spaces[0].partition == "")
  }

  /// A new iPhone joins a Mac whose Spaces have other names (imported from
  /// Arc, renamed, or in English): its empty "Perso" and "Travail" are not
  /// added, there or on the Mac; their tabs go to the same kind of Space,
  /// or to the first. A Space of its own, even empty, is added.
  @Test func theFirstSyncDropsUntouchedStartingSpaces() {
    for (names, persoTwin, travailTwin) in [
      (["Maison", "Boulot"], "perso", "perso"),
      (["Personal", "Work"], "perso", "travail"),
    ] {
      let cloud = FakeCloud()
      var macState = SyncSnapshot.sample()
      macState.spaces[0].name = names[0]
      macState.spaces[1].name = names[1]
      var mac = Device("mac", state: macState)
      mac.join(cloud, at: .at(0))
      var iphone = Device("iphone", state: SyncSnapshot(spaces: [
        Space(id: "ip-perso", name: "Perso", hue: 295),
        Space(id: "ip-travail", name: "Travail", hue: 250),
        Space(id: "ip-lecture", name: "Lecture", hue: 30),
      ]))
      iphone.join(cloud, at: .at(1))
      mac.sync(cloud)
      #expect(iphone.ids["ip-perso"] == persoTwin)
      #expect(iphone.ids["ip-travail"] == travailTwin)
      for device in [mac, iphone] {
        #expect(device.state.spaces.map(\.name) == names + ["Lecture"])
      }
    }
  }

  /// A starting Space with something in it is the user's: added.
  @Test func theFirstSyncKeepsAStartingSpaceInUse() {
    let cloud = FakeCloud()
    var macState = SyncSnapshot.sample()
    macState.spaces[0].name = "Maison"
    macState.spaces[1].name = "Boulot"
    var mac = Device("mac", state: macState)
    mac.join(cloud, at: .at(0))
    var iphone = Device("iphone", state: SyncSnapshot(spaces: [
      Space(id: "ip-perso", name: "Perso", hue: 295, pinned: [
        .init(id: "ip-b", title: "Banque", url: "https://banque.fr", isFolder: false,
              expanded: true, hue: nil, renamed: false, children: []),
      ]),
    ]))
    iphone.join(cloud, at: .at(1))
    mac.sync(cloud)
    for device in [mac, iphone] {
      #expect(device.state.spaces.map(\.name) == ["Maison", "Boulot", "Perso"])
    }
  }

  /// The iPhone had the Mac's favorites twice (its own copy and the synced
  /// one): one tile each after its first sync, and its own new site twice
  /// is added once.
  @Test func theFirstSyncAddsNoDuplicateFavorite() {
    let cloud = FakeCloud()
    var mac = Device("mac", state: .sample())
    mac.join(cloud, at: .at(0))
    var iphoneState = SyncSnapshot.sample()
    iphoneState.favorites = [
      Favorite(id: "ip-yt1", title: "YouTube", url: "https://youtube.com/"),
      Favorite(id: "ip-yt2", title: "YouTube", url: "https://youtube.com"),
      Favorite(id: "ip-n1", title: "Notion", url: "https://notion.so"),
      Favorite(id: "ip-n2", title: "Notion", url: "https://notion.so/"),
    ]
    var iphone = Device("iphone", state: iphoneState)
    iphone.join(cloud, at: .at(1))
    mac.sync(cloud)

    #expect(iphone.ids["ip-yt1"] == "fav2")
    #expect(iphone.ids["ip-yt2"] == "fav2")
    for device in [mac, iphone] {
      #expect(device.state.favorites.map(\.title) == ["Gmail", "YouTube", "Notion"])
    }
  }

  /// The Mac's Space intensity travels to another Mac.
  @Test func intensityGoesMacToMac() {
    let cloud = FakeCloud()
    var state = SyncSnapshot.sample()
    state.spaces[0].intensity = 2
    state.spaces[0].theme = 8_650_988
    var mac = Device("mac", state: state)
    mac.join(cloud, at: .at(0))
    var other = Device("mac2")
    other.join(cloud, at: .at(1))
    #expect(other.state.spaces[0].intensity == 2)
    #expect(other.state.spaces[0].theme == 8_650_988)
  }

  /// A Mac joining after the iPhone keeps its Spaces' intensity (iCloud has
  /// none yet), and sends it.
  @Test func aMacJoiningKeepsItsIntensity() {
    let cloud = FakeCloud()
    var iphone = Device("iphone", state: .sample())
    iphone.join(cloud, at: .at(0))
    var macState = SyncSnapshot.sample()
    macState.spaces[0].id = "mac-perso"
    macState.spaces[0].intensity = 2
    var mac = Device("mac", state: macState)
    mac.join(cloud, at: .at(1))
    #expect(mac.state.spaces[0].id == "perso")
    #expect(mac.state.spaces[0].intensity == 2)
    #expect(cloud.stored["space.perso"]?["intensity"] == .int(2))
  }

  /// A field only the Mac knows (a Space's intensity) survives the iPhone's
  /// changes.
  @Test func fieldsOfTheOtherAppStay() {
    let cloud = FakeCloud()
    var mac = Device("mac", state: .sample())
    mac.join(cloud, at: .at(0))
    var perso = cloud.stored["space.perso"]!
    perso.fields["intensity"] = .int(2)
    perso.stamps["intensity"] = Stamp(date: .at(1), device: "mac")
    cloud.inject(perso)
    var iphone = Device("iphone")
    iphone.join(cloud, at: .at(2))
    iphone.edit(at: .at(3)) { $0.spaces[0].name = "Maison" }
    iphone.sync(cloud)
    #expect(cloud.stored["space.perso"]?["intensity"] == .int(2))
    #expect(cloud.stored["space.perso"]?["name"] == .string("Maison"))
  }

  /// A pinned site whose Space hasn't arrived can't be shown; it isn't
  /// deleted for that.
  @Test func whatCantBeShownIsntDeleted() {
    let cloud = FakeCloud()
    var iphone = Device("iphone", state: .sample())
    iphone.join(cloud, at: .at(0))
    cloud.inject(SyncRecord(type: .pinned, key: "lost", fields: [
      "space": .string("later"), "parent": .string(""), "isFolder": .bool(false),
      "title": .string("Perdu"), "url": .string("https://perdu.fr"),
      "renamed": .bool(false), "hue": .null, "order": .string("V"),
    ], stamps: ["title": Stamp(date: .at(1), device: "mac")]))
    iphone.sync(cloud)
    iphone.edit(at: .at(2)) { $0.spaces[0].name = "Maison" }
    iphone.sync(cloud)
    #expect(cloud.stored["pinned.lost"] != nil)
  }

  @Test func eachDeviceSeesTheOthersTabs() {
    let cloud = FakeCloud()
    var mac = Device("mac", state: .sample())
    mac.join(cloud, at: .at(0))
    var iphone = Device("iphone")
    iphone.join(cloud, at: .at(1))
    mac.replica.record(mac.state, tabs: DeviceTabs(
      device: "mac", name: "MacBook de David", kind: .mac,
      tabs: [.init(url: "https://bro.app", title: "Bro", space: "perso")],
      updated: .at(2)), now: .at(2))
    mac.sync(cloud)
    iphone.sync(cloud)
    #expect(iphone.replica.otherDevices.map(\.name) == ["MacBook de David"])
    #expect(iphone.replica.otherDevices.first?.tabs.map(\.title) == ["Bro"])
    #expect(mac.replica.otherDevices.isEmpty)
  }

  /// The same open tabs aren't sent again because time passed.
  @Test func unchangedTabsAreNotSentAgain() {
    let cloud = FakeCloud()
    var mac = Device("mac", state: .sample())
    mac.join(cloud, at: .at(0))
    let tabs = [DeviceTabs.Tab(url: "https://bro.app", title: "Bro", space: "perso")]
    mac.replica.record(mac.state, tabs: DeviceTabs(device: "mac", name: "Mac", kind: .mac,
                                                   tabs: tabs, updated: .at(1)), now: .at(1))
    mac.sync(cloud)
    mac.replica.record(mac.state, tabs: DeviceTabs(device: "mac", name: "Mac", kind: .mac,
                                                   tabs: tabs, updated: .at(9)), now: .at(9))
    #expect(mac.replica.recordsToSave.map(\.name) == [])
  }

  /// A tab sent to the Mac opens there once, and its record goes.
  @Test func aSentTabArrivesOnce() {
    let cloud = FakeCloud()
    var mac = Device("mac", state: .sample())
    mac.join(cloud, at: .at(0))
    var iphone = Device("iphone")
    iphone.join(cloud, at: .at(1))
    iphone.replica.sendTab(url: "https://lemonde.fr", title: "Le Monde", to: "mac",
                           from: "iPhone", now: .at(2))
    iphone.sync(cloud)
    #expect(iphone.replica.takeReceivedTabs().isEmpty)
    mac.sync(cloud)
    let received = mac.replica.takeReceivedTabs()
    #expect(received.map(\.title) == ["Le Monde"] && received.first?.from == "iPhone")
    mac.push(cloud)
    mac.sync(cloud)
    #expect(mac.replica.takeReceivedTabs().isEmpty)
    #expect(!cloud.stored.keys.contains { $0.hasPrefix("sent.") })
  }

  @Test func historySyncsAndClearsEverywhere() {
    let cloud = FakeCloud()
    let now = Date.now
    var mac = Device("mac", state: .sample())
    mac.join(cloud, at: now)
    var iphone = Device("iphone")
    iphone.join(cloud, at: now)
    mac.edit(at: now) {
      $0.visits = [
        Visit(url: "https://lemonde.fr", title: "Le Monde", date: now.addingTimeInterval(-3600)),
        // Too old to sync.
        Visit(url: "https://vieux.fr", title: "Vieux", date: now.addingTimeInterval(-200 * 86_400)),
      ]
    }
    mac.sync(cloud)
    iphone.sync(cloud)
    #expect(iphone.state.visits.map(\.title) == ["Le Monde"])
    iphone.replica.clearHistory()
    iphone.push(cloud)
    mac.sync(cloud)
    #expect(mac.state.visits.isEmpty)
  }

  @Test func nothingIsSentTwice() {
    let cloud = FakeCloud()
    var mac = Device("mac", state: .sample())
    mac.join(cloud, at: .at(0))
    #expect(mac.replica.recordsToSave.isEmpty)
    mac.replica.record(mac.state, now: .at(1))
    #expect(mac.replica.recordsToSave.isEmpty)
    mac.sync(cloud)
    #expect(mac.replica.recordsToSave.isEmpty)
    #expect(mac.replica.pendingDeletes.isEmpty)
  }
}

@Suite struct CloudRecordTests {
  /// A record goes to CloudKit and back unchanged; the server's version
  /// (system fields) travels with it.
  @Test @MainActor func recordsGoToCloudKitAndBack() throws {
    let record = SyncRecord(type: .pinned, key: "p1", fields: [
      "title": .string("Vols"), "hue": .null, "isFolder": .bool(false),
      "count": .int(3), "lastVisit": .date(.at(4)),
    ], stamps: ["title": Stamp(date: .at(2), device: "mac")])
    let ck = CloudSync.ckRecord(record)
    #expect(ck.recordType == "Pinned")
    #expect(ck.recordID.recordName == "pinned.p1")
    #expect(ck.recordID.zoneID.zoneName == "Bro")
    let back = try #require(CloudSync.syncRecord(ck))
    #expect(back.name == record.name && back.type == .pinned && back.key == "p1")
    #expect(back.fields == record.fields)
    #expect(back.stamps == record.stamps)
    // Sent again from its tag: the same CloudKit record.
    let again = CloudSync.ckRecord(back)
    #expect(again.recordID == ck.recordID && again.recordType == ck.recordType)
  }
}

/// Offline for long (docs/SYNC.md S8): CloudKit forgot this device's place
/// in the changes, the whole zone comes again, without its deletions.
@Suite struct LongOfflineTests {
  @Test func whatVanishedWasDeleted() {
    let cloud = FakeCloud()
    var mac = Device("mac", state: .sample())
    mac.join(cloud, at: .at(0))
    var iphone = Device("iphone")
    iphone.join(cloud, at: .at(1))

    // Away: the Mac deletes a site and a favorite, renames a Space.
    mac.edit(at: .at(2)) { state in
      _ = state.spaces[0].pinned.take("p3")
      state.favorites.removeAll { $0.id == "fav2" }
      state.spaces[1].name = "Boulot"
    }
    mac.push(cloud)
    // Meanwhile on the iPhone, offline: a new site, not on the server yet.
    iphone.edit(at: .at(3)) { state in
      state.spaces[1].pinned.append(PinnedEntry(
        id: "new", title: "Nouveau", url: "https://nouveau.fr", isFolder: false,
        expanded: true, hue: nil, renamed: false, children: []))
    }

    // Back: everything from the start.
    let onServer = iphone.replica.onServer
    let all = cloud.changes(since: 0)
    let deleted = SyncReplica.deleted(whileAway: onServer, saved: all.saved)
    #expect(deleted == ["favorite.fav2", "pinned.p3"])
    iphone.replica.receive(saved: all.saved, deleted: deleted)
    iphone.state = iphone.replica.snapshot(local: iphone.state)
    iphone.token = all.token
    iphone.push(cloud)

    #expect(iphone.state.spaces[0].pinned.map(\.id) == ["f1"])
    #expect(iphone.state.favorites.map(\.id) == ["fav1"])
    #expect(iphone.state.spaces[1].name == "Boulot")
    #expect(iphone.state.spaces[1].pinned.map(\.id) == ["p4", "new"])
    mac.pull(cloud)
    #expect(mac.state.spaces[1].pinned.map(\.id) == ["p4", "new"])
  }
}

/// A very big account (docs/SYNC.md S8): 1 000 pinned sites, 3 000 pages
/// of history. The first syncs and a change stay quick, and a change sends
/// one record, not the account.
@Suite struct BigAccountTests {
  static func big(prefix: String, sites: Int, visits: Int) -> SyncSnapshot {
    var pinned: [PinnedEntry] = []
    for folder in 0..<(sites / 20) {
      pinned.append(PinnedEntry(
        id: "\(prefix)f\(folder)", title: "Dossier \(folder)", url: "", isFolder: true,
        expanded: false, hue: nil, renamed: false,
        children: (0..<19).map { site in
          PinnedEntry(id: "\(prefix)p\(folder)-\(site)", title: "Site \(folder)-\(site)",
                      url: "https://site\(folder)-\(site).fr", isFolder: false,
                      expanded: true, hue: nil, renamed: false, children: [])
        }))
    }
    let history = (0..<visits).map {
      Visit(url: "https://page\($0).fr/", title: "Page \($0)", date: .at(-$0))
    }
    return SyncSnapshot(
      spaces: [Space(id: "\(prefix)perso", name: "Perso", hue: 295, partition: "",
                     pinned: pinned)],
      favorites: (0..<100).map {
        Favorite(id: "\(prefix)fav\($0)", title: "Favori \($0)", url: "https://fav\($0).fr")
      },
      visits: history)
  }

  @Test func staysQuick() {
    let clock = ContinuousClock()
    let cloud = FakeCloud()
    var mac = Device("mac", state: Self.big(prefix: "m", sites: 1000, visits: 3000))
    let macJoin = clock.measure { mac.join(cloud, at: .at(0)) }
    #expect(cloud.stored.count == 1 + 1000 + 100 + 3000)

    // The iPhone has the same sites (other ids) and its own history.
    var iphone = Device("iphone", state: Self.big(prefix: "i", sites: 1000, visits: 500))
    let iphoneJoin = clock.measure { iphone.join(cloud, at: .at(1)) }
    #expect(iphone.state.spaces.count == 1)
    #expect(iphone.state.spaces[0].pinned.allEntries.count == 1000)
    #expect(iphone.state.favorites.count == 100)

    // A site moved to the top: one record goes.
    let before = cloud.changes(since: 0).token
    let move = clock.measure {
      iphone.edit(at: .at(2)) { state in
        let site = state.spaces[0].pinned[3].children.removeLast()
        state.spaces[0].pinned.insert(site, at: 0)
      }
      iphone.push(cloud)
    }
    #expect(cloud.changes(since: before).saved.count == 1)
    let macPull = clock.measure { mac.pull(cloud) }
    #expect(mac.state.spaces[0].pinned[0].title == "Site 3-18")

    print("gros compte : Mac \(macJoin), iPhone \(iphoneJoin), déplacement \(move), "
      + "réception \(macPull)")
    for duration in [macJoin, iphoneJoin] { #expect(duration < .seconds(5)) }
    for duration in [move, macPull] { #expect(duration < .seconds(1)) }
  }
}
