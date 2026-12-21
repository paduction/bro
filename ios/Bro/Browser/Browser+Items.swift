import BroKit
import SwiftUI

extension Browser {
  /// Something in the Tabs view that can be swiped, lifted, dropped.
  enum Item: Hashable {
    case tab(String)
    case pinned(String)
    case folder(String)
    case favorite(String)
  }

  /// What shows over the screens.
  enum Overlay: Equatable {
    case appMenu
    case plusMenu
    case shield
    case menu(Item)
    case spaceEditor(String?)
    case folderEditor(space: String, folder: String?)
    case deleteFolder(String)
    case deleteSpace(String)
    /// An update's news.
    case news
    /// A gesture, shown in a loop.
    case tutorial(Tutorial)
  }

  /// Back to the page ("✓"); without one, a new tab's search.
  func done() {
    overlay = nil
    if let current {
      show(current)
    } else {
      screen = .browse
      search = Search(newTab: true)
    }
  }

  /// The tab behind an item; a pinned site or favorite without one gets a
  /// sleeping one.
  func tab(for item: Item) -> Tab? {
    switch item {
    case .tab(let id):
      return tab(id)
    case .pinned(let id):
      if let tab = tab(forPinned: id) { return tab }
      guard let space = spaces.first(where: { $0.pinned.find(id) != nil }),
        let entry = space.pinned.find(id)
      else { return nil }
      return adopt(TabRecord(space: space.id, url: entry.url,
                             title: entry.title, pinned: id))
    case .favorite(let id):
      if let tab = tab(forFavorite: id) { return tab }
      guard let favorite = favorites.first(where: { $0.id == id }) else {
        return nil
      }
      return adopt(TabRecord(space: "", url: favorite.url,
                             title: favorite.title, favorite: id))
    case .folder:
      return nil
    }
  }

  /// An item's icon address and title.
  func describe(_ item: Item) -> (URL?, String) {
    switch item {
    case .tab(let id):
      let tab = tab(id)
      return (tab?.url, tab.map { $0.title.isEmpty ? $0.host : $0.title } ?? "")
    case .pinned(let id):
      let entry = spaces.lazy.compactMap { $0.pinned.find(id) }.first
      return (URL(string: entry?.url ?? ""), entry?.title ?? "")
    case .favorite(let id):
      let favorite = favorites.first { $0.id == id }
      let tab = tab(forFavorite: id)
      return (URL(string: favorite?.url ?? ""),
              favorite?.title.isEmpty == false ? favorite!.title
                : (tab?.title ?? ""))
    case .folder(let id):
      return (nil, spaces.lazy.compactMap { $0.pinned.find(id) }.first?.title ?? "")
    }
  }

  func addFavorite(_ item: Item, before favoriteID: String? = nil) {
    guard let tab = tab(for: item) else { return }
    addFavorite(tab)
    if let favoriteID, let id = tab.record.favorite,
      let from = favorites.firstIndex(where: { $0.id == id }),
      let to = favorites.firstIndex(where: { $0.id == favoriteID })
    {
      let favorite = favorites.remove(at: from)
      favorites.insert(favorite, at: to)
    }
  }

  /// "Fermer": a tab closes; a pinned site is unpinned and closed; a
  /// favorite is removed and closed.
  func closeItem(_ item: Item) {
    switch item {
    case .tab(let id):
      if let tab = tab(id) { close(tab) }
    case .pinned(let id):
      for i in spaces.indices { _ = spaces[i].pinned.take(id) }
      if let tab = tab(forPinned: id) {
        close(tab)
      } else {
        showToast(String(localized: "Onglet fermé"))
        scheduleSave()
      }
    case .favorite(let id):
      favorites.removeAll { $0.id == id }
      if let tab = tab(forFavorite: id) { close(tab, toast: false) }
      showToast(String(localized: "Retiré des favoris"))
      scheduleSave()
    case .folder(let id):
      overlay = .deleteFolder(id)
    }
  }

  /// A lifted item dropped on a target (`dropTargets`' keys, or the Tabs
  /// view's own: "fav:<id>" before a favorite, "f:<id>" into a folder,
  /// "before:t:<id>" / "after:t:<id>" next to a tab of the day).
  func drop(_ item: Item, on target: String) {
    if target == "fav" {
      addFavorite(item)
    } else if target.hasPrefix("fav:") {
      addFavorite(item, before: String(target.dropFirst(4)))
    } else if target == "unfav" {
      if case .favorite(let id) = item,
        let favorite = favorites.first(where: { $0.id == id })
      {
        removeFavorite(favorite)
      }
    } else if target.hasPrefix("pin:") {
      if let tab = tab(for: item) { pin(tab, in: String(target.dropFirst(4))) }
    } else if target.hasPrefix("before:t:") || target.hasPrefix("after:t:") {
      // Between two tabs of the day: a new place in the list.
      let after = target.hasPrefix("after:")
      if case .tab(let id) = item {
        reorder(id, next: String(target.dropFirst(after ? 8 : 9)), after: after)
      }
    } else if target.hasPrefix("today:") {
      // A pinned site or favorite becomes a tab of the day.
      let space = String(target.dropFirst(6))
      let wasPinned: Bool
      if case .pinned = item { wasPinned = true } else { wasPinned = false }
      if let tab = tab(for: item) {
        let from = tab.record.space
        move(tab, to: space)
        if wasPinned, from == space {
          showToast(String(localized: "Retiré des épinglés"))
        }
      }
    } else if target.hasPrefix("f:") {
      let folder = String(target.dropFirst(2))
      if let space = spaces.first(where: { $0.pinned.find(folder) != nil }),
        let tab = tab(for: item)
      {
        pin(tab, in: space.id, folder: folder)
      }
    } else if target.hasPrefix("sp:") {
      let space = String(target.dropFirst(3))
      if case .favorite(let id) = item,
        let favorite = favorites.first(where: { $0.id == id })
      {
        removeFavorite(favorite, to: space)
      } else if let tab = tab(for: item) {
        move(tab, to: space)
      }
    } else if target == "close" {
      closeItem(item)
    }
  }

  struct DropTarget {
    let key: String
    let label: String
    let icon: AnyView
    let color: Color
  }

  /// The prototype's bar while dragging: favorites, Épinglés, the day's
  /// tabs (for a pinned site or favorite), the other Spaces, Fermer.
  func dropTargets(for item: Item) -> [DropTarget] {
    var targets: [DropTarget] = []
    let isFavorite: Bool, isTab: Bool
    if case .favorite = item { isFavorite = true } else { isFavorite = false }
    if case .tab = item { isTab = true } else { isTab = false }
    if !isFavorite {
      targets.append(DropTarget(
        key: "fav", label: String(localized: "Favoris"),
        icon: AnyView(Image(systemName: "star").font(.system(size: 15))),
        color: Theme.amber))
    }
    targets.append(DropTarget(
      key: "pin:" + activeSpaceID, label: String(localized: "Épinglés"),
      icon: AnyView(Image(systemName: "pin").font(.system(size: 15))),
      color: Theme.accent(space)))
    if !isTab {
      // Back to a plain tab, in the day's tabs.
      targets.append(DropTarget(
        key: "today:" + activeSpaceID, label: String(localized: "Aujourd’hui"),
        icon: AnyView(Image(systemName: "sun.max").font(.system(size: 15))),
        color: Theme.accent(space)))
    }
    // The item's own Space (the shown one, for a favorite or a pinned site
    // without a tab) is not a target: « Aujourd’hui » or Épinglés is.
    let own = isFavorite ? activeSpaceID
      : tab(forItemWithoutCreating: item)?.record.space ?? activeSpaceID
    for s in spaces where s.id != own {
      targets.append(DropTarget(
        key: "sp:" + s.id, label: s.name,
        icon: AnyView(Circle().frame(width: 10, height: 10)),
        color: Theme.accent(s)))
    }
    targets.append(DropTarget(
      key: "close", label: String(localized: "Fermer"),
      icon: AnyView(Image(systemName: "xmark").font(.system(size: 14, weight: .bold))),
      color: Theme.dangerFill))
    return targets
  }

  private func tab(forItemWithoutCreating item: Item) -> Tab? {
    switch item {
    case .tab(let id): tab(id)
    case .pinned(let id): tab(forPinned: id)
    case .favorite(let id): tab(forFavorite: id)
    case .folder: nil
    }
  }
}
