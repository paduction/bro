import BroKit
import SwiftUI

/// Whatever `Browser.overlay` asks for, over the screens.
struct OverlayHost: View {
  @Environment(Browser.self) private var browser

  var body: some View {
    let close = { withAnimation(.snappy) { browser.overlay = nil } }
    ZStack {
      switch browser.overlay {
      case .appMenu:
        AppMenu(close: close)
      case .plusMenu:
        PlusMenu(close: close)
      case .menu(let item):
        ItemMenu(item: item, close: close)
      case .folderEditor(let space, let folder):
        FolderEditor(spaceID: space, folderID: folder, close: close)
      case .spaceEditor(let id):
        SpaceEditor(spaceID: id, close: close)
      case .deleteFolder(let id):
        DeleteFolderAlert(folderID: id, close: close)
      case .deleteSpace(let id):
        DeleteSpaceAlert(spaceID: id, close: close)
      case .shield:
        ShieldSheet(close: close)
      case .news:
        NewsSheet(close: close)
      case .tutorial(let tutorial):
        TutorialSheet(tutorial: tutorial, close: close)
      case nil:
        EmptyView()
      }
    }
    .animation(.snappy(duration: 0.25), value: browser.overlay)
  }
}

/// The Tabs view's "…": a new Space, the Spaces, the settings.
struct AppMenu: View {
  @Environment(Browser.self) private var browser
  let close: () -> Void

  var body: some View {
    ZStack(alignment: .topTrailing) {
      Color.black.opacity(0.12).ignoresSafeArea().onTapGesture(perform: close)
      PopMenu {
        CardRow(icon: "plus.circle", label: String(localized: "Nouveau Space")) {
          browser.overlay = .spaceEditor(nil)
        }
        Hairline(inset: 48)
        CardRow(icon: "square.stack", label: String(localized: "Gérer les Spaces")) {
          browser.overlay = nil
          browser.settingsPage = .spaces
          browser.screen = .settings
        }
        Hairline(inset: 48)
        CardRow(icon: "hand.draw", label: String(localized: "Mini tutos")) {
          browser.overlay = nil
          browser.settingsPage = .tutorials
          browser.screen = .settings
        }
        Theme.group.frame(height: 6)
        CardRow(icon: "gearshape", label: String(localized: "Réglages")) {
          browser.overlay = nil
          browser.settingsPage = .root
          browser.screen = .settings
        }
      }
      .padding(.trailing, 16)
      .padding(.top, 50)
      .transition(.scale(scale: 0.9, anchor: .topTrailing).combined(with: .opacity))
    }
  }
}

/// "+" held: a tab, or a private one.
struct PlusMenu: View {
  @Environment(Browser.self) private var browser
  let close: () -> Void

  var body: some View {
    ZStack(alignment: .bottomLeading) {
      Color.black.opacity(0.18).ignoresSafeArea().onTapGesture(perform: close)
      PopMenu {
        CardRow(icon: "plus", label: String(localized: "Nouvel onglet")) {
          browser.overlay = nil
          browser.search = Browser.Search(newTab: true)
        }
        Hairline(inset: 48)
        CardRow(customIcon: AnyView(MaskIcon(size: 19)),
                label: String(localized: "Nouvel onglet privé")) {
          browser.overlay = nil
          browser.search = Browser.Search(newTab: true, isPrivate: true)
        }
      }
      .padding(.leading, 14)
      .padding(.bottom, 70)
      .transition(.scale(scale: 0.9, anchor: .bottomLeading).combined(with: .opacity))
    }
  }
}

/// A favorite's or a tab's menu: its size, Favoris, Déplacer vers, a
/// folder, Fermer.
struct ItemMenu: View {
  @Environment(Browser.self) private var browser
  let item: Browser.Item
  let close: () -> Void

  var body: some View {
    let (url, title) = browser.describe(item)
    let favorite: Favorite? = {
      if case .favorite(let id) = item {
        return browser.favorites.first { $0.id == id }
      }
      return nil
    }()
    let tab = browser.tab(for: item)
    let spaceID = tab?.record.space ?? ""
    let folders = favorite != nil ? browser.space.pinned.folders
      : (browser.spaces.first { $0.id == spaceID }?.pinned.folders ?? [])
    BroSheet(onDismiss: close, spacing: 16) {
      SheetHeader(
        title: title.isEmpty ? AddressInput.displayHost(url) : title,
        subtitle: favorite != nil
          ? String(localized: "Favori · tous les Spaces")
          : "\(browser.name(of: spaceID)) · \(AddressInput.displayHost(url))",
        onClose: close
      ) {
        SiteIcon(url: url, size: 22, radius: 5)
          .frame(width: 40, height: 40)
          .background(Theme.cell, in: .rect(cornerRadius: 12))
      }
      if let favorite {
        HStack(spacing: 10) {
          ForEach(Favorite.Size.allCases, id: \.self) { size in
            SizeOption(size: size, selected: favorite.size == size,
                       accent: Theme.accent(browser.space)) {
              browser.setSize(size, of: favorite.id)
              close()
            }
          }
        }
      }
      Card {
        if favorite == nil {
          CardRow(icon: "star", label: String(localized: "Ajouter aux favoris")) {
            close()
            browser.addFavorite(item)
          }
        } else {
          CardRow(icon: "star.slash", label: String(localized: "Retirer des favoris")) {
            close()
            if let favorite { browser.removeFavorite(favorite) }
          }
        }
        Hairline(inset: 48)
        chips(label: String(localized: "Déplacer vers"), icon: "arrow.right.square") {
          ForEach(browser.spaces) { s in
            let here = favorite == nil && s.id == spaceID
            SpaceChip(name: s.name, color: Theme.accent(s), selected: here,
                      dimmed: here) {
              close()
              if !here { browser.drop(item, on: "sp:" + s.id) }
            }
          }
        }
        if !folders.isEmpty {
          Hairline(inset: 48)
          chips(label: String(localized: "Ranger dans un dossier"), icon: "folder") {
            ForEach(folders) { folder in
              let here = folder.children.contains {
                $0.id == tab?.record.pinned
              }
              Button {
                close()
                if !here { browser.drop(item, on: "f:" + folder.id) }
              } label: {
                HStack(spacing: 7) {
                  Image(systemName: "folder").font(.system(size: 13))
                    .foregroundStyle(Theme.accent(browser.space))
                  Text(folder.title).font(.system(size: 15))
                }
                .foregroundStyle(Theme.fg)
                .padding(.horizontal, 13)
                .frame(height: 36)
                .background(here ? Theme.field : .clear, in: .capsule)
                .overlay(Capsule().strokeBorder(Theme.hair, lineWidth: 1))
                .opacity(here ? 0.45 : 1)
              }
              .buttonStyle(.plain)
            }
          }
        }
        if favorite == nil {
          Hairline(inset: 48)
          CardRow(icon: "xmark", label: String(localized: "Fermer l’onglet"),
                  color: Theme.danger) {
            close()
            browser.closeItem(item)
          }
        }
      }
    }
  }

  private func chips(label: String, icon: String,
                     @ViewBuilder content: () -> some View) -> some View {
    VStack(alignment: .leading, spacing: 10) {
      HStack(spacing: 12) {
        Image(systemName: icon).font(.system(size: 17)).frame(width: 20)
        Text(label).font(.system(size: 16))
      }
      FlowLayout(spacing: 8) { content() }
        .padding(.leading, 32)
    }
    .padding(.horizontal, 16)
    .padding(.vertical, 14)
    .frame(maxWidth: .infinity, alignment: .leading)
  }
}

/// A favorite's tile size: Normale, Large, Grande.
struct SizeOption: View {
  let size: Favorite.Size
  let selected: Bool
  let accent: Color
  let action: () -> Void

  var body: some View {
    let (label, dim, w, h): (String, String, CGFloat, CGFloat) = switch size {
    case .normal: (String(localized: "Normale"), "1 × 1", 16, 16)
    case .wide: (String(localized: "Large"), "2 × 1", 38, 16)
    case .big: (String(localized: "Grande"), "2 × 2", 38, 38)
    }
    Button(action: action) {
      VStack(spacing: 12) {
        RoundedRectangle(cornerRadius: 6)
          .fill(selected ? accent : Theme.fg3)
          .frame(width: w, height: h)
          .frame(height: 40)
        VStack(spacing: 1) {
          Text(label).font(.system(size: 15, weight: .semibold))
          Text(dim).font(.system(size: 13)).foregroundStyle(Theme.fg2).monospacedDigit()
        }
      }
      .foregroundStyle(Theme.fg)
      .frame(maxWidth: .infinity)
      .padding(.top, 16)
      .padding(.bottom, 14)
      .background(Theme.cell, in: .rect(cornerRadius: 20))
      .overlay {
        if selected {
          RoundedRectangle(cornerRadius: 20).strokeBorder(accent, lineWidth: 2)
        }
      }
    }
    .buttonStyle(.plain)
  }
}

/// "Nouveau dossier" / "Renommer le dossier".
struct FolderEditor: View {
  @Environment(Browser.self) private var browser
  let spaceID: String
  let folderID: String?
  let close: () -> Void
  @State private var name = ""
  @FocusState private var focused: Bool

  var body: some View {
    let space = browser.spaces.first { $0.id == spaceID } ?? browser.space
    let trimmed = name.trimmingCharacters(in: .whitespaces)
    let save = {
      guard !trimmed.isEmpty else { return }
      if let folderID {
        browser.renameEntry(folderID, to: trimmed)
      } else {
        browser.addFolder(named: trimmed, in: spaceID)
      }
      close()
    }
    BroSheet(onDismiss: close, spacing: 18) {
      EditorHeader(
        title: folderID == nil ? String(localized: "Nouveau dossier")
          : String(localized: "Renommer le dossier"),
        action: folderID == nil ? String(localized: "Créer") : String(localized: "OK"),
        canSave: !trimmed.isEmpty, accent: Theme.accentText(space),
        onCancel: close, onSave: save)
      HStack(spacing: 12) {
        Image(systemName: "folder").foregroundStyle(Theme.accent(space))
        TextField(String(localized: "Nom du dossier"), text: $name)
          .font(.system(size: 17))
          .focused($focused)
          .submitLabel(.done)
          .onSubmit(save)
          .tint(Theme.accent(space))
      }
      .padding(.horizontal, 16)
      .frame(height: 52)
      .background(Theme.cell, in: .rect(cornerRadius: 16))
      Text(folderID == nil
        ? String(localized: "Dans les épinglés de \(space.name). Déposez-y des onglets ensuite.")
        : String(localized: "Le dossier garde ses onglets."))
        .font(.system(size: 13))
        .foregroundStyle(Theme.fg2)
        .frame(maxWidth: .infinity, alignment: .leading)
        .padding(.horizontal, 6)
    }
    .onAppear {
      if let folderID, let folder = space.pinned.find(folderID) {
        name = folder.title
      }
      focused = true
    }
  }
}

/// "Nouveau Space" / "Modifier le Space": its name and color.
struct SpaceEditor: View {
  @Environment(Browser.self) private var browser
  let spaceID: String?
  let close: () -> Void
  @State private var name = ""
  @State private var hue = 295
  @FocusState private var focused: Bool

  var body: some View {
    let trimmed = name.trimmingCharacters(in: .whitespaces)
    let accent = Color(OKLCH.accent(hue: hue))
    let save = {
      guard !trimmed.isEmpty else { return }
      if let spaceID {
        browser.updateSpace(spaceID, name: trimmed, hue: hue)
        close()
      } else {
        browser.addSpace(named: trimmed, hue: hue)
        browser.overlay = nil
        browser.screen = .tabs
      }
    }
    BroSheet(onDismiss: close, spacing: 18) {
      EditorHeader(
        title: spaceID == nil ? String(localized: "Nouveau Space")
          : String(localized: "Modifier le Space"),
        action: spaceID == nil ? String(localized: "Créer") : String(localized: "OK"),
        canSave: !trimmed.isEmpty,
        accent: Token(light: OKLCH(0.22, 0.006, 260), dark: OKLCH(0.95, 0.003, 260))
          .mixed(with: .accent(hue: hue), 0.85),
        onCancel: close, onSave: save)
      Text(trimmed.first.map { String($0).uppercased() } ?? "?")
        .font(.system(size: 30, weight: .bold))
        .foregroundStyle(.white)
        .frame(width: 72, height: 72)
        .background(accent, in: .circle)
        .animation(.easeOut(duration: 0.18), value: hue)
      TextField(String(localized: "Nom du Space"), text: $name)
        .font(.system(size: 17))
        .focused($focused)
        .submitLabel(.done)
        .onSubmit(save)
        .tint(accent)
        .padding(.horizontal, 16)
        .frame(height: 52)
        .background(Theme.cell, in: .rect(cornerRadius: 16))
      HStack {
        ForEach(OKLCH.spaceHues, id: \.self) { h in
          Circle()
            .fill(Color(OKLCH.accent(hue: h)))
            .frame(width: 40, height: 40)
            .overlay {
              if h == hue {
                Circle().strokeBorder(Theme.group, lineWidth: 3)
                Circle().strokeBorder(Color(OKLCH.accent(hue: h)), lineWidth: 2)
                  .padding(-5)
              }
            }
            .onTapGesture { hue = h }
            .frame(maxWidth: .infinity)
        }
      }
      .padding(.horizontal, 6)
      if let spaceID, browser.spaces.count > 1 {
        Button {
          browser.overlay = .deleteSpace(spaceID)
        } label: {
          Text("Supprimer le Space")
            .font(.system(size: 16, weight: .medium))
            .foregroundStyle(Theme.danger)
            .frame(maxWidth: .infinity, minHeight: 52)
            .background(Theme.cell, in: .rect(cornerRadius: 16))
        }
        .buttonStyle(.plain)
      }
    }
    .onAppear {
      if let spaceID, let space = browser.spaces.first(where: { $0.id == spaceID }) {
        name = space.name
        hue = space.hue
      } else {
        hue = Space.freeHue(among: browser.spaces)
      }
      focused = true
    }
  }
}

struct DeleteFolderAlert: View {
  @Environment(Browser.self) private var browser
  let folderID: String
  let close: () -> Void

  var body: some View {
    let folder = browser.spaces.lazy.compactMap { $0.pinned.find(folderID) }.first
    let count = folder?.children.sites.count ?? 0
    let accent = Theme.accentText(browser.space)
    var choices: [BroAlert.Choice] = []
    if count > 0 {
      choices.append(.init(label: String(localized: "Garder les onglets")) {
        close()
        browser.deleteFolder(folderID, keepSites: true)
      })
    }
    choices.append(.init(
      label: count > 0 ? String(localized: "Fermer les onglets aussi")
        : String(localized: "Supprimer"),
      role: .destructive, bold: true) {
        close()
        browser.deleteFolder(folderID, keepSites: false)
      })
    choices.append(.init(label: String(localized: "Annuler"), action: close))
    return BroAlert(
      title: String(localized: "Supprimer « \(folder?.title ?? "") » ?"),
      message: count > 0
        ? String(localized: "Ce dossier contient \(count) onglets. Vous pouvez les garder dans Épinglés ou les fermer.")
        : String(localized: "Ce dossier est vide."),
      choices: choices, accent: accent)
  }
}

struct DeleteSpaceAlert: View {
  @Environment(Browser.self) private var browser
  let spaceID: String
  let close: () -> Void

  var body: some View {
    let name = browser.name(of: spaceID)
    let count = browser.pages(in: spaceID).count
    BroAlert(
      title: String(localized: "Supprimer « \(name) » ?"),
      message: count > 0
        ? String(localized: "Ses \(count) onglets seront fermés. Les favoris ne changent pas.")
        : String(localized: "Ce Space ne contient aucun onglet."),
      choices: [
        .init(label: String(localized: "Supprimer"), role: .destructive, bold: true) {
          close()
          browser.deleteSpace(spaceID)
        },
        .init(label: String(localized: "Annuler"), action: close),
      ],
      accent: Theme.accentText(browser.space))
  }
}

/// The shield's sheet: what was blocked on the page, the blocker for this
/// site, and the page's actions (freeze, share, find, Mac, Space).
struct ShieldSheet: View {
  @Environment(Browser.self) private var browser
  let close: () -> Void
  @State private var moving = false

  var body: some View {
    if let tab = browser.current {
      content(tab)
    }
  }

  private func content(_ tab: Tab) -> some View {
    let blocker = browser.blocker
    let off = blocker.isDisabled(on: tab.url)
    let accent = tab.record.isPrivate ? BottomBar.privateAccent : Theme.accent(browser.space)
    let accentText = Theme.accentText(browser.space)
    let host = AddressInput.displayHost(tab.url)
    // About 45 kB an ad, 12 kB a tracker, with what they would load.
    let saved = Double(tab.blockedAds) * 0.045 + Double(tab.blockedTrackers) * 0.012
    return BroSheet(onDismiss: close) {
      SheetHeader(
        title: off ? String(localized: "Anti-pub désactivé ici")
          : String(localized: "Anti-pub actif"),
        subtitle: host, onClose: close
      ) {
        Image(systemName: "shield")
          .font(.system(size: 18, weight: .semibold))
          .foregroundStyle(accentText)
          .frame(width: 40, height: 40)
          .background(accent.opacity(0.16), in: .circle)
      }
      HStack(spacing: 10) {
        stat(off ? 0 : tab.blockedAds, String(localized: "Publicités bloquées"))
        stat(off ? 0 : tab.blockedTrackers, String(localized: "Traqueurs bloqués"))
      }
      .opacity(off ? 0.45 : 1)
      Card {
        HStack {
          Text("Mémoire économisée")
          Spacer()
          Text("\(off ? "0" : saved.formatted(.number.precision(.fractionLength(1)))) Mo")
            .fontWeight(.semibold)
            .monospacedDigit()
        }
        .font(.system(size: 16))
        .padding(.horizontal, 16)
        .frame(height: 52)
        .opacity(off ? 0.45 : 1)
        Hairline(inset: 16)
        Button {
          blocker.toggle(for: tab.url)
          tab.webView?.reload()
        } label: {
          HStack {
            Text("Désactiver sur ce site").foregroundStyle(Theme.fg)
            Spacer()
            BroSwitch(on: off && blocker.isEnabled, color: accent)
          }
          .font(.system(size: 16))
          .padding(.horizontal, 16)
          .frame(height: 52)
          .contentShape(.rect)
        }
        .buttonStyle(.plain)
        .disabled(!blocker.isEnabled)
      }
      Card {
        CardRow(icon: "moon", label: String(localized: "Geler l’onglet")) {
          close()
          browser.freezeCurrent()
        }
        Hairline(inset: 48)
        CardRow(icon: "square.and.arrow.up", label: String(localized: "Partager")) {
          close()
          if let url = tab.url {
            TabNavigation.presentOnTop(UIActivityViewController(
              activityItems: [url], applicationActivities: nil))
          }
        }
        Hairline(inset: 48)
        CardRow(icon: "text.magnifyingglass",
                label: String(localized: "Rechercher dans la page")) {
          close()
          tab.webView?.isFindInteractionEnabled = true
          tab.webView?.findInteraction?.presentFindNavigator(showingReplace: false)
        }
        Hairline(inset: 48)
        CardRow(icon: "laptopcomputer", label: String(localized: "Continuer sur le Mac")) {
          close()
          browser.updateActivity()
          // A Mac syncing: the tab opens there. Else Handoff, nearby.
          if browser.cloud?.otherDevices.contains(where: { $0.kind == .mac }) == true {
            browser.continueOnMac()
          } else {
            browser.showToast(String(localized: "Sur le Mac : l’icône Handoff du Dock"))
          }
        }
        if tab.record.favorite == nil {
          Hairline(inset: 48)
          CardRow(icon: "arrow.right.square",
                  label: String(localized: "Déplacer vers un Space"),
                  action: { withAnimation(.snappy) { moving.toggle() } }) {
            Text(browser.space.name).font(.system(size: 15)).foregroundStyle(Theme.fg3)
          }
          if moving {
            FlowLayout(spacing: 6) {
              ForEach(browser.spaces) { s in
                SpaceChip(name: s.name, color: Theme.accent(s),
                          selected: s.id == tab.record.space) {
                  close()
                  if s.id != tab.record.space {
                    browser.move(tab, to: s.id)
                    browser.switchSpace(to: s.id)
                    browser.show(tab)
                  }
                }
              }
            }
            .padding(.leading, 44)
            .padding(.trailing, 12)
            .padding(.bottom, 12)
          }
        }
      }
      Text("Aujourd’hui, tous sites confondus : \(blocker.todayTotal) éléments bloqués")
        .font(.system(size: 13))
        .foregroundStyle(Theme.fg3)
        .frame(maxWidth: .infinity, alignment: .leading)
        .padding(.horizontal, 6)
    }
  }

  private func stat(_ value: Int, _ label: String) -> some View {
    VStack(alignment: .leading, spacing: 2) {
      Text("\(value)")
        .font(.system(size: 30, weight: .semibold))
        .monospacedDigit()
        .contentTransition(.numericText())
      Text(label).font(.system(size: 14)).foregroundStyle(Theme.fg2)
    }
    .padding(.horizontal, 16)
    .padding(.vertical, 14)
    .frame(maxWidth: .infinity, alignment: .leading)
    .background(Theme.cell, in: .rect(cornerRadius: 20))
  }
}

/// The prototype's switch: a wide pill, the knob sliding.
struct BroSwitch: View {
  let on: Bool
  let color: Color

  var body: some View {
    Capsule()
      .fill(on ? color : Theme.field)
      .frame(width: 64, height: 28)
      .overlay(alignment: on ? .trailing : .leading) {
        Capsule()
          .fill(.white)
          .frame(width: 38, height: 24)
          .shadow(color: .black.opacity(0.2), radius: 1.5, y: 1)
          .padding(2)
      }
      .animation(.timingCurve(0.2, 0, 0, 1, duration: 0.18), value: on)
  }
}
