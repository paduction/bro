import BroKit
import SwiftUI

/// The search field (the prototype's command bar): actions, the tabs of
/// every Space, the history, a web search; an address opens, anything else
/// is searched with the Space's engine.
struct CommandBar: View {
  @Environment(Browser.self) private var browser
  let search: Browser.Search
  /// The shown page's address, selected: typing replaces it.
  @State private var text: String
  private let initialText: String

  init(search: Browser.Search, text: String) {
    self.search = search
    initialText = text
    _text = State(initialValue: text)
  }

  /// What was typed (the untouched address is no query).
  private var query: String {
    text == initialText && !search.newTab ? "" : text
  }

  var body: some View {
    let space = browser.space
    let accent = search.isPrivate ? Color(OKLCH(0.6, 0.07, 285)) : Theme.accent(space)
    VStack(spacing: 0) {
      results(accent: accent)
      HStack(spacing: 8) {
        HStack(spacing: 10) {
          Image(systemName: "magnifyingglass")
            .font(.system(size: 16, weight: .medium))
            .foregroundStyle(Theme.fg2)
          AddressField(
            text: $text,
            placeholder: search.isPrivate ? String(localized: "Recherche privée")
              : String(localized: "Onglets, historique, actions…"),
            tint: UIColor(accent),
            focusDelay: search.drop == nil ? 0 : DropReveal.duration + 0.05
          ) {
            submit()
          }
        }
        .padding(.leading, 16)
        .padding(.trailing, 8)
        .frame(height: 50)
        .glassEffect(.regular, in: .capsule)
        .overlay(Capsule().strokeBorder(accent.opacity(0.45), lineWidth: 1.5))
        if browser.current != nil || !browser.tabs.isEmpty {
          Button(String(localized: "Annuler")) { cancel() }
            .font(.system(size: 16, weight: .medium))
            .foregroundStyle(search.isPrivate ? Theme.fg2 : Theme.accentText(space))
            .padding(.horizontal, 6)
        }
      }
      .padding(.horizontal, 14)
      .padding(.bottom, 10)
      .padding(.top, 8)
    }
    .background(Theme.group.ignoresSafeArea())
    .environment(\.colorScheme, search.isPrivate ? .dark : colorSchemeOrSystem)
  }

  @Environment(\.colorScheme) private var colorSchemeOrSystem

  // MARK: - Results

  private func results(accent: Color) -> some View {
    let found = browser.searchResults(query)
    let q = query.trimmingCharacters(in: .whitespaces)
    return ScrollView {
      VStack(alignment: .leading, spacing: 16) {
        if search.isPrivate {
          HStack(spacing: 12) {
            MaskIcon(size: 22).foregroundStyle(Theme.fg2)
            VStack(alignment: .leading, spacing: 2) {
              Text("Navigation privée").font(.system(size: 16, weight: .semibold))
              Text("Historique, cookies et saisies effacés à la fermeture de l’onglet.")
                .font(.system(size: 13))
                .foregroundStyle(Theme.fg2)
            }
          }
          .padding(.horizontal, 16)
          .padding(.vertical, 14)
          .frame(maxWidth: .infinity, alignment: .leading)
          .background(Theme.cell, in: .rect(cornerRadius: 22))
        }
        actions
        if !found.tabs.isEmpty {
          section(q.isEmpty
            ? String(localized: "Onglets · \(browser.space.name)")
            : String(localized: "Onglets · \(browser.spaces.count) Spaces")) {
            ForEach(found.tabs) { r in
              resultRow(url: r.url, title: r.title, query: q,
                        sub: "\(browser.name(of: r.spaceID)) · \(AddressInput.displayHost(r.url))",
                        trailing: r.isShown ? String(localized: "Ouvert") : nil,
                        highlighted: r.isShown && r.spaceID == browser.activeSpaceID,
                        accent: accent) {
                browser.search = nil
                browser.switchSpace(to: r.spaceID)
                browser.show(r.page)
              }
            }
          }
        }
        // The other devices' tabs (iCloud sync), once something is typed.
        let elsewhere = q.isEmpty ? [] : browser.otherDeviceResults(q)
        if !elsewhere.isEmpty {
          section(String(localized: "Sur vos autres appareils")) {
            ForEach(Array(elsewhere.enumerated()), id: \.offset) { _, item in
              let url = URL(string: item.tab.url)
              resultRow(url: url,
                        title: item.tab.title.isEmpty ? item.tab.url : item.tab.title,
                        query: q,
                        sub: "\(AddressInput.displayHost(url)) · \(item.device)",
                        trailing: nil, highlighted: false, accent: accent) {
                if let url { browser.openNewTab(url, isPrivate: search.isPrivate) }
              }
            }
          }
        }
        if !found.history.isEmpty {
          section(String(localized: "Historique")) {
            ForEach(found.history, id: \.url) { visit in
              let url = URL(string: visit.url)
              resultRow(url: url,
                        title: visit.title.isEmpty ? visit.url : visit.title,
                        query: q,
                        sub: "\(AddressInput.displayHost(url)) · \(Browser.when(visit.date))",
                        trailing: nil, highlighted: false, accent: accent) {
                if let url { browser.openNewTab(url, isPrivate: search.isPrivate) }
              }
            }
          }
        }
        if !q.isEmpty {
          Button {
            searchWeb()
          } label: {
            HStack(spacing: 12) {
              Image(systemName: "magnifyingglass")
                .font(.system(size: 17))
                .foregroundStyle(Theme.fg2)
                .frame(width: 22)
              Text("Rechercher « \(q) » sur le web")
                .font(.system(size: 16))
                .foregroundStyle(Theme.fg)
                .lineLimit(1)
              Spacer(minLength: 0)
            }
            .padding(.horizontal, 16)
            .frame(height: 52)
            .background(Theme.cell, in: .rect(cornerRadius: 22))
          }
          .buttonStyle(.plain)
        }
      }
      .padding(.horizontal, 16)
      .padding(.top, 8)
    }
    .scrollIndicators(.hidden)
    .scrollDismissesKeyboard(.never)
    .defaultScrollAnchor(.bottom)
  }

  private var actions: some View {
    ScrollView(.horizontal) {
      HStack(spacing: 8) {
        // Nothing to freeze or clear before the first page.
        if !browser.tabs.isEmpty {
          chip(String(localized: "Geler les onglets inactifs")) {
            browser.search = nil
            browser.freezeInactive()
          }
          chip(String(localized: "Nettoyer les onglets du jour")) {
            browser.search = nil
            browser.clean(browser.activeSpaceID)
          }
        }
        chip(String(localized: "Afficher les onglets")) {
          browser.search = nil
          browser.screen = .tabs
        }
      }
    }
    .scrollIndicators(.hidden)
    .padding(.trailing, -16)
  }

  private func chip(_ label: String, action: @escaping () -> Void) -> some View {
    Button(action: action) {
      Text(label)
        .font(.system(size: 15))
        .foregroundStyle(Theme.fg)
        .padding(.horizontal, 14)
        .frame(height: 36)
        .background(Theme.cell, in: .capsule)
    }
    .buttonStyle(.plain)
  }

  private func section(_ title: String, @ViewBuilder rows: () -> some View)
    -> some View
  {
    VStack(alignment: .leading, spacing: 8) {
      Text(title)
        .font(.system(size: 14, weight: .semibold))
        .foregroundStyle(Theme.fg2)
        .padding(.horizontal, 6)
      VStack(spacing: 0) { rows() }
        .background(Theme.cell, in: .rect(cornerRadius: 22))
        .clipShape(.rect(cornerRadius: 22))
    }
  }

  private func resultRow(url: URL?, title: String, query: String, sub: String,
                         trailing: String?, highlighted: Bool, accent: Color,
                         action: @escaping () -> Void) -> some View {
    Button(action: action) {
      HStack(spacing: 12) {
        SiteIcon(url: url, size: 22, radius: 5)
        VStack(alignment: .leading, spacing: 2) {
          Self.highlight(title, query)
            .font(.system(size: 16))
            .foregroundStyle(Theme.fg)
            .lineLimit(1)
          Text(sub)
            .font(.system(size: 13))
            .foregroundStyle(Theme.fg2)
            .lineLimit(1)
        }
        .frame(maxWidth: .infinity, alignment: .leading)
        if let trailing {
          Text(trailing).font(.system(size: 13)).foregroundStyle(Theme.fg2)
        }
      }
      .padding(.horizontal, 16)
      .frame(height: 58)
      .background(highlighted ? Theme.accentCell(browser.space) : .clear, in: .rect)
      .contentShape(.rect)
    }
    .buttonStyle(.pressHighlight)
  }

  /// The title with what was typed in bold.
  static func highlight(_ title: String, _ query: String) -> Text {
    guard let range = SearchText.range(of: query, in: title) else {
      return Text(title)
    }
    return Text(title[..<range.lowerBound])
      + Text(title[range]).bold()
      + Text(title[range.upperBound...])
  }

  // MARK: - Actions

  /// ↵: an address opens, anything else is searched; the tabs and visits
  /// found are for a touch.
  private func submit() {
    let q = query.trimmingCharacters(in: .whitespaces)
    if q.isEmpty {
      if !text.isEmpty { browser.open(text) } else { cancel() }
      return
    }
    if AddressInput.isAddress(q) {
      browser.open(q)
      return
    }
    searchWeb()
  }

  private func searchWeb() {
    let q = query.trimmingCharacters(in: .whitespaces)
    guard let url = browser.space.searchEngine.searchURL(for: q) else { return }
    if search.newTab || browser.current == nil {
      browser.openNewTab(url, isPrivate: search.isPrivate)
    } else {
      browser.current?.load(url)
      browser.search = nil
    }
  }

  private func cancel() {
    // The field lets go first (see AddressField.dismantleUIView).
    UIApplication.shared.sendAction(
      #selector(UIResponder.resignFirstResponder), to: nil, from: nil, for: nil)
    browser.search = nil
    if browser.current == nil { browser.screen = .tabs }
  }
}
