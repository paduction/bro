import BroKit
import BroSync
import CryptoKit
import Observation
import SwiftUI
import WebKit

/// The browser's state: Spaces, their pinned sites and tabs, the favorites,
/// what is shown; and what can be done with them (the prototype's actions).
@MainActor @Observable
final class Browser {
  enum Screen: Equatable {
    case browse
    case tabs
    case settings
  }

  /// The search field over everything.
  struct Search: Hashable {
    /// Opens in a new tab (else in the shown one).
    var newTab: Bool
    var isPrivate = false
    /// The bar was pulled up: the screen opens out of the drop, here.
    var drop: CGPoint?
  }

  var spaces: [Space]
  var favorites: [Favorite]
  private(set) var tabs: [Tab] = []
  private(set) var activeSpaceID: String
  /// Each Space's shown tab.
  private(set) var shown: [String: String]
  var history: History

  var screen: Screen = .browse
  var search: Search?
  /// A short confirmation ("Ajouté aux favoris").
  private(set) var toast: String?
  /// Spaces showing only their open pages (the Tabs view's eye).
  var openOnly: Set<String> = []
  var overlay: Overlay?
  var settingsPage: SettingsPage = .root
  let blocker = Blocker()
  let downloads = Downloads()
  /// iCloud sync with the Mac (docs/SYNC.md); nil when off, or for the demo.
  var cloud: CloudSync?
  /// The shared settings as last synced (the Mac's reader settings…): kept
  /// to be handed back, the iPhone doesn't use them yet.
  @ObservationIgnored var syncedSettings: [String: String] =
    UserDefaults.standard.dictionary(forKey: "bro.sync.settings") as? [String: String] ?? [:]
  /// The tab whose video or sound goes on in the corner.
  var miniPlayer: Tab?
  var miniPlayerProgress = 0.0
  /// Changes when the freezing delay does (the settings show it).
  var freezeSettingChanged = false
  @ObservationIgnored var freezeTimer: Timer?
  @ObservationIgnored var miniPlayerTask: Task<Void, Never>?

  enum SettingsPage: Equatable {
    case root
    case tutorials
    case news
    case spaces
    case appearance
    case about
    case freezing
    case sync
  }

  enum Appearance: String, CaseIterable {
    case automatic
    case light
    case dark

    var scheme: ColorScheme? {
      switch self {
      case .automatic: nil
      case .light: .light
      case .dark: .dark
      }
    }
  }

  /// Automatique, Clair, Sombre (the settings).
  var appearance: Appearance {
    didSet { UserDefaults.standard.set(appearance.rawValue, forKey: "bro.appearance") }
  }
  /// The gestures' sounds (Sounds.swift), on unless turned off.
  var gestureSounds = UserDefaults.standard.object(forKey: Sounds.key) == nil
    || UserDefaults.standard.bool(forKey: Sounds.key)
  {
    didSet { UserDefaults.standard.set(gestureSounds, forKey: Sounds.key) }
  }
  /// The welcome tour: at first launch, and from the settings.
  var showOnboarding: Bool
  /// An update's news, still to show (News.swift).
  var newsIsDue: Bool

  /// Live web views at most (the shown tab, a playing one and the most
  /// recently shown ones); the others are frozen.
  static let liveLimit = 6

  @ObservationIgnored var activity: NSUserActivity?
  @ObservationIgnored private var saveTask: Task<Void, Never>?
  @ObservationIgnored private var toastTask: Task<Void, Never>?
  @ObservationIgnored private lazy var privateStore = WKWebsiteDataStore
    .nonPersistent()

  init() {
    var state = DemoData.isRequested ? DemoData.state()
      : BrowserState.load(from: Store.state) ?? .firstStart(perso: String(localized: "Perso"),
                     travail: String(localized: "Travail"))
    // Every Space shares the sign-ins, before any page: none opens in a
    // store about to go (shareSignIns).
    let activeOwn = state.spaces.first { $0.id == state.activeSpace }?.partition ?? ""
    let separate = DemoData.isRequested ? [] : state.spaces.shareSignIns(active: state.activeSpace)
    spaces = state.spaces
    favorites = state.favorites
    activeSpaceID = state.activeSpace
    shown = state.shown
    history = History.load(from: Store.history)
    appearance = Appearance(rawValue: UserDefaults.standard.string(forKey: "bro.appearance") ?? "")
      ?? .automatic
    showOnboarding = ProcessInfo.processInfo.arguments.contains("-bro-onboarding")
      || (!DemoData.isRequested && !UserDefaults.standard.bool(forKey: Onboarding.seenKey))
    newsIsDue = News.isDue()
    tabs = state.tabs.map { record in
      let tab = Tab(record: record)
      tab.snapshot = Store.snapshot(for: record.id)
      return tab
    }
    for tab in tabs { tab.delegate = self }
    blocker.browser = self
    downloads.onMessage = { [weak self] in self?.showToast($0) }
    blocker.onChange = { [weak self] in self?.applyBlocking() }
    if let current {
      wake(current)
    } else {
      search = Search(newTab: true)
    }
    startFreezing()
    openRequestedScreen()
    startSync()
    shareSignIns(separate, winner: activeOwn)
  }

  /// For checking a screen in the simulator: `-bro-open tabs`, `settings`,
  /// `settings:spaces` (`appearance`, `about`, `freezing`, `tutorials`, `news`),
  /// `tutorial:newTab` (Tutorial's), `shield`, `plus`, or an address (a new
  /// tab).
  private func openRequestedScreen() {
    let arguments = ProcessInfo.processInfo.arguments
    guard let index = arguments.firstIndex(of: "-bro-open"), index + 1 < arguments.count
    else { return }
    if arguments[index + 1].hasPrefix("http"), let url = URL(string: arguments[index + 1]) {
      openNewTab(url)
      return
    }
    let parts = arguments[index + 1].split(separator: ":").map(String.init)
    switch parts[0] {
    case "tabs": screen = .tabs
    case "shield": overlay = .shield
    case "tutorial":
      overlay = parts.count > 1 ? Tutorial(rawValue: parts[1]).map { .tutorial($0) } : nil
    case "plus":
      screen = .tabs
      overlay = .plusMenu
    case "settings":
      screen = .settings
      settingsPage = switch parts.count > 1 ? parts[1] : "" {
      case "spaces": .spaces
      case "tutorials": .tutorials
      case "news": .news
      case "appearance": .appearance
      case "about": .about
      case "freezing": .freezing
      case "sync": .sync
      default: .root
      }
    default: break
    }
  }

  // MARK: - What is shown

  var space: Space {
    spaces.first { $0.id == activeSpaceID } ?? spaces[0]
  }

  var spaceIndex: Int {
    spaces.firstIndex { $0.id == activeSpaceID } ?? 0
  }

  var current: Tab? { shownTab(in: activeSpaceID) }

  /// The screen to show: the Tabs view when there is no page (nothing opened
  /// yet, the last tab closed), never an empty one. Not under the tour: it
  /// covers everything, for VoiceOver too.
  var shownScreen: Screen {
    screen == .browse && current == nil && !showOnboarding ? .tabs : screen
  }

  func shownTab(in spaceID: String) -> Tab? {
    guard let id = shown[spaceID] else { return nil }
    return tabs.first { $0.id == id }
  }

  func tab(_ id: String) -> Tab? { tabs.first { $0.id == id } }

  func tab(forPinned entryID: String) -> Tab? {
    tabs.first { $0.record.pinned == entryID }
  }

  func tab(forFavorite favoriteID: String) -> Tab? {
    tabs.first { $0.record.favorite == favoriteID }
  }

  /// A Space's "Aujourd'hui": its tabs that are neither pinned nor
  /// favorites, the newest first.
  func todayTabs(in spaceID: String) -> [Tab] {
    tabs.filter { $0.record.space == spaceID && $0.record.isToday }
  }

  /// The favorites a Space shows: its own, or the shared ones.
  func favorites(in spaceID: String) -> [Favorite] {
    let scope = spaces.first { $0.id == spaceID }?.favoritesScope ?? ""
    return favorites.filter { $0.space == scope }
  }

  /// A Space's pages in the bar's order: its open favorites, its pinned
  /// sites, then today's.
  enum Page: Equatable {
    case pinned(PinnedEntry)
    case tab(Tab)

    static func == (a: Page, b: Page) -> Bool {
      switch (a, b) {
      case (.pinned(let x), .pinned(let y)): x.id == y.id
      case (.tab(let x), .tab(let y)): x === y
      default: false
      }
    }
  }

  func pages(in spaceID: String) -> [Page] {
    let sites = spaces.first { $0.id == spaceID }?.pinned.sites ?? []
    let favorites = favorites(in: spaceID).compactMap { tab(forFavorite: $0.id) }
    return favorites.map { .tab($0) } + sites.map { .pinned($0) }
      + todayTabs(in: spaceID).map { .tab($0) }
  }

  /// Where the shown tab is among its Space's pages, and how many there are.
  var position: (index: Int, count: Int)? {
    guard let current else { return nil }
    let all = pages(in: activeSpaceID)
    let index = all.firstIndex {
      switch $0 {
      case .pinned(let entry): entry.id == current.record.pinned
      case .tab(let tab): tab === current
      }
    }
    return index.map { ($0, all.count) }
  }

  /// "Perso · 2/5".
  var positionLabel: String {
    if current?.record.isPrivate == true {
      return String(localized: "Navigation privée")
    }
    guard let position else { return space.name }
    return "\(space.name) · \(position.index + 1)/\(position.count)"
  }

  /// The page before or after the shown one in its Space (the bar's swipe).
  func neighbor(after: Bool) -> Page? {
    let all = pages(in: activeSpaceID)
    guard let position else { return after ? all.first : nil }
    let i = position.index + (after ? 1 : -1)
    return all.indices.contains(i) ? all[i] : nil
  }

  func show(_ page: Page) {
    switch page {
    case .pinned(let entry): openPinned(entry, in: activeSpaceID)
    case .tab(let tab): show(tab)
    }
  }

  /// Shows `tab` (its Space too), awake.
  func show(_ tab: Tab) {
    let spaceID = tab.record.space.isEmpty ? activeSpaceID : tab.record.space
    if let previous = current, previous !== tab {
      Task { await previous.takeSnapshot() }
      leaving(previous)
    }
    if miniPlayer === tab {
      miniPlayer = nil
      miniPlayerTask?.cancel()
    }
    activeSpaceID = spaceID
    shown[spaceID] = tab.id
    tab.record.lastShown = .now
    wake(tab)
    screen = .browse
    search = nil
    enforceLiveLimit()
    updateActivity()
    scheduleSave()
  }

  func switchSpace(to id: String) {
    guard spaces.contains(where: { $0.id == id }) else { return }
    activeSpaceID = id
    scheduleSave()
  }

  // MARK: - Opening

  /// What was typed in the search field: an address or a search, in the
  /// shown tab or a new one.
  func open(_ text: String) {
    guard let url = AddressInput.resolve(text, engine: space.searchEngine)
    else { return }
    let request = search ?? Search(newTab: false)
    if !request.newTab, let tab = current {
      tab.load(url)
      search = nil
      screen = .browse
    } else {
      openNewTab(url, isPrivate: request.isPrivate)
    }
  }

  /// A new "Aujourd'hui" tab at the top of the active Space.
  @discardableResult
  func openNewTab(_ url: URL, isPrivate: Bool = false) -> Tab {
    let record = TabRecord(space: activeSpaceID, url: url.absoluteString,
                           isPrivate: isPrivate)
    let tab = Tab(record: record)
    tab.delegate = self
    tabs.insert(tab, at: 0)
    show(tab)
    if isPrivate {
      showToast(String(localized: "Onglet privé · rien n’est enregistré"))
    }
    return tab
  }

  /// A pinned site: its tab, or a new one.
  func openPinned(_ entry: PinnedEntry, in spaceID: String) {
    if let tab = tab(forPinned: entry.id) {
      show(tab)
      return
    }
    let record = TabRecord(space: spaceID, url: entry.url, title: entry.title,
                           pinned: entry.id)
    let tab = Tab(record: record)
    tab.delegate = self
    tabs.append(tab)
    show(tab)
  }

  /// A favorite: its tab (shared by the Spaces), or a new one.
  func openFavorite(_ favorite: Favorite) {
    if let tab = tab(forFavorite: favorite.id) {
      show(tab)
      return
    }
    let record = TabRecord(space: "", url: favorite.url,
                           title: favorite.title, favorite: favorite.id)
    let tab = Tab(record: record)
    tab.delegate = self
    tabs.append(tab)
    show(tab)
  }

  // MARK: - Closing, freezing

  func close(_ tab: Tab, toast: Bool = true) {
    _ = tab.freeze()
    Store.forget(tab.id)
    tabs.removeAll { $0 === tab }
    for (spaceID, id) in shown where id == tab.id {
      shown[spaceID] = todayTabs(in: spaceID).first?.id
    }
    if let current { wake(current) }
    if toast { showToast(String(localized: "Onglet fermé")) }
    scheduleSave()
  }

  /// "Nettoyer": closes a Space's tabs of the day, but the shown one.
  func clean(_ spaceID: String) {
    let keep = shown[spaceID]
    let closing = todayTabs(in: spaceID).filter { $0.id != keep }
    for tab in closing { close(tab, toast: false) }
    let name = spaces.first { $0.id == spaceID }?.name ?? ""
    showToast(String(localized: "\(closing.count) onglets fermés dans \(name)"))
  }

  func freeze(_ tab: Tab) {
    Task {
      await tab.takeSnapshot()
      Store.saveSnapshot(tab.snapshot, for: tab.id)
    }
    Store.saveInteractionState(tab.freeze(), for: tab.id)
  }

  /// "Geler l'onglet": the shown tab sleeps, the next awake tab of the day
  /// shows.
  func freezeCurrent() {
    guard let tab = current else { return }
    let next = todayTabs(in: activeSpaceID).first { $0 !== tab && !$0.isFrozen }
      ?? todayTabs(in: activeSpaceID).first { $0 !== tab }
    guard let next else { return }
    show(next)
    freeze(tab)
    showToast(String(localized: "Onglet gelé · mémoire libérée"))
  }

  /// "Geler les onglets inactifs": every live tab but the shown ones.
  func freezeInactive() {
    let keep = Set(shown.values)
    let live = tabs.filter { !$0.isFrozen && !keep.contains($0.id) }
    for tab in live { freeze(tab) }
    showToast(live.isEmpty
      ? String(localized: "Aucun onglet à geler")
      : String(localized: "\(live.count) onglets gelés"))
  }

  /// Too many live web views: the least recently shown go to sleep.
  func enforceLiveLimit() {
    let live = tabs.filter { !$0.isFrozen && $0 !== current && $0 !== miniPlayer }
      .sorted { $0.record.lastShown > $1.record.lastShown }
    for tab in live.dropFirst(Self.liveLimit - 1) { freeze(tab) }
  }

  /// iOS is short of memory: every tab but the shown one sleeps.
  func freezeForMemory() {
    for tab in tabs where !tab.isFrozen && tab !== current && tab !== miniPlayer {
      freeze(tab)
    }
  }

  /// Adds a tab at `index` (a window a page opened).
  func insertTab(_ tab: Tab, at index: Int) {
    tabs.insert(tab, at: min(index, tabs.count))
  }

  /// Takes a tab in, asleep (a pinned site or favorite about to be moved).
  func adopt(_ record: TabRecord) -> Tab {
    let tab = Tab(record: record)
    tab.delegate = self
    tabs.append(tab)
    return tab
  }

  private func wake(_ tab: Tab) {
    guard tab.isFrozen else { return }
    tab.wake(configuration: configuration(for: tab.record),
             state: Store.interactionState(for: tab.id))
  }

  // MARK: - Pinned sites, favorites, Spaces

  func addFavorite(_ tab: Tab) {
    guard tab.record.favorite == nil else { return }
    // In the list its Space shows.
    let scope = spaces.first { $0.id == tab.record.space }?.favoritesScope ?? ""
    let favorite = Favorite(title: tab.title, url: tab.record.url, space: scope)
    favorites.append(favorite)
    if let entry = tab.record.pinned {
      unpin(entry: entry)
    }
    tab.record.pinned = nil
    tab.record.favorite = favorite.id
    tab.record.space = ""
    showToast(String(localized: "Ajouté aux favoris"))
    scheduleSave()
  }

  /// Back to the Space's tabs of the day.
  func removeFavorite(_ favorite: Favorite, to spaceID: String? = nil) {
    favorites.removeAll { $0.id == favorite.id }
    let target = spaceID ?? activeSpaceID
    if let tab = tab(forFavorite: favorite.id) {
      tab.record.favorite = nil
      tab.record.space = target
      moveToTop(tab)
    }
    showToast(target == activeSpaceID
      ? String(localized: "Retiré des favoris")
      : String(localized: "Retiré des favoris · \(name(of: target))"))
    scheduleSave()
  }

  func setSize(_ size: Favorite.Size, of favoriteID: String) {
    guard let i = favorites.firstIndex(where: { $0.id == favoriteID }) else {
      return
    }
    favorites[i].size = size
    scheduleSave()
  }

  /// Pins a tab in a Space (in a folder, or at the end).
  func pin(_ tab: Tab, in spaceID: String, folder: String? = nil) {
    if let favorite = tab.record.favorite {
      favorites.removeAll { $0.id == favorite }
      tab.record.favorite = nil
    }
    if let entryID = tab.record.pinned,
      let entry = takeEntry(entryID)
    {
      add(entry, in: spaceID, folder: folder)
    } else {
      var entry = PinnedEntry.site(title: tab.title, url: tab.record.url)
      entry.title = tab.title.isEmpty ? tab.host : tab.title
      add(entry, in: spaceID, folder: folder)
      tab.record.pinned = entry.id
    }
    tab.record.space = spaceID
    let folderName = folder.flatMap { id in
      spaces.first { $0.id == spaceID }?.pinned.find(id)?.title
    }
    showToast(folderName.map { String(localized: "Rangé dans « \($0) »") }
      ?? String(localized: "Épinglé dans \(name(of: spaceID))"))
    scheduleSave()
  }

  /// A pinned site goes back to the tabs of the day (or away, closed).
  func unpin(entry entryID: String) {
    _ = takeEntry(entryID)
    if let tab = tab(forPinned: entryID) {
      tab.record.pinned = nil
      moveToTop(tab)
    }
    scheduleSave()
  }

  /// A tab, pinned site or favorite to another Space's tabs of the day.
  func move(_ tab: Tab, to spaceID: String) {
    if let favorite = tab.record.favorite {
      if let f = favorites.first(where: { $0.id == favorite }) {
        removeFavorite(f, to: spaceID)
      }
      return
    }
    if let entry = tab.record.pinned {
      _ = takeEntry(entry)
      tab.record.pinned = nil
    }
    let from = tab.record.space
    tab.record.space = spaceID
    moveToTop(tab)
    if shown[from] == tab.id {
      shown[from] = todayTabs(in: from).first?.id
    }
    if from != spaceID {
      showToast(String(localized: "Déplacé vers \(name(of: spaceID))"))
    }
    scheduleSave()
  }

  func addFolder(named name: String, in spaceID: String) {
    guard let i = spaces.firstIndex(where: { $0.id == spaceID }) else { return }
    spaces[i].pinned.insert(.folder(title: name), at: 0)
    showToast(String(localized: "Dossier « \(name) » créé"))
    scheduleSave()
  }

  func renameEntry(_ entryID: String, to name: String) {
    for i in spaces.indices {
      spaces[i].pinned.update(entryID) {
        $0.title = name
        if !$0.isFolder { $0.renamed = true }
      }
    }
    scheduleSave()
  }

  func toggleFolder(_ folderID: String, in spaceID: String) {
    guard let i = spaces.firstIndex(where: { $0.id == spaceID }) else { return }
    spaces[i].pinned.update(folderID) { $0.expanded.toggle() }
    scheduleSave()
  }

  /// Deletes a folder: its sites go up a level (keep) or close with it.
  func deleteFolder(_ folderID: String, keepSites: Bool) {
    for i in spaces.indices {
      guard let folder = spaces[i].pinned.find(folderID) else { continue }
      if keepSites {
        spaces[i].pinned.dissolve(folderID)
        showToast(String(
          localized: "Dossier supprimé · \(folder.children.sites.count) onglets gardés"))
      } else {
        _ = spaces[i].pinned.take(folderID)
        for site in folder.children.sites {
          if let tab = tab(forPinned: site.id) { close(tab, toast: false) }
        }
        showToast(String(localized: "Dossier supprimé"))
      }
    }
    scheduleSave()
  }

  @discardableResult
  func addSpace(named name: String, hue: Int) -> Space {
    let new = Space(name: name, hue: hue)
    spaces.append(new)
    activeSpaceID = new.id
    showToast(String(localized: "Space « \(name) » créé"))
    scheduleSave()
    return new
  }

  func updateSpace(_ id: String, name: String, hue: Int) {
    guard let i = spaces.firstIndex(where: { $0.id == id }) else { return }
    spaces[i].name = name
    spaces[i].hue = hue
    scheduleSave()
  }

  /// Deletes a Space, its tabs and website data (favorites stay).
  func deleteSpace(_ id: String) {
    guard spaces.count > 1, let i = spaces.firstIndex(where: { $0.id == id })
    else { return }
    let gone = spaces[i]
    for tab in tabs where tab.record.space == id { close(tab, toast: false) }
    spaces.remove(at: i)
    shown[id] = nil
    if activeSpaceID == id {
      activeSpaceID = spaces[max(0, i - 1)].id
    }
    if !gone.partition.isEmpty,
      !spaces.contains(where: { $0.partition == gone.partition })
    {
      WKWebsiteDataStore.remove(forIdentifier: Self.storeID(gone.partition)) {
        _ in
      }
    }
    showToast(String(localized: "Space « \(gone.name) » supprimé"))
    scheduleSave()
  }

  func moveSpace(from source: Int, to destination: Int) {
    guard spaces.indices.contains(source) else { return }
    let space = spaces.remove(at: source)
    spaces.insert(space, at: min(destination, spaces.count))
    scheduleSave()
  }

  func name(of spaceID: String) -> String {
    spaces.first { $0.id == spaceID }?.name ?? ""
  }

  private func takeEntry(_ id: String) -> PinnedEntry? {
    for i in spaces.indices {
      if let entry = spaces[i].pinned.take(id) { return entry }
    }
    return nil
  }

  private func add(_ entry: PinnedEntry, in spaceID: String, folder: String?) {
    guard let i = spaces.firstIndex(where: { $0.id == spaceID }) else { return }
    spaces[i].pinned.add(entry, toFolder: folder)
  }

  /// To the top of its Space's tabs of the day.
  /// A tab of the day dragged before or after another of its Space: the
  /// order of "Aujourd'hui" (and of the bar's pages) is the user's.
  func reorder(_ tabID: String, next otherID: String, after: Bool) {
    guard tabID != otherID,
      let from = tabs.firstIndex(where: { $0.id == tabID }),
      let other = tabs.first(where: { $0.id == otherID }),
      other.record.space == tabs[from].record.space
    else { return }
    let tab = tabs.remove(at: from)
    guard let to = tabs.firstIndex(where: { $0 === other }) else {
      tabs.insert(tab, at: from)
      return
    }
    tabs.insert(tab, at: after ? to + 1 : to)
    scheduleSave()
  }

  private func moveToTop(_ tab: Tab) {
    tabs.removeAll { $0 === tab }
    tabs.insert(tab, at: 0)
  }

  // MARK: - Web views

  /// A tab's web view settings: its Space's website data, Bro's content
  /// rules and scripts.
  func configuration(for record: TabRecord) -> WKWebViewConfiguration {
    let configuration = WKWebViewConfiguration()
    configuration.allowsInlineMediaPlayback = true
    configuration.allowsPictureInPictureMediaPlayback = true
    configuration.mediaTypesRequiringUserActionForPlayback = .audio
    // As Safari's: without it, some sites serve a reduced page.
    configuration.applicationNameForUserAgent =
      "Version/26.0 Mobile/15E148 Safari/604.1"
    configuration.websiteDataStore = dataStore(for: record)
    blocker.install(into: configuration.userContentController,
                    for: URL(string: record.url))
    return configuration
  }

  /// The blocker changed (on, off, a site): live pages get the new rules
  /// for their next load.
  func applyBlocking() {
    for tab in tabs {
      guard let controller = tab.webView?.configuration.userContentController
      else { continue }
      blocker.apply(to: controller, for: tab.url)
    }
  }

  func dataStore(for record: TabRecord) -> WKWebsiteDataStore {
    if record.isPrivate { return privateStore }
    let space = spaces.first { $0.id == record.space }
    guard let partition = space?.partition, !partition.isEmpty else {
      return .default()
    }
    return WKWebsiteDataStore(forIdentifier: Self.storeID(partition))
  }

  // MARK: - Shared sign-ins

  /// The stores whose cookies are still to join the shared one (the
  /// winner's last), the one whose cookies win, then the stores still to
  /// delete: kept across launches until done.
  private static let signInsToMergeKey = "bro.signIns.toMerge"
  private static let signInsWinnerKey = "bro.signIns.winner"
  private static let signInsToRemoveKey = "bro.signIns.toRemove"

  /// Every Space shares the app's sign-ins, as on the Mac (2026-11-10), as
  /// in Arc: the cookies of the Spaces that kept their own (`separate`) join
  /// the shared store, then their stores go. A cookie the shared store
  /// already has stays, unless the active Space had its own (`winner`): the
  /// account last used wins. Their other site data (storage, cache) goes
  /// with them, as on the Mac.
  private func shareSignIns(_ separate: [String], winner: String) {
    let defaults = UserDefaults.standard
    if !separate.isEmpty {
      var toMerge = defaults.stringArray(forKey: Self.signInsToMergeKey) ?? []
      toMerge.removeAll { separate.contains($0) }
      defaults.set(toMerge + separate, forKey: Self.signInsToMergeKey)
      if !winner.isEmpty { defaults.set(winner, forKey: Self.signInsWinnerKey) }
      scheduleSave()
    }
    Task { await Self.mergeSignIns() }
  }

  /// A store's cookies: WebKit reads them from disk once a page uses the
  /// store, so a blank one does, out of sight.
  private static func cookies(in partition: String) async -> [HTTPCookie] {
    let configuration = WKWebViewConfiguration()
    configuration.websiteDataStore = WKWebsiteDataStore(forIdentifier: storeID(partition))
    let view = WKWebView(frame: .zero, configuration: configuration)
    view.loadHTMLString("", baseURL: URL(string: "about:blank"))
    // Read when ready; none after 3 s: the Space had none.
    for _ in 0..<6 {
      try? await Task.sleep(for: .milliseconds(500))
      let cookies = await configuration.websiteDataStore.httpCookieStore.allCookies()
      if !cookies.isEmpty { return cookies }
    }
    _ = view
    return []
  }

  private static func mergeSignIns() async {
    let defaults = UserDefaults.standard
    let toMerge = defaults.stringArray(forKey: signInsToMergeKey) ?? []
    if !toMerge.isEmpty {
      let winner = defaults.string(forKey: signInsWinnerKey)
      let shared = WKWebsiteDataStore.default().httpCookieStore
      func key(_ c: HTTPCookie) -> String { "\(c.name)|\(c.domain)|\(c.path)" }
      var present = Set(await shared.allCookies().map(key))
      // The winner's last: its cookies replace the others'.
      let ordered = toMerge.filter { $0 != winner } + toMerge.filter { $0 == winner }
      var moved = 0
      for partition in ordered {
        let cookies = await cookies(in: partition)
        CloudSync.log("sign-ins: \(cookies.count) cookies in \(partition)\(partition == winner ? " (wins)" : "")")
        for cookie in cookies where partition == winner || !present.contains(key(cookie)) {
          await shared.setCookie(cookie)
          present.insert(key(cookie))
          moved += 1
        }
      }
      var toRemove = defaults.stringArray(forKey: signInsToRemoveKey) ?? []
      toRemove += toMerge.filter { !toRemove.contains($0) }
      defaults.set(toRemove, forKey: signInsToRemoveKey)
      defaults.removeObject(forKey: signInsToMergeKey)
      defaults.removeObject(forKey: signInsWinnerKey)
      CloudSync.log("sign-ins: \(moved) cookies from \(toMerge.count) Spaces joined the shared store")
    }
    // A store still held can't go yet: next launch. One already gone (or
    // never made) is done.
    var left: [String] = []
    let existing = Set(await WKWebsiteDataStore.allDataStoreIdentifiers)
    for partition in defaults.stringArray(forKey: signInsToRemoveKey) ?? []
    where existing.contains(storeID(partition)) {
      do {
        try await WKWebsiteDataStore.remove(forIdentifier: storeID(partition))
      } catch {
        left.append(partition)
      }
    }
    defaults.set(left, forKey: signInsToRemoveKey)
  }

  /// A partition's website data store: its UUID (a Space's id), or one
  /// derived from it.
  static func storeID(_ partition: String) -> UUID {
    if let uuid = UUID(uuidString: partition) { return uuid }
    let digest = Array(Insecure.MD5.hash(data: Data(partition.utf8)))
    return UUID(uuid: (digest[0], digest[1], digest[2], digest[3], digest[4],
                       digest[5], digest[6], digest[7], digest[8], digest[9],
                       digest[10], digest[11], digest[12], digest[13],
                       digest[14], digest[15]))
  }

  // MARK: - Saving

  func showToast(_ text: String) {
    toast = text
    toastTask?.cancel()
    toastTask = Task {
      try? await Task.sleep(for: .seconds(2.2))
      if !Task.isCancelled { toast = nil }
    }
  }

  /// Saves soon (several changes in a row: once).
  func scheduleSave() {
    saveTask?.cancel()
    saveTask = Task {
      try? await Task.sleep(for: .milliseconds(500))
      if !Task.isCancelled { save() }
    }
  }

  /// Saves everything now, the live pages' history included (the app is
  /// going to the background).
  func saveAll() {
    for tab in tabs where !tab.isFrozen && !tab.record.isPrivate {
      Store.saveInteractionState(tab.interactionState, for: tab.id)
    }
    save()
    cloud?.storeNow()
  }

  private func save() {
    let state = BrowserState(
      spaces: spaces, favorites: favorites, tabs: tabs.map(\.record),
      activeSpace: activeSpaceID,
      shown: shown.filter { id in
        tabs.contains { $0.id == id.value && !$0.record.isPrivate }
      })
    try? state.save(to: Store.state)
    try? history.save(to: Store.history)
    cloud?.localChanged(tabs: syncDeviceTabs)
  }

  // MARK: - Sync

  /// The state iCloud merged (another device's changes, or the first
  /// sync's matching): shown and saved. `ids`: this device's ids the first
  /// sync replaced with the other device's; tabs follow them.
  func adoptSynced(_ snapshot: SyncSnapshot, ids: [String: String]) {
    if !ids.isEmpty {
      for tab in tabs {
        tab.record.space = ids[tab.record.space] ?? tab.record.space
        tab.record.pinned = tab.record.pinned.map { ids[$0] ?? $0 }
        tab.record.favorite = tab.record.favorite.map { ids[$0] ?? $0 }
      }
      activeSpaceID = ids[activeSpaceID] ?? activeSpaceID
      shown = Dictionary(shown.map { (ids[$0.key] ?? $0.key, ids[$0.value] ?? $0.value) },
                         uniquingKeysWith: { a, _ in a })
      openOnly = Set(openOnly.map { ids[$0] ?? $0 })
    }
    guard !snapshot.spaces.isEmpty else { return }
    CloudSync.log("reçu : \(snapshot.spaces.map { "\($0.name) (\($0.pinned.sites.count))" }), "
      + "favoris \(snapshot.favorites.map(\.title)), historique \(snapshot.visits.count), "
      + "anti-pub coupé \(snapshot.adblockOff.sorted())")
    let before = spaces
    spaces = snapshot.spaces
    favorites = snapshot.favorites
    syncedSettings = snapshot.settings
    UserDefaults.standard.set(snapshot.settings, forKey: "bro.sync.settings")
    blocker.setDisabledHosts(snapshot.adblockOff)
    // The history: the synced days as merged, older visits as they were.
    let since = Date.now.addingTimeInterval(-Double(SyncSnapshot.historyDays) * 86_400)
    history = History(visits: snapshot.visits + history.visits.filter { $0.date < since })

    // What the other device removed: its tabs here follow.
    let spaceIDs = Set(spaces.map(\.id))
    for tab in tabs where !tab.record.space.isEmpty && !spaceIDs.contains(tab.record.space) {
      close(tab, toast: false)
    }
    let pinnedIDs = Set(spaces.flatMap { $0.pinned.sites.map(\.id) })
    let favoriteIDs = Set(favorites.map(\.id))
    for tab in tabs {
      if let pinned = tab.record.pinned, !pinnedIDs.contains(pinned) {
        tab.record.pinned = nil
      }
      if let favorite = tab.record.favorite, !favoriteIDs.contains(favorite) {
        tab.record.favorite = nil
        tab.record.space = activeSpaceID
      }
    }
    if !spaceIDs.contains(activeSpaceID) { activeSpaceID = spaces[0].id }
    shown = shown.filter { spaceIDs.contains($0.key) && tab($0.value) != nil }
    // A Space deleted there: its sign-ins here go too, unless shared.
    for gone in before where !spaceIDs.contains(gone.id) && !gone.partition.isEmpty
      && !spaces.contains(where: { $0.partition == gone.partition })
    {
      WKWebsiteDataStore.remove(forIdentifier: Self.storeID(gone.partition)) { _ in }
    }
    scheduleSave()
  }
}
