import BroKit
import BroSync
import SwiftUI

/// What a row of the Tabs view shows: a pinned site, a folder, a tab of the
/// day, or an empty folder's hint.
enum Row: Identifiable, Equatable {
  case pinned(PinnedEntry, indent: Bool)
  case folder(PinnedEntry, count: String, open: Bool)
  case hint(folder: String)
  case today(String)  // A tab's id.

  var id: String {
    switch self {
    case .pinned(let entry, _): "p:" + entry.id
    case .folder(let entry, _, _): "f:" + entry.id
    case .hint(let folder): "h:" + folder
    case .today(let id): "t:" + id
    }
  }

  var item: Browser.Item? {
    switch self {
    case .pinned(let entry, _): .pinned(entry.id)
    case .folder(let entry, _, _): .folder(entry.id)
    case .hint: nil
    case .today(let id): .tab(id)
    }
  }
}

/// A Space's page of the Tabs view.
struct SpacePage: View {
  @Environment(Browser.self) private var browser
  /// A sideways swipe that began on a button must not press it.
  @Environment(\.rowTapInterceptor) private var intercept
  let space: Space
  /// The row being swiped and how far (i4), the row being dragged.
  var swiped: (id: String, offset: CGFloat)?
  var dragged: String?
  var dropTarget: String?
  var onSwipeAction: (Row, SwipeAction) -> Void = { _, _ in }

  enum SwipeAction { case favorite, space, close, rename, delete }

  var body: some View {
    let openOnly = browser.openOnly.contains(space.id)
    let pinnedRows = self.pinnedRows(openOnly: openOnly)
    let todayRows = browser.todayTabs(in: space.id)
      .filter { !openOnly || isOpen($0) }
      .map { Row.today($0.id) }
    let total = browser.pages(in: space.id).count
    VStack(spacing: 18) {
      if total == 0 {
        EmptyCard(title: String(localized: "\(space.name) est vide"),
                  text: String(localized: "Touchez + pour ouvrir un premier onglet, ou déposez-en un ici depuis un autre Space."))
      } else if openOnly && pinnedRows.isEmpty && todayRows.isEmpty {
        EmptyCard(title: String(localized: "Aucune page ouverte"),
                  text: String(localized: "Touchez l’œil en haut pour revoir tous les onglets de \(space.name)."))
      }
      if !pinnedRows.isEmpty || !openOnly {
        section(title: String(localized: "Épinglés"),
                action: String(localized: "Dossier"), actionIcon: "plus",
                onAction: {
                  browser.overlay = .folderEditor(space: space.id, folder: nil)
                },
                rows: pinnedRows, dropID: "pin:" + space.id,
                accepts: dragged != nil)
      }
      // A pinned site or favorite can be dropped on the day's tabs.
      let liftedToday = dragged.map { !$0.hasPrefix("t:") } ?? false
      if !todayRows.isEmpty || liftedToday {
        section(title: String(localized: "Aujourd’hui"),
                action: String(localized: "Nettoyer"), actionIcon: nil,
                onAction: { browser.clean(space.id) },
                rows: todayRows, dropID: "today:" + space.id,
                accepts: liftedToday)
      }
      // The other devices' tabs in this Space (iCloud sync).
      ForEach(browser.cloud?.otherDevices ?? [], id: \.device) { device in
        let tabs = device.tabs.filter { $0.space == space.id }
        if !tabs.isEmpty {
          OtherDeviceSection(device: device, tabs: tabs)
        }
      }
    }
  }

  // MARK: - Rows

  private func isOpen(_ tab: Tab) -> Bool {
    !tab.isFrozen || browser.shownTab(in: space.id) === tab
  }

  private func pinnedRows(openOnly: Bool) -> [Row] {
    var rows: [Row] = []
    func isOpen(_ entry: PinnedEntry) -> Bool {
      browser.tab(forPinned: entry.id).map(self.isOpen) ?? false
    }
    func add(_ entries: [PinnedEntry], indent: Bool) {
      for entry in entries {
        if entry.isFolder {
          let sites = entry.children.sites
          let kids = openOnly ? entry.children.filter { $0.isFolder || isOpen($0) }
            : entry.children
          let openKids = sites.filter(isOpen).count
          if openOnly && openKids == 0 { continue }
          let open = openOnly || entry.expanded
          let count = openOnly
            ? String(localized: "\(openKids) sur \(sites.count)")
            : (entry.expanded ? "" : "\(sites.count)")
          rows.append(.folder(entry, count: count, open: open))
          if open {
            add(kids, indent: true)
            if entry.children.isEmpty && !openOnly {
              rows.append(.hint(folder: entry.id))
            }
          }
        } else if !openOnly || isOpen(entry) {
          rows.append(.pinned(entry, indent: indent))
        }
      }
    }
    add(space.pinned, indent: false)
    return rows
  }

  // MARK: - Views

  /// A tab is dragged before (true) or after (false) this row.
  private func insertsBefore(_ id: String) -> Bool? {
    if dropTarget == "before:" + id { return true }
    if dropTarget == "after:" + id { return false }
    return nil
  }

  private func section(title: String, action: String, actionIcon: String?,
                       onAction: @escaping () -> Void, rows: [Row],
                       dropID: String, accepts: Bool) -> some View {
    VStack(spacing: 8) {
      HStack {
        Text(title)
          .font(.system(size: 14, weight: .semibold))
          .foregroundStyle(Theme.fg2)
        Spacer()
        Button {
          if let intercept { return intercept() }
          onAction()
        } label: {
          HStack(spacing: 4) {
            if let actionIcon {
              Image(systemName: actionIcon).font(.system(size: 12, weight: .bold))
            }
            Text(action).font(.system(size: 14, weight: .medium))
          }
          .foregroundStyle(Theme.accentText(space))
        }
      }
      .padding(.horizontal, 6)
      let over = accepts && dropTarget == dropID
      if rows.isEmpty {
        if accepts {
          DropHint(over: over, today: dropID.hasPrefix("today:"))
            .rowFrame(dropID)
        }
      } else {
        // Lazy: only the rows on screen are built (with hundreds of tabs,
        // opening the view and scrolling stalled).
        LazyVStack(spacing: 0) {
          ForEach(Array(rows.enumerated()), id: \.element.id) { index, row in
            VStack(spacing: 0) {
              if index > 0 { Theme.hair.frame(height: 0.5) }
              RowView(space: space, row: row,
                      offset: swiped?.id == row.id ? swiped!.offset : 0,
                      lifted: dragged == row.id,
                      dropOver: dropTarget == row.id,
                      onAction: { onSwipeAction(row, $0) })
                .rowFrame(row.id)
                .overlay(alignment: insertsBefore(row.id) == false ? .bottom : .top) {
                  if insertsBefore(row.id) != nil {
                    // Where the dragged tab would go.
                    Capsule()
                      .fill(Theme.accent(space))
                      .frame(height: 3)
                      .padding(.horizontal, 14)
                  }
                }
            }
          }
        }
        .background(Theme.cell, in: .rect(cornerRadius: 22))
        .clipShape(.rect(cornerRadius: 22))
        .overlay {
          if accepts {
            RoundedRectangle(cornerRadius: 25)
              .strokeBorder(Theme.amber.opacity(over ? 1 : 0.45),
                            style: StrokeStyle(lineWidth: 2,
                                               dash: over ? [] : [6, 4]))
              .padding(-3)
          }
        }
        .rowFrame(accepts ? dropID : "")
      }
    }
    .padding(.horizontal, 16)
  }
}

/// Where rows and drop zones are, read by the Tabs view's gestures; not
/// observed. Rows are measured in the list ("list"), where they stay put
/// as it scrolls: measured on screen, every row of every Space changed at
/// each frame of a scroll, and with many tabs the scroll stalled.
@MainActor final class RowFrameStore {
  var frames: [String: CGRect] = [:]
}

extension EnvironmentValues {
  @Entry var rowFrames: RowFrameStore?
}

private struct RowFrame: ViewModifier {
  let id: String
  let space: String
  @Environment(\.rowFrames) private var store
  /// The last frame, kept for when `id` changes and the frame does not.
  @State private var last: CGRect?

  func body(content: Content) -> some View {
    content
      .onGeometryChange(for: CGRect.self) { $0.frame(in: .named(space)) } action: { frame in
        last = frame
        if !id.isEmpty { store?.frames[id] = frame }
      }
      .onChange(of: id) { old, new in
        store?.frames[old] = nil
        if !new.isEmpty, let last { store?.frames[new] = last }
      }
      .onDisappear { if !id.isEmpty { store?.frames[id] = nil } }
  }
}

extension View {
  /// Reports this view's frame as `id` (empty: not reported), in the list,
  /// or in `space`.
  func rowFrame(_ id: String, in space: String = "list") -> some View {
    modifier(RowFrame(id: id, space: space))
  }
}

struct EmptyCard: View {
  let title: String
  let text: String

  var body: some View {
    VStack(spacing: 6) {
      Text(title).font(.system(size: 16, weight: .semibold))
      Text(text)
        .font(.system(size: 14))
        .foregroundStyle(Theme.fg2)
        .multilineTextAlignment(.center)
    }
    .padding(.vertical, 28)
    .padding(.horizontal, 20)
    .frame(maxWidth: .infinity)
    .background(Theme.cell, in: .rect(cornerRadius: 22))
    .padding(.horizontal, 16)
  }
}

/// "Déposez ici pour épingler", while a tab is dragged over an empty
/// Épinglés.
struct DropHint: View {
  var over: Bool
  /// The day's tabs, not Épinglés.
  var today = false

  var body: some View {
    HStack(spacing: 8) {
      Image(systemName: today ? "sun.max" : "pin").font(.system(size: 15))
      Text(today ? String(localized: "Déposez ici pour en faire un onglet")
           : String(localized: "Déposez ici pour épingler"))
        .font(.system(size: 14))
    }
    .foregroundStyle(Theme.fg2)
    .frame(maxWidth: .infinity, minHeight: 52)
    .background(over ? Theme.amber.opacity(0.12) : .clear,
                in: .rect(cornerRadius: 22))
    .overlay(RoundedRectangle(cornerRadius: 22)
      .strokeBorder(Theme.amber.opacity(over ? 1 : 0.5),
                    style: StrokeStyle(lineWidth: 2, dash: [6, 4])))
  }
}

/// A row: a site or tab (icon, title, state), or a folder.
struct RowView: View {
  @Environment(Browser.self) private var browser
  @Environment(\.rowTapInterceptor) private var intercept
  let space: Space
  let row: Row
  var offset: CGFloat = 0
  var lifted = false
  var dropOver = false
  var onAction: (SpacePage.SwipeAction) -> Void = { _ in }

  var body: some View {
    ZStack {
      if offset != 0 { actions }
      content
        .frame(height: 48)
        // A plain rectangle: the card clips its corners. Without `in:`,
        // iOS 26 rounds it like its container, all four corners.
        .background(background, in: .rect)
        .offset(x: offset)
    }
    .opacity(lifted ? 0.35 : 1)
    .clipped()
  }

  private var background: Color {
    if dropOver { return Theme.amber.opacity(0.18) }
    if case .today(let id) = row, browser.shownTab(in: space.id)?.id == id {
      return Theme.accentCell(space)
    }
    if case .pinned(let entry, _) = row,
      let tab = browser.tab(forPinned: entry.id),
      browser.shownTab(in: space.id) === tab
    {
      return Theme.accentCell(space)
    }
    return Theme.cell
  }

  @ViewBuilder private var content: some View {
    switch row {
    case .folder(let entry, let count, let open):
      HStack(spacing: 12) {
        Image(systemName: "folder")
          .font(.system(size: 17))
          .foregroundStyle(Theme.accent(space))
          .frame(width: 20)
        Text(entry.title)
          .font(.system(size: 16, weight: .medium))
          .foregroundStyle(Theme.fg)
          .lineLimit(1)
          .frame(maxWidth: .infinity, alignment: .leading)
        Text(count).font(.system(size: 15)).foregroundStyle(Theme.fg3)
        Image(systemName: open ? "chevron.down" : "chevron.right")
          .font(.system(size: 13, weight: .semibold))
          .foregroundStyle(Theme.fg3)
      }
      .padding(.horizontal, 16)
      .frame(maxHeight: .infinity)
      .contentShape(.rect)
      // A tap, not a button: a sideways swipe must not end as a tap.
      .onTapGesture {
        if let intercept { return intercept() }
        if !browser.openOnly.contains(space.id) {
          withAnimation(.timingCurve(0.2, 0, 0, 1, duration: 0.24)) {
            browser.toggleFolder(entry.id, in: space.id)
          }
        }
      }
      .accessibilityElement(children: .combine)
      .accessibilityAddTraits(.isButton)
    case .hint:
      Text("Dossier vide · déposez des onglets ici")
        .font(.system(size: 14))
        .foregroundStyle(Theme.fg3)
        .frame(maxWidth: .infinity, alignment: .leading)
        .padding(.leading, 48)
    case .pinned(let entry, let indent):
      let tab = browser.tab(forPinned: entry.id)
      let title = entry.renamed || (tab?.title ?? "").isEmpty
        ? entry.title : tab!.title
      siteRow(url: tab?.url ?? URL(string: entry.url), title: title, tab: tab,
              indent: indent) {
        browser.openPinned(entry, in: space.id)
      }
    case .today(let id):
      if let tab = browser.tab(id) {
        siteRow(url: tab.url, title: tab.title.isEmpty ? tab.host : tab.title,
                tab: tab, indent: false) {
          browser.show(tab)
        }
      }
    }
  }

  private func siteRow(url: URL?, title: String, tab: Tab?, indent: Bool,
                       open: @escaping () -> Void) -> some View {
    let active = tab != nil && browser.shownTab(in: space.id) === tab
    let frozen = (tab?.isFrozen ?? true) && !active
    let loading = tab.map { $0.isLoading && !active } ?? false
    return HStack(spacing: 12) {
      if loading {
        ProgressView().controlSize(.small).frame(width: 20, height: 20)
      } else {
        SiteIcon(url: url, size: 20, radius: 5, dimmed: frozen)
      }
      Text(title.isEmpty ? AddressInput.displayHost(url) : title)
        .font(.system(size: 16, weight: active ? .semibold : .regular))
        .foregroundStyle(frozen ? Theme.fg3 : Theme.fg)
        .lineLimit(1)
        .frame(maxWidth: .infinity, alignment: .leading)
      if tab?.record.isPrivate == true {
        MaskIcon(size: 17).foregroundStyle(Theme.fg2)
      }
      if tab?.isPlaying == true {
        Image(systemName: "speaker.wave.1")
          .font(.system(size: 15))
          .foregroundStyle(Theme.accent(space))
      }
    }
    .padding(.leading, indent ? 48 : 16)
    .padding(.trailing, 16)
    .frame(maxHeight: .infinity)
    .contentShape(.rect)
    // A tap, not a button: a sideways swipe must not end as a tap.
    .onTapGesture {
      if let intercept { return intercept() }
      open()
    }
    .accessibilityElement(children: .combine)
    .accessibilityAddTraits(.isButton)
  }

  /// Under a swiped row: Favori on the left, the actions on the right
  /// (flat, as in the prototype: no button chrome).
  private var actions: some View {
    HStack(spacing: 0) {
      if offset > 0 {
        HStack(spacing: 8) {
          Image(systemName: "star").font(.system(size: 16, weight: .semibold))
          Text("Favori").font(.system(size: 14, weight: .semibold))
        }
        // Uncovered by the swipe, never squeezed by it: on two lines, it
        // made the row taller for a moment.
        .fixedSize()
        .foregroundStyle(.white)
        .padding(.leading, 18)
        .frame(width: max(0, offset), alignment: .leading)
        .frame(maxHeight: .infinity)
        .background(offset > 100 ? Theme.amber : Color(OKLCH(0.78, 0.11, 75)))
        .clipped()
        .contentShape(.rect)
        .onTapGesture { onAction(.favorite) }
      }
      Spacer(minLength: 0)
      if offset < 0 {
        if case .folder = row {
          actionButton(String(localized: "Renommer"), "pencil",
                       Color(OKLCH(0.55, 0.03, 260)), .rename)
          actionButton(String(localized: "Supprimer"), "trash", Theme.dangerFill,
                       .delete)
        } else {
          actionButton(String(localized: "Space"), "house",
                       Theme.accent(space), .space)
          actionButton(String(localized: "Fermer"), "xmark", Theme.dangerFill,
                       .close)
        }
      }
    }
  }

  private func actionButton(_ label: String, _ icon: String, _ color: Color,
                            _ action: SpacePage.SwipeAction) -> some View {
    VStack(spacing: 3) {
      Image(systemName: icon).font(.system(size: 15, weight: .semibold))
      Text(label).font(.system(size: 12, weight: .semibold))
    }
    .foregroundStyle(.white)
    .frame(width: 78)
    .frame(maxHeight: .infinity)
    .background(color, in: .rect)
    .contentShape(.rect)
    .onTapGesture { onAction(action) }
    .accessibilityAddTraits(.isButton)
    .accessibilityLabel(Text(label))
  }
}

/// "Sur MacBook de David": that device's open tabs in this Space. A touch
/// opens one here.
struct OtherDeviceSection: View {
  @Environment(Browser.self) private var browser
  let device: DeviceTabs
  let tabs: [DeviceTabs.Tab]

  var body: some View {
    VStack(spacing: 8) {
      HStack(spacing: 6) {
        Image(systemName: device.kind == .mac ? "laptopcomputer" : "iphone")
          .font(.system(size: 12, weight: .semibold))
        Text(String(localized: "Sur \(device.name)"))
          .font(.system(size: 14, weight: .semibold))
        Spacer()
      }
      .foregroundStyle(Theme.fg2)
      .padding(.horizontal, 6)
      VStack(spacing: 0) {
        ForEach(Array(tabs.enumerated()), id: \.offset) { i, tab in
          if i > 0 { Theme.hair.frame(height: 0.5) }
          let url = URL(string: tab.url)
          HStack(spacing: 12) {
            SiteIcon(url: url, size: 20, radius: 5)
            Text(tab.title.isEmpty ? AddressInput.displayHost(url) : tab.title)
              .font(.system(size: 16))
              .foregroundStyle(Theme.fg)
              .lineLimit(1)
              .frame(maxWidth: .infinity, alignment: .leading)
          }
          .padding(.horizontal, 16)
          .frame(height: 48)
          .contentShape(.rect)
          .onTapGesture {
            if let url { browser.openNewTab(url) }
          }
          .accessibilityElement(children: .combine)
          .accessibilityAddTraits(.isButton)
        }
      }
      .background(Theme.cell, in: .rect(cornerRadius: 22))
      .clipShape(.rect(cornerRadius: 22))
    }
    .padding(.horizontal, 16)
  }
}
