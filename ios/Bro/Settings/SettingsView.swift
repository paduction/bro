import BroKit
import BroSync
import SwiftUI

/// The settings (the prototype's): default browser, Spaces, blocker,
/// freezing, sync, appearance, about.
struct SettingsView: View {
  @Environment(Browser.self) private var browser
  /// Came from the Tabs view's menu straight to a page (its back goes to
  /// the tabs).
  @State private var cameFromRoot = false

  var body: some View {
    let page = browser.settingsPage
    let accent = Theme.accentText(browser.space)
    VStack(spacing: 0) {
      ZStack {
        Text(title(page)).font(.system(size: 17, weight: .semibold))
        HStack {
          Button {
            if page != .root, cameFromRoot {
              withAnimation(.snappy) { browser.settingsPage = .root }
            } else {
              browser.screen = .tabs
            }
          } label: {
            HStack(spacing: 2) {
              Image(systemName: "chevron.left").font(.system(size: 17, weight: .semibold))
              Text(page != .root && cameFromRoot ? String(localized: "Réglages")
                   : String(localized: "Onglets"))
                .font(.system(size: 17))
            }
            .foregroundStyle(accent)
            .frame(height: 44)
          }
          Spacer()
        }
      }
      .padding(.horizontal, 10)
      .frame(height: 48)
      ScrollView {
        VStack(spacing: 28) {
          switch page {
          case .root: RootSettings { open($0) }
          case .tutorials: TutorialList()
          case .news: NewsHistory()
          case .spaces: SpacesSettings()
          case .appearance: AppearanceSettings()
          case .about: AboutSettings()
          case .freezing: FreezingSettings()
          case .sync: SyncSettings()
          }
        }
        .padding(.horizontal, 16)
        .padding(.top, 12)
        .padding(.bottom, 60)
      }
      .scrollIndicators(.hidden)
    }
    .background(Theme.group.ignoresSafeArea())
    .onAppear { cameFromRoot = browser.settingsPage == .root }
  }

  private func open(_ page: Browser.SettingsPage) {
    cameFromRoot = true
    withAnimation(.snappy) { browser.settingsPage = page }
  }

  private func title(_ page: Browser.SettingsPage) -> String {
    switch page {
    case .root: String(localized: "Réglages")
    case .tutorials: String(localized: "Mini tutos")
    case .news: String(localized: "Nouveautés")
    case .spaces: String(localized: "Spaces")
    case .appearance: String(localized: "Apparence")
    case .about: String(localized: "À propos")
    case .freezing: String(localized: "Gel des onglets")
    case .sync: String(localized: "Synchronisation")
    }
  }
}

/// A group of settings: an optional title above, a note below.
struct SettingsGroup<Content: View>: View {
  var title: String?
  var note: String?
  @ViewBuilder var content: Content

  var body: some View {
    VStack(alignment: .leading, spacing: 8) {
      if let title {
        Text(title)
          .font(.system(size: 13, weight: .medium))
          .tracking(0.4)
          .textCase(.uppercase)
          .foregroundStyle(Theme.fg2)
          .padding(.horizontal, 16)
      }
      VStack(spacing: 0) { content }
        .background(Theme.cell, in: .rect(cornerRadius: 22))
        .clipShape(.rect(cornerRadius: 22))
      if let note {
        Text(note)
          .font(.system(size: 13))
          .lineSpacing(2)
          .foregroundStyle(Theme.fg2)
          .padding(.horizontal, 16)
      }
    }
  }
}

/// A row: a label, a value, a chevron (or a switch, a check).
struct SettingsRow<Leading: View, Trailing: View>: View {
  let label: String
  var value: String = ""
  var color: Color = Theme.fg
  var chevron = true
  var action: (() -> Void)?
  @ViewBuilder var leading: Leading
  @ViewBuilder var trailing: Trailing

  var body: some View {
    let row = HStack(spacing: 12) {
      leading
      Text(label)
        .font(.system(size: 16))
        .foregroundStyle(color)
        .lineLimit(1)
        .frame(maxWidth: .infinity, alignment: .leading)
      if !value.isEmpty {
        Text(value).font(.system(size: 16)).foregroundStyle(Theme.fg2).monospacedDigit()
      }
      trailing
      if chevron {
        Image(systemName: "chevron.right")
          .font(.system(size: 13, weight: .semibold))
          .foregroundStyle(Theme.fg3)
      }
    }
    .padding(.horizontal, 16)
    .frame(minHeight: 50)
    .contentShape(.rect)
    if let action {
      Button(action: action) { row }.buttonStyle(.pressHighlight)
    } else {
      row
    }
  }
}

extension SettingsRow where Leading == EmptyView, Trailing == EmptyView {
  init(label: String, value: String = "", color: Color = Theme.fg,
       chevron: Bool = true, action: (() -> Void)? = nil) {
    self.init(label: label, value: value, color: color, chevron: chevron,
              action: action, leading: { EmptyView() }, trailing: { EmptyView() })
  }
}

/// iOS's switch, in the prototype's green.
struct SettingsSwitch: View {
  let on: Bool

  var body: some View {
    Capsule()
      .fill(on ? Color(OKLCH(0.66, 0.17, 150)) : Theme.field)
      .frame(width: 52, height: 32)
      .overlay(alignment: on ? .trailing : .leading) {
        Circle().fill(.white).frame(width: 28, height: 28)
          .shadow(color: .black.opacity(0.2), radius: 1.5, y: 1)
          .padding(2)
      }
      .animation(.timingCurve(0.2, 0, 0, 1, duration: 0.18), value: on)
  }
}

private struct RootSettings: View {
  @Environment(Browser.self) private var browser
  let open: (Browser.SettingsPage) -> Void
  @State private var isDefault: Bool?

  /// Whether Apple lets Bro be the default browser. It takes an entitlement
  /// it grants on request (com.apple.developer.web-browser, docs/IOS.md):
  /// without it, iOS does not offer Bro, and the row would lead nowhere.
  /// True once it is in Bro.entitlements.
  private static let canBeDefault = false

  var body: some View {
    let blocker = browser.blocker
    if Self.canBeDefault {
      SettingsGroup(note: String(localized: "Les liens ouverts depuis Mail, Messages et les autres apps s’ouvrent dans Bro.")) {
        SettingsRow(label: String(localized: "Navigateur par défaut"),
                    value: isDefault == true ? "Bro" : isDefault == false
                      ? String(localized: "Choisir") : "") {
          if let url = URL(string: UIApplication.openDefaultApplicationsSettingsURLString) {
            UIApplication.shared.open(url)
          }
        }
      }
      .task {
        isDefault = try? UIApplication.shared.isDefault(.webBrowser)
      }
    }
    SettingsGroup(title: String(localized: "Navigation")) {
      SettingsRow(label: String(localized: "Spaces"), value: "\(browser.spaces.count)") {
        open(.spaces)
      }
      Hairline(inset: 16)
      SettingsRow(label: String(localized: "Anti-pub et traqueurs"), chevron: false,
                  action: { blocker.isEnabled.toggle() }) {
        EmptyView()
      } trailing: {
        SettingsSwitch(on: blocker.isEnabled)
      }
      Hairline(inset: 16)
      SettingsRow(label: String(localized: "Gel des onglets"),
                  value: FreezingSettings.label(browser.freezeMinutes)) {
        open(.freezing)
      }
      Hairline(inset: 16)
      SettingsRow(label: String(localized: "Synchronisation iCloud"),
                  value: SyncSettings.label(browser.cloud)) {
        open(.sync)
      }
      Hairline(inset: 16)
      SettingsRow(label: String(localized: "Apparence"),
                  value: AppearanceSettings.label(browser.appearance)) {
        open(.appearance)
      }
      Hairline(inset: 16)
      SettingsRow(label: String(localized: "Sons des gestes"), chevron: false,
                  action: {
                    browser.gestureSounds.toggle()
                    // What it sounds like.
                    Sounds.open.play()
                  }) {
        EmptyView()
      } trailing: {
        SettingsSwitch(on: browser.gestureSounds)
      }
    }
    SettingsGroup(title: String(localized: "Confidentialité")) {
      SettingsRow(label: String(localized: "Effacer l’historique"),
                  color: Theme.danger, chevron: false) {
        browser.clearHistory()
      }
    }
    SettingsGroup {
      SettingsRow(label: String(localized: "Nouveautés")) {
        open(.news)
      }
      Hairline(inset: 16)
      SettingsRow(label: String(localized: "Mini tutos")) {
        open(.tutorials)
      }
      Hairline(inset: 16)
      SettingsRow(label: String(localized: "Revoir la visite")) {
        browser.showOnboarding = true
      }
      Hairline(inset: 16)
      SettingsRow(label: String(localized: "À propos de Bro"), value: Self.version) {
        open(.about)
      }
    }
  }

  static var version: String {
    Bundle.main.object(forInfoDictionaryKey: "CFBundleShortVersionString") as? String ?? ""
  }
}

/// The Spaces: rename and color (a tap), order (≡), a new one.
private struct SpacesSettings: View {
  @Environment(Browser.self) private var browser
  @State private var dragging: (index: Int, dy: CGFloat)?
  static let rowHeight: CGFloat = 50

  var body: some View {
    let count = browser.spaces.count
    let target = dragging.map {
      max(0, min(count - 1, $0.index + Int(($0.dy / Self.rowHeight).rounded())))
    }
    SettingsGroup(
      title: String(localized: "Spaces"),
      note: String(localized: "Touchez un Space pour le renommer ou changer sa couleur. Faites glisser ≡ pour changer l’ordre. Dans la vue Onglets, glissez l’écran vers la gauche ou la droite pour changer de Space.")
    ) {
      ForEach(Array(browser.spaces.enumerated()), id: \.element.id) { i, space in
        let me = dragging?.index == i
        let shift: CGFloat = {
          guard let dragging, let target, !me else { return 0 }
          if dragging.index < i, i <= target { return -Self.rowHeight }
          if target <= i, i < dragging.index { return Self.rowHeight }
          return 0
        }()
        VStack(spacing: 0) {
          if i > 0 { Hairline(inset: 16) }
          SettingsRow(label: space.name,
                      value: String(localized: "\(browser.pages(in: space.id).count) onglets"),
                      chevron: false,
                      action: { browser.overlay = .spaceEditor(space.id) }) {
            Circle().fill(Theme.accent(space)).frame(width: 12, height: 12)
          } trailing: {
            Image(systemName: "line.3.horizontal")
              .font(.system(size: 16))
              .foregroundStyle(Theme.fg3)
              .frame(width: 40, height: 48)
              .contentShape(.rect)
              .padding(.trailing, -10)
              .gesture(DragGesture(minimumDistance: 2, coordinateSpace: .global)
                .onChanged { value in
                  let limit = CGFloat(count - 1 - i) * Self.rowHeight + 20
                  dragging = (i, max(-CGFloat(i) * Self.rowHeight - 20,
                                     min(limit, value.translation.height)))
                }
                .onEnded { _ in
                  if let target, target != i {
                    browser.moveSpace(from: i, to: target)
                  }
                  dragging = nil
                })
          }
        }
        .background(Theme.cell, in: .rect)
        .offset(y: me ? dragging!.dy : shift)
        .zIndex(me ? 1 : 0)
        .shadow(color: me ? .black.opacity(0.18) : .clear, radius: 15, y: 10)
        .animation(me ? nil : .timingCurve(0.2, 0, 0, 1, duration: 0.2), value: shift)
      }
    }
    SettingsGroup {
      SettingsRow(label: String(localized: "Nouveau Space"),
                  color: Theme.accentText(browser.space), chevron: false,
                  action: { browser.overlay = .spaceEditor(nil) }) {
        Image(systemName: "plus.circle.fill")
          .foregroundStyle(Theme.accentText(browser.space))
      } trailing: {
        EmptyView()
      }
    }
  }
}

/// iCloud sync with the Mac: on or off, where it stands, the other devices,
/// deleting Bro's data from iCloud.
private struct SyncSettings: View {
  @Environment(Browser.self) private var browser
  @State private var confirmDelete = false

  static func label(_ cloud: CloudSync?) -> String {
    guard let cloud else { return String(localized: "Désactivée") }
    return switch cloud.status {
    case .noAccount: String(localized: "Pas de compte")
    case .full: String(localized: "iCloud plein")
    case .failed: String(localized: "Erreur")
    default: String(localized: "Activée")
    }
  }

  var body: some View {
    let cloud = browser.cloud
    SettingsGroup(note: String(localized: "Spaces, épinglés, favoris, historique et sites sans anti-pub sont les mêmes sur tous vos appareils connectés au même compte iCloud. Ils restent dans votre iCloud : Bro n’y a pas accès.")) {
      SettingsRow(label: String(localized: "Synchroniser avec iCloud"), chevron: false,
                  action: { browser.setSyncEnabled(cloud == nil) }) {
        EmptyView()
      } trailing: {
        SettingsSwitch(on: cloud != nil)
      }
      if let cloud {
        Hairline(inset: 16)
        SettingsRow(label: String(localized: "État"), value: Self.status(cloud.status),
                    chevron: false)
      }
    }
    if let cloud, !cloud.otherDevices.isEmpty {
      SettingsGroup(title: String(localized: "Appareils")) {
        ForEach(Array(cloud.otherDevices.enumerated()), id: \.element.device) { i, device in
          if i > 0 { Hairline(inset: 16) }
          SettingsRow(label: device.name,
                      value: String(localized: "\(device.tabs.count) onglets"),
                      chevron: false)
        }
      }
    }
    // Without an account, nothing to erase.
    if let cloud, cloud.status != .noAccount {
      SettingsGroup(note: String(localized: "Efface les données de Bro de votre iCloud et arrête la synchronisation sur tous vos appareils. Rien n’est effacé des appareils.")) {
        SettingsRow(label: String(localized: "Effacer les données de Bro dans iCloud"),
                    color: Theme.danger, chevron: false) {
          confirmDelete = true
        }
      }
      .confirmationDialog(String(localized: "Effacer les données de Bro dans iCloud ?"),
                          isPresented: $confirmDelete, titleVisibility: .visible) {
        Button(String(localized: "Effacer"), role: .destructive) {
          Task { await browser.deleteCloudData() }
        }
      } message: {
        Text("La synchronisation s’arrête sur tous vos appareils. Rallumée, elle renvoie ce qu’a l’appareil.")
      }
    }
  }

  static func status(_ status: CloudSync.Status) -> String {
    switch status {
    case .starting: String(localized: "Démarrage…")
    case .syncing: String(localized: "Synchronisation…")
    case .upToDate(let date):
      String(localized: "À jour, \(date.formatted(date: .omitted, time: .shortened))")
    case .noAccount: String(localized: "Aucun compte iCloud")
    case .full: String(localized: "iCloud plein")
    case .failed(let message): message
    case .erased: String(localized: "Effacée d’iCloud")
    }
  }
}

/// Automatique, Clair, Sombre.
private struct AppearanceSettings: View {
  @Environment(Browser.self) private var browser
  @Environment(\.colorScheme) private var scheme

  static func label(_ mode: Browser.Appearance) -> String {
    switch mode {
    case .automatic: String(localized: "Automatique")
    case .light: String(localized: "Clair")
    case .dark: String(localized: "Sombre")
    }
  }

  var body: some View {
    let system = browser.appearance == .automatic ? scheme : nil
    SettingsGroup(note: String(localized: "Automatique suit l’apparence d’iOS (actuellement : \(system == .dark ? String(localized: "sombre") : String(localized: "claire")))."))
    {
      ForEach(Array(Browser.Appearance.allCases.enumerated()), id: \.element) { i, mode in
        if i > 0 { Hairline(inset: 16) }
        SettingsRow(label: Self.label(mode),
                    value: mode == .automatic ? String(localized: "Suit iOS") : "",
                    chevron: false, action: { browser.appearance = mode }) {
          EmptyView()
        } trailing: {
          if browser.appearance == mode {
            Image(systemName: "checkmark")
              .font(.system(size: 15, weight: .semibold))
              .foregroundStyle(Theme.accentText(browser.space))
          }
        }
      }
    }
  }
}

/// After how long a tab left alone sleeps.
private struct FreezingSettings: View {
  @Environment(Browser.self) private var browser
  static let choices = [10, 20, 60, 0]

  static func label(_ minutes: Int) -> String {
    switch minutes {
    case 0: String(localized: "Jamais")
    case 60: String(localized: "Après 1 h")
    default: String(localized: "Après \(minutes) min")
    }
  }

  var body: some View {
    SettingsGroup(note: String(localized: "Un onglet gelé ne prend plus de mémoire ni de batterie. Il revient où vous l’aviez laissé quand vous le rouvrez. L’onglet affiché et celui qui joue un son ne sont jamais gelés."))
    {
      ForEach(Array(Self.choices.enumerated()), id: \.element) { i, minutes in
        if i > 0 { Hairline(inset: 16) }
        SettingsRow(label: Self.label(minutes), chevron: false,
                    action: { browser.setFreezeMinutes(minutes) }) {
          EmptyView()
        } trailing: {
          if browser.freezeMinutes == minutes {
            Image(systemName: "checkmark")
              .font(.system(size: 15, weight: .semibold))
              .foregroundStyle(Theme.accentText(browser.space))
          }
        }
      }
    }
  }
}

/// The logo, the version (a tap copies it), the links.
private struct AboutSettings: View {
  @Environment(Browser.self) private var browser
  @State private var copied = false

  var body: some View {
    let version = RootSettings.version
    let build = Bundle.main.object(forInfoDictionaryKey: "CFBundleVersion") as? String ?? ""
    VStack(spacing: 6) {
      Image("BroGlyph")
        .resizable()
        .aspectRatio(contentMode: .fit)
        .frame(width: 68)
        .padding(.bottom, 10)
      Text("Bro").font(.system(size: 22, weight: .bold))
      Button {
        UIPasteboard.general.string = "Bro \(version) (\(build), iOS)"
        copied = true
        Task {
          try? await Task.sleep(for: .seconds(1.6))
          copied = false
        }
      } label: {
        Text(copied ? String(localized: "Copié dans le presse-papiers")
             : String(localized: "Version \(version) (\(build))"))
          .font(.system(size: 14))
          .foregroundStyle(Theme.fg2)
          .monospacedDigit()
      }
    }
    .padding(.top, 12)
    SettingsGroup {
      SettingsRow(label: String(localized: "Nouveautés")) {
        withAnimation(.snappy) { browser.settingsPage = .news }
      }
    }
    SettingsGroup(note: String(localized: "Licences open source : adblock-rust (MPL 2.0), EasyList, EasyPrivacy et Liste FR (CC BY-SA 3.0), Sora (OFL).")) {
      SettingsRow(label: String(localized: "Politique de confidentialité")) {
        open("privacy/")
      }
    }
    SettingsGroup(note: String(localized: "© 2026 Bro. Tous droits réservés.")) {
      SettingsRow(label: String(localized: "Nous contacter")) {
        open("contact/")
      }
    }
  }

  /// A page of Bro's site, in the app's language.
  private func open(_ page: String) {
    let french = Bundle.main.preferredLocalizations.first == "fr"
    guard let url = URL(string: "https://browith.me/" + (french ? "fr/" : "") + page)
    else { return }
    browser.openNewTab(url)
  }
}
