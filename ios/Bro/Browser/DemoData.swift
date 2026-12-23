import BroKit
import Foundation

/// Development aid: `-bro-demo` (a launch argument) starts with the
/// prototype's Spaces, folders, favorites and tabs, on real sites, for
/// screenshots and trying the gestures. Replaces the saved state.
/// `-bro-demo-empty` with it: a first start instead, no page yet.
enum DemoData {
  static var isRequested: Bool {
    ProcessInfo.processInfo.arguments.contains("-bro-demo")
  }

  static func state() -> BrowserState {
    if ProcessInfo.processInfo.arguments.contains("-bro-demo-empty") {
      return .firstStart(perso: String(localized: "Perso"), travail: String(localized: "Travail"))
    }
    func site(_ id: String, _ title: String, _ url: String) -> PinnedEntry {
      var entry = PinnedEntry.site(title: title, url: url)
      entry.id = id
      return entry
    }
    func folder(_ id: String, _ title: String, open: Bool,
                _ children: [PinnedEntry]) -> PinnedEntry {
      var entry = PinnedEntry.folder(title: title)
      entry.id = id
      entry.expanded = open
      entry.children = children
      return entry
    }
    var perso = Space(name: "Perso", hue: 295, partition: "")
    perso.pinned = [
      folder("p-fd1", "Voyage à Lisbonne", open: true, [
        site("p-v1", "Vols Paris → Lisbonne", "https://www.skyscanner.fr/"),
        site("p-v2", "Appartement · Alfama", "https://www.airbnb.fr/"),
      ]),
      folder("p-fd2", "Lectures", open: false, [
        site("p-l1", "Le temps long", "https://www.lemonde.fr/"),
        site("p-l2", "Essai sur la lenteur", "https://medium.com/"),
        site("p-l3", "Lettre du dimanche", "https://substack.com/"),
      ]),
      site("p-b", "Banque — comptes", "https://www.revolut.com/"),
      site("p-r", "Recettes de la semaine", "https://www.marmiton.org/"),
    ]
    var travail = Space(name: "Travail", hue: 250)
    travail.pinned = [
      folder("w-fd1", "Sprint 42", open: true, [
        site("w-s1", "Tableau du sprint", "https://linear.app/"),
        site("w-s2", "Spécification — Sync v2", "https://docs.google.com/"),
      ]),
      site("w-sl", "Slack — #bro-core", "https://app.slack.com/"),
      site("w-dc", "Docs — Roadmap T4", "https://docs.google.com/"),
    ]
    var client = Space(name: "Projet client", hue: 155)
    client.pinned = [
      folder("c-fd1", "Maison Verdier", open: true, [
        site("c-m1", "Maquettes v3", "https://www.figma.com/"),
        site("c-m2", "Brief client", "https://docs.google.com/"),
      ]),
      site("c-fa", "Facturation", "https://stripe.com/"),
    ]
    let favorites = [
      Favorite(title: "YouTube", url: "https://www.youtube.com/", size: .big),
      Favorite(title: "Messagerie", url: "https://mail.proton.me/"),
      Favorite(title: "Agenda", url: "https://calendar.proton.me/"),
      Favorite(title: "WhatsApp", url: "https://web.whatsapp.com/"),
      Favorite(title: "Notion", url: "https://www.notion.so/"),
    ]
    func today(_ space: Space, _ title: String, _ url: String) -> TabRecord {
      TabRecord(space: space.id, url: url, title: title)
    }
    // `-bro-demo-tabs N`: N more tabs in each Space (a long list).
    let args = ProcessInfo.processInfo.arguments
    let more = args.firstIndex(of: "-bro-demo-tabs")
      .flatMap { args.indices.contains($0 + 1) ? Int(args[$0 + 1]) : nil } ?? 0
    let sites = ["wikipedia.org", "lemonde.fr", "github.com", "youtube.com",
                 "apple.com", "numerama.com", "medium.com", "notion.so"]
    let extra = [perso, travail, client].flatMap { space in
      (0..<max(more, 0)).map { i in
        today(space, "\(space.name) — page \(i)",
              "https://www.\(sites[i % sites.count])/?p=\(i)")
      }
    }
    let tabs = [
      today(perso, "Apple (France)", "https://www.apple.com/fr/"),
      today(perso, "Numerama", "https://www.numerama.com/"),
      today(perso, "Tesla", "https://www.tesla.com/fr_fr"),
      today(perso, "DJI", "https://www.dji.com/fr"),
      today(travail, "Refonte du cache — GitHub", "https://github.com/"),
      today(travail, "Grafana", "https://grafana.com/"),
      today(client, "Inspirations — moodboard", "https://www.pinterest.com/"),
    ] + extra
    return BrowserState(spaces: [perso, travail, client], favorites: favorites,
                        tabs: tabs, activeSpace: perso.id,
                        shown: [perso.id: tabs[0].id])
  }
}
