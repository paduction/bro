import BroKit
import SwiftUI

/// The mini tutorials: one gesture each, shown in a loop (Demos.swift).
enum Tutorial: String, CaseIterable, Identifiable {
  case switchTab, newTab, addButton, resizeButton, switchSpace, addFavorite

  var id: String { rawValue }

  var title: String {
    switch self {
    case .switchTab: String(localized: "Changer d’onglet")
    case .newTab: String(localized: "Ouvrir un nouvel onglet")
    case .addButton: String(localized: "Ajouter un bouton")
    case .resizeButton: String(localized: "Changer la taille d’un bouton")
    case .switchSpace: String(localized: "Changer de Space")
    case .addFavorite: String(localized: "Mettre un onglet en favori")
    }
  }

  var text: String {
    switch self {
    case .switchTab:
      String(localized: "Sur une page, glissez la barre du bas vers la gauche ou la droite.")
    case .newTab:
      String(localized: "Tirez la barre vers le haut, puis relâchez. Votre page reste ouverte.")
    case .addButton:
      String(localized: "Dans la vue Onglets, gardez le doigt sur un onglet, puis déposez-le sur le + en haut.")
    case .resizeButton:
      String(localized: "Dans la vue Onglets, gardez le doigt sur un bouton, relâchez, puis choisissez sa taille.")
    case .switchSpace:
      String(localized: "Dans la vue Onglets, glissez vers la gauche ou la droite sur les boutons, un titre ou la barre du bas.")
    case .addFavorite:
      String(localized: "Dans la vue Onglets, glissez une ligne vers la droite : l’onglet devient un bouton en haut.")
    }
  }

  var icon: String {
    switch self {
    case .switchTab: "arrow.left.arrow.right"
    case .newTab: "plus"
    case .addButton: "square.grid.2x2"
    case .resizeButton: "arrow.up.left.and.arrow.down.right"
    case .switchSpace: "square.stack"
    case .addFavorite: "star"
    }
  }

  /// The gesture is made in the Tabs view, not on a page.
  var isInTabs: Bool { self != .switchTab && self != .newTab }

  /// From 1.
  var number: Int { Self.allCases.firstIndex(of: self)! + 1 }
  /// Nil for the last one.
  var next: Tutorial? {
    number < Self.allCases.count ? Self.allCases[number] : nil
  }

  @MainActor @ViewBuilder func demo(space: Space, other: Space) -> some View {
    switch self {
    case .switchTab: SwitchTabDemo(space: space)
    case .newTab: PullDemo(space: space)
    case .addButton: AddButtonDemo(space: space)
    case .resizeButton: ResizeButtonDemo(space: space)
    case .switchSpace: SwitchSpaceDemo(space: space, other: other)
    case .addFavorite: AddFavoriteDemo(space: space)
    }
  }
}

/// Settings › Mini tutos.
struct TutorialList: View {
  @Environment(Browser.self) private var browser

  var body: some View {
    SettingsGroup(note: String(localized: "Chaque geste en quelques secondes d’animation.")) {
      ForEach(Tutorial.allCases) { tutorial in
        if tutorial != Tutorial.allCases.first { Hairline(inset: 52) }
        SettingsRow(label: tutorial.title, action: {
          withAnimation(.snappy) { browser.overlay = .tutorial(tutorial) }
        }) {
          Image(systemName: tutorial.icon)
            .font(.system(size: 16, weight: .medium))
            .foregroundStyle(Theme.accentText(browser.space))
            .frame(width: 24)
        } trailing: {
          EmptyView()
        }
      }
    }
  }
}

struct TutorialSheet: View {
  @Environment(Browser.self) private var browser
  let tutorial: Tutorial
  let close: () -> Void

  var body: some View {
    let space = browser.space
    DemoSheet(kicker: String(localized: "\(tutorial.number) sur \(Tutorial.allCases.count)"),
              title: tutorial.title, text: tutorial.text, close: close) {
      tutorial.demo(space: space, other: other)
        .id(tutorial)
    } buttons: {
      HStack(spacing: 10) {
        if let next = tutorial.next {
          DemoButton(label: String(localized: "Suivant"), space: space, isMain: false) {
            browser.overlay = .tutorial(next)
          }
        } else {
          DemoButton(label: String(localized: "Terminer"), space: space, isMain: false,
                     action: close)
        }
        DemoButton(label: String(localized: "Essayer"), space: space, action: tryIt)
      }
    }
  }

  /// The Space the demo goes to: the user's next one, else a made-up one.
  private var other: Space {
    let spaces = browser.spaces
    if spaces.count > 1, let i = spaces.firstIndex(where: { $0.id == browser.space.id }) {
      return spaces[i + 1 < spaces.count ? i + 1 : i - 1]
    }
    return Space(name: String(localized: "Travail"), hue: Space.freeHue(among: spaces))
  }

  /// To where the gesture is made.
  private func tryIt() {
    if tutorial.isInTabs {
      close()
      // Waiting under the tutorials at the first launch.
      browser.search = nil
      browser.screen = .tabs
    } else {
      browser.done()
    }
  }
}

/// A demo playing, its title and text, and buttons.
struct DemoSheet<Demo: View, Buttons: View>: View {
  @Environment(Browser.self) private var browser
  var kicker: String?
  let title: String
  let text: String
  let close: () -> Void
  @ViewBuilder var demo: Demo
  @ViewBuilder var buttons: Buttons

  var body: some View {
    BroSheet(onDismiss: close, spacing: 16) {
      demo
        .frame(height: 330)
        .clipShape(.rect(cornerRadius: 30))
        .overlay(RoundedRectangle(cornerRadius: 30).strokeBorder(Theme.hair, lineWidth: 1))
      VStack(spacing: 8) {
        if let kicker {
          Text(kicker)
            .font(.system(size: 13, weight: .semibold))
            .foregroundStyle(Theme.accentText(browser.space))
        }
        Text(title)
          .font(.system(size: 24, weight: .bold))
          .tracking(-0.4)
          .lineLimit(1)
          .minimumScaleFactor(0.7)
          // Clear of the close button.
          .padding(.horizontal, 40)
          .accessibilityAddTraits(.isHeader)
        Text(text)
          .font(.system(size: 16))
          .foregroundStyle(Theme.fg2)
          .lineSpacing(2)
          // Two lines kept: the sheet stays put from one to the next.
          .frame(minHeight: 42, alignment: .top)
      }
      .multilineTextAlignment(.center)
      .fixedSize(horizontal: false, vertical: true)
      .frame(maxWidth: .infinity)
      .overlay(alignment: .topTrailing) { CloseButton(action: close) }
      .padding(.horizontal, 4)
      .padding(.top, 4)
      buttons
    }
  }
}

struct DemoButton: View {
  let label: String
  let space: Space
  var isMain = true
  let action: () -> Void

  var body: some View {
    Button(action: action) {
      Text(label)
        .font(.system(size: 17, weight: .semibold))
        .foregroundStyle(isMain ? .white : Theme.fg)
        .frame(maxWidth: .infinity, minHeight: 52)
        .background(isMain ? Theme.accent(space) : Theme.field, in: .capsule)
    }
    .buttonStyle(.plain)
  }
}
