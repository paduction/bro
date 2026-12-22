import BroKit
import SwiftUI

/// What each version brought, the newest first: shown once after an update
/// (every version missed since the last one seen), and kept in the
/// settings. Each build sent to TestFlight adds its own: ios-release.sh
/// checks it.
enum News {
  struct Release: Identifiable {
    /// One more than the last one's.
    let number: Int
    /// "2026-12-16".
    let day: String
    let items: [Item]
    var id: Int { number }
  }

  struct Item {
    let icon: String
    let title: String
    let text: String
    /// What a tap shows: an animation, or all of them from the first.
    var tutorial: Tutorial?
    var isTutorials = false
  }

  static let releases: [Release] = [
    Release(number: 6, day: "2026-12-22", items: [
      Item(icon: "arrow.clockwise", title: String(localized: "Tirer pour recharger"),
           text: String(localized: "En haut d’une page, tirez-la vers le bas : elle se recharge.")),
      Item(icon: "arrow.down.to.line", title: String(localized: "Plus de place pour la page"),
           text: String(localized: "La barre s’efface quand vous descendez dans la page, et revient dès que vous remontez.")),
    ]),
    Release(number: 5, day: "2026-12-20", items: [
      Item(icon: "eye", title: String(localized: "L’œil en haut"),
           text: String(localized: "Touchez l’œil, à gauche de « … », pour ne voir que les onglets ouverts du Space.")),
      Item(icon: "arrow.left.arrow.right", title: String(localized: "Changer de Space depuis la barre"),
           text: String(localized: "Dans la vue Onglets, glissez la barre du bas vers la gauche ou la droite."),
           tutorial: .switchSpace),
      Item(icon: "arrow.up", title: String(localized: "Un nouvel onglet depuis la vue Onglets"),
           text: String(localized: "Dans la vue Onglets, tirez la barre du bas vers le haut, comme dans une page.")),
    ]),
    Release(number: 4, day: "2026-12-17", items: [
      Item(icon: "video", title: String(localized: "Appels et messages vocaux"),
           text: String(localized: "Les sites peuvent utiliser la caméra et le micro, si vous l’acceptez.")),
      Item(icon: "location", title: String(localized: "Les cartes vous situent"),
           text: String(localized: "Un site peut demander votre position. Bro vous pose toujours la question d’abord.")),
      Item(icon: "photo", title: String(localized: "Photos et images"),
           text: String(localized: "Prenez une photo pour un site, ou gardez l’image d’une page dans vos photos.")),
    ]),
    Release(number: 3, day: "2026-12-17", items: [
      Item(icon: "globe", title: String(localized: "Les icônes tout de suite"),
           text: String(localized: "L’icône d’un site déjà visité s’affiche dès le départ, au lieu d’une lettre.")),
      Item(icon: "text.bubble", title: String(localized: "Des messages mieux placés"),
           text: String(localized: "Dans la vue Onglets, ils s’affichent au-dessus de la barre et ne cachent plus le nom du Space.")),
      Item(icon: "star", title: String(localized: "Favoris plus nets"),
           text: String(localized: "En glissant un onglet vers la droite, « Favori » reste bien sur une ligne.")),
    ]),
    Release(number: 2, day: "2026-12-16", items: [
      Item(icon: "hand.draw", title: String(localized: "Mini tutos animés"),
           text: String(localized: "Six gestes à découvrir, en quelques secondes chacun. Ils restent dans les Réglages."),
           tutorial: Tutorial.allCases.first, isTutorials: true),
      Item(icon: "arrow.clockwise", title: String(localized: "Le chargement se voit"),
           text: String(localized: "La barre se remplit de la couleur du Space pendant qu’une page se charge.")),
      Item(icon: "plus", title: String(localized: "Onglets plus fluides"),
           text: String(localized: "Plus de saccade à l’ouverture d’un onglet, ni d’écran blanc quand vous en changez."),
           tutorial: .newTab),
      Item(icon: "speaker.wave.2", title: String(localized: "Des sons discrets"),
           text: String(localized: "Ouvrir un onglet ou en changer s’entend, sauf en mode silencieux. À couper dans les Réglages.")),
    ]),
    Release(number: 1, day: "2026-12-16", items: [
      Item(icon: "arrow.up", title: String(localized: "Un nouvel onglet en un geste"),
           text: Tutorial.newTab.text, tutorial: .newTab),
      Item(icon: "globe", title: String(localized: "En français et en anglais"),
           text: String(localized: "Bro suit la langue de votre iPhone.")),
    ]),
  ]

  static let seenKey = "bro.news.seen"
  private static var current: Int { releases[0].number }

  /// Whether this launch is the first since an update with news. A new
  /// install has nothing to compare with: its tour is enough, and the news
  /// counts as seen. `-bro-news` shows it anyway (checking it).
  @MainActor static func isDue() -> Bool {
    if ProcessInfo.processInfo.arguments.contains("-bro-news") { return true }
    guard !DemoData.isRequested else { return false }
    let defaults = UserDefaults.standard
    guard defaults.bool(forKey: Onboarding.seenKey) else {
      markSeen()
      return false
    }
    return defaults.integer(forKey: seenKey) < current
  }

  /// The versions since the last one seen; the newest at least.
  static func unseen() -> [Item] {
    let seen = min(UserDefaults.standard.integer(forKey: seenKey), current - 1)
    return releases.filter { $0.number > seen }.flatMap(\.items)
  }

  static func markSeen() {
    UserDefaults.standard.set(current, forKey: seenKey)
  }

  /// The releases by day, for the settings: two the same day are one.
  static var days: [(day: String, items: [Item])] {
    var days: [(day: String, items: [Item])] = []
    for release in releases {
      if days.last?.day == release.day {
        days[days.count - 1].items += release.items
      } else {
        days.append((release.day, release.items))
      }
    }
    return days
  }

  /// "16 décembre 2026".
  static func label(_ day: String) -> String {
    guard let date = try? Date(day, strategy: .iso8601.year().month().day()) else { return day }
    var style = Date.FormatStyle.dateTime.day().month(.wide).year()
    // The day as written, wherever the phone is.
    style.timeZone = .gmt
    return date.formatted(style)
  }
}

/// After an update: what is new, and the tutorials if they are.
struct NewsSheet: View {
  @Environment(Browser.self) private var browser
  let close: () -> Void
  /// Kept: closing marks them seen.
  @State private var items = News.unseen()
  @State private var listHeight: CGFloat = 250

  var body: some View {
    let space = browser.space
    let hasTutorials = items.contains(where: \.isTutorials)
    BroSheet(onDismiss: close, spacing: 20) {
      VStack(spacing: 6) {
        Text("Quoi de neuf dans Bro")
          .font(.system(size: 26, weight: .bold))
          .tracking(-0.5)
          .lineLimit(1)
          .minimumScaleFactor(0.7)
          // Clear of the close button.
          .padding(.horizontal, 40)
          .accessibilityAddTraits(.isHeader)
        Text("Ce qui a changé depuis la dernière mise à jour.")
          .font(.system(size: 15))
          .foregroundStyle(Theme.fg2)
          .fixedSize(horizontal: false, vertical: true)
      }
      .multilineTextAlignment(.center)
      .frame(maxWidth: .infinity)
      .overlay(alignment: .topTrailing) { CloseButton(action: close) }
      .padding(.top, 8)
      // As high as the list; it scrolls once many versions were missed.
      ScrollView {
        NewsList(items: items)
          .onGeometryChange(for: CGFloat.self) { $0.size.height } action: { listHeight = $0 }
      }
      .scrollBounceBehavior(.basedOnSize)
      .frame(height: min(listHeight, 440))
      VStack(spacing: 8) {
        if hasTutorials {
          DemoButton(label: String(localized: "Voir les mini tutos"), space: space) {
            browser.overlay = .tutorial(Tutorial.allCases[0])
          }
        }
        DemoButton(label: String(localized: "Continuer"), space: space,
                   isMain: !hasTutorials, action: close)
      }
    }
    // Closed, whichever way; an app quit before shows it again.
    .onDisappear { News.markSeen() }
  }
}

/// Settings › Nouveautés.
struct NewsHistory: View {
  var body: some View {
    ForEach(News.days, id: \.day) { day, items in
      SettingsGroup(title: News.label(day)) { NewsList(items: items) }
    }
  }
}

private struct NewsList: View {
  @Environment(Browser.self) private var browser
  let items: [News.Item]

  var body: some View {
    VStack(spacing: 0) {
      ForEach(Array(items.enumerated()), id: \.offset) { i, item in
        if i > 0 { Hairline(inset: 68) }
        if let tutorial = item.tutorial {
          Button {
            withAnimation(.snappy) { browser.overlay = .tutorial(tutorial) }
          } label: {
            row(item)
          }
          .buttonStyle(.pressHighlight)
        } else {
          row(item)
            .accessibilityElement(children: .combine)
        }
      }
    }
    .background(Theme.cell, in: .rect(cornerRadius: 22))
    .clipShape(.rect(cornerRadius: 22))
  }

  private func row(_ item: News.Item) -> some View {
    HStack(spacing: 14) {
      Image(systemName: item.icon)
        .font(.system(size: 18, weight: .semibold))
        .foregroundStyle(Theme.accentText(browser.space))
        .frame(width: 40, height: 40)
        .background(Theme.accent(browser.space).opacity(0.14), in: .rect(cornerRadius: 12))
      VStack(alignment: .leading, spacing: 3) {
        Text(item.title)
          .font(.system(size: 16, weight: .semibold))
          .foregroundStyle(Theme.fg)
        Text(item.text)
          .font(.system(size: 14))
          .foregroundStyle(Theme.fg2)
      }
      .multilineTextAlignment(.leading)
      .fixedSize(horizontal: false, vertical: true)
      .frame(maxWidth: .infinity, alignment: .leading)
      if item.tutorial != nil {
        Image(systemName: "play.circle.fill")
          .font(.system(size: 24))
          .symbolRenderingMode(.hierarchical)
          .foregroundStyle(Theme.accentText(browser.space))
      }
    }
    .padding(.horizontal, 14)
    .padding(.vertical, 13)
    .contentShape(.rect)
  }
}
