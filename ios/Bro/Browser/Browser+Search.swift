import BroKit
import BroSync
import Foundation

extension Browser {
  /// A tab or pinned site the search field found.
  struct TabResult: Identifiable {
    let id: String
    let page: Page
    let spaceID: String
    let title: String
    let url: URL?
    /// Shown in its Space ("Ouvert").
    let isShown: Bool
  }

  /// What the search field shows for `query`: without one, the Space's
  /// tabs of the day; with one, the matching tabs and pinned sites of every
  /// Space (4 at most), then the history (3).
  func searchResults(_ query: String) -> (tabs: [TabResult], history: [Visit]) {
    let q = SearchText.fold(query.trimmingCharacters(in: .whitespaces))
    var tabs: [TabResult] = []
    func result(_ page: Page, in spaceID: String) -> TabResult {
      switch page {
      case .pinned(let entry):
        let tab = tab(forPinned: entry.id)
        return TabResult(
          id: "p:" + entry.id, page: page, spaceID: spaceID,
          title: entry.renamed || (tab?.title ?? "").isEmpty
            ? entry.title : tab!.title,
          url: tab?.url ?? URL(string: entry.url),
          isShown: tab != nil && shownTab(in: spaceID) === tab)
      case .tab(let tab):
        return TabResult(
          id: "t:" + tab.id, page: page, spaceID: spaceID,
          title: tab.title.isEmpty ? tab.host : tab.title, url: tab.url,
          isShown: shownTab(in: spaceID) === tab)
      }
    }
    if q.isEmpty {
      tabs = todayTabs(in: activeSpaceID).prefix(4)
        .map { result(.tab($0), in: activeSpaceID) }
      return (tabs, [])
    }
    search: for space in spaces {
      for page in pages(in: space.id) {
        let r = result(page, in: space.id)
        if SearchText.fold(r.title).contains(q)
          || (r.url?.host() ?? "").lowercased().contains(q)
        {
          tabs.append(r)
          if tabs.count == 4 { break search }
        }
      }
    }
    return (tabs, Array(history.search(query, limit: 3)))
  }

  /// "hier", "lun.", "12 oct.", or the time today.
  static func when(_ date: Date, now: Date = .now) -> String {
    let calendar = Calendar.current
    if calendar.isDateInToday(date) {
      return date.formatted(date: .omitted, time: .shortened)
    }
    if calendar.isDateInYesterday(date) {
      return String(localized: "hier")
    }
    if let days = calendar.dateComponents([.day], from: date, to: now).day,
      days < 7
    {
      return date.formatted(.dateTime.weekday(.abbreviated))
    }
    return date.formatted(.dateTime.day().month(.abbreviated))
  }
}

extension Browser {
  /// The other devices' open tabs whose title or address holds `query`
  /// (3 at most), with the device's name.
  func otherDeviceResults(_ query: String) -> [(tab: DeviceTabs.Tab, device: String)] {
    let q = SearchText.fold(query.trimmingCharacters(in: .whitespaces))
    guard !q.isEmpty, let cloud else { return [] }
    var found: [(DeviceTabs.Tab, String)] = []
    for device in cloud.otherDevices {
      for tab in device.tabs
      where SearchText.fold(tab.title).contains(q) || tab.url.lowercased().contains(q) {
        found.append((tab, device.name))
        if found.count == 3 { return found }
      }
    }
    return found
  }
}
