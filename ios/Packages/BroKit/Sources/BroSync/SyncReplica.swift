import BroKit
import Foundation

/// One device's side of the sync (docs/SYNC.md §3–4), without the network:
/// the records as last known, what this device changed and must send, and
/// how what arrives is merged. CloudKit's engine (S2) moves records between
/// it and the server; tests use a fake server.
///
/// The app hands it its state after each change (`record(_:tabs:now:)`):
/// the replica finds what changed by comparing with what it knows, field by
/// field, so the app needs no bookkeeping. What arrives (`receive`) gives a
/// new state (`snapshot(local:)`) for the app to show and save.
public struct SyncReplica: Codable, Sendable {
  public let device: String
  /// Every record known, merged: the server's plus this device's changes.
  public private(set) var records: [String: SyncRecord] = [:]
  /// Records to send (saved or changed here, or merged and still ahead of
  /// the server's).
  public private(set) var pendingSaves: Set<String> = []
  /// Records deleted here, not yet deleted on the server.
  public private(set) var pendingDeletes: Set<String> = []
  /// The records the app's state showed last time: only those can be
  /// deleted by leaving the state (an element that arrived but couldn't be
  /// shown, a pinned site before its Space, is never deleted for it).
  private var shown: Set<String> = []
  /// The first sync (matching this device's elements with the server's) is
  /// done.
  public internal(set) var joined = false

  public init(device: String) {
    self.device = device
  }

  // MARK: - Local changes

  /// This device's state now: what differs from the known records becomes
  /// changes to send. `tabs`: this device's open tabs (nil: unchanged).
  public mutating func record(_ snapshot: SyncSnapshot, tabs: DeviceTabs? = nil,
                              now: Date = .now) {
    let stamp = Stamp(date: now, device: device)
    var produced = SyncMapping.records(from: snapshot, now: now)
    // Order keys, group by group, keeping the known ones still in order.
    var groups: [String: [Int]] = [:]
    for (i, item) in produced.enumerated() {
      if let group = item.group { groups[group, default: []].append(i) }
    }
    for indices in groups.values {
      let names = indices.map { produced[$0].record.name }
      let existing = names.reduce(into: [String: String]()) { result, name in
        if let order = records[name]?["order"]?.string { result[name] = order }
      }
      let keys = OrderKey.assign(names, existing: existing)
      for i in indices {
        produced[i].record.fields["order"] = .string(keys[produced[i].record.name]!)
      }
    }
    var now = Set<String>()
    for (record, _) in produced {
      now.insert(record.name)
      apply(record, stamp: stamp)
    }
    if let tabs {
      var record = SyncMapping.record(from: tabs)
      // The same tabs: not sent again for a newer date alone.
      if let known = records[record.name], known["tabs"] == record["tabs"],
        known["name"] == record["name"]
      {
        record.fields["updated"] = known["updated"]
      }
      apply(record, stamp: stamp)
    }
    // Shown before, gone now: deleted here. Visits leave the state when
    // they get old, not only when deleted: `clearHistory()` deletes them.
    for name in shown.subtracting(now) where records[name]?.type != .visit {
      delete(name)
    }
    shown = now
  }

  /// Forgets the history everywhere (the app's "Effacer l'historique").
  public mutating func clearHistory() {
    for (name, record) in records where record.type == .visit { delete(name) }
  }

  /// Sends a tab to device `to` (its id): it opens there.
  public mutating func sendTab(url: String, title: String, to: String, from name: String,
                               now: Date = .now) {
    apply(SyncRecord(type: .sent, key: UUID().uuidString.lowercased(), fields: [
      "to": .string(to), "url": .string(url), "title": .string(title),
      "from": .string(name), "date": .date(now),
    ]), stamp: Stamp(date: now, device: device))
  }

  /// The tabs other devices sent here, the oldest first: handed once, their
  /// records deleted.
  public mutating func takeReceivedTabs() -> [SentTab] {
    let mine = records.values.filter { $0.type == .sent && $0["to"]?.string == device }
    for record in mine { delete(record.name) }
    return mine.compactMap(SentTab.init).sorted { $0.date < $1.date }
  }

  /// Forgets these pages everywhere (one entry deleted from the history).
  public mutating func deleteVisits(_ urls: Set<String>) {
    for url in urls { delete(SyncRecord.name(.visit, SyncMapping.digest(url))) }
  }

  private mutating func apply(_ produced: SyncRecord, stamp: Stamp) {
    var record = records[produced.name]
      ?? SyncRecord(type: produced.type, key: produced.key)
    var changed = false
    for (key, value) in produced.fields where record.fields[key] != value {
      record.fields[key] = value
      record.stamps[key] = stamp
      changed = true
    }
    // Fields this device doesn't know (the Mac's Space intensity on the
    // iPhone) are left as they are.
    guard changed else { return }
    records[produced.name] = record
    pendingSaves.insert(produced.name)
    pendingDeletes.remove(produced.name)
  }

  private mutating func delete(_ name: String) {
    guard records.removeValue(forKey: name) != nil else { return }
    pendingSaves.remove(name)
    pendingDeletes.insert(name)
  }

  // MARK: - Sending

  public var recordsToSave: [SyncRecord] {
    pendingSaves.compactMap { records[$0] }.sorted { $0.name < $1.name }
  }

  /// The server took these (with its new versions).
  public mutating func didSave(_ saved: [SyncRecord]) {
    for record in saved {
      records[record.name]?.tag = record.tag
      // Changed again since it left: still to send.
      if records[record.name]?.fields == record.fields { pendingSaves.remove(record.name) }
    }
  }

  public mutating func didDelete(_ names: [String]) {
    pendingDeletes.subtract(names)
  }

  // MARK: - Receiving

  /// Records saved or deleted on the server by another device (or the
  /// server's version after a refused save: `merge` it, then send again).
  public mutating func receive(saved: [SyncRecord], deleted: [String] = []) {
    for remote in saved {
      if pendingDeletes.contains(remote.name) {
        // Deleted here, changed there: the deletion wins.
        continue
      }
      guard let local = records[remote.name] else {
        records[remote.name] = remote
        continue
      }
      let (merged, localWins) = local.merged(with: remote)
      records[remote.name] = merged
      // Still ahead of the server: to send (again). Else nothing left to.
      if localWins {
        pendingSaves.insert(remote.name)
      } else {
        pendingSaves.remove(remote.name)
      }
    }
    for name in deleted {
      guard let record = records[name] else { continue }
      // A folder deleted there that got a new entry here comes back, with it.
      if record.type == .pinned, record["isFolder"]?.bool == true,
        records.values.contains(where: {
          $0.type == .pinned && $0["parent"]?.string == record.key
            && pendingSaves.contains($0.name)
        })
      {
        var revived = record
        revived.tag = nil
        records[name] = revived
        pendingSaves.insert(name)
        continue
      }
      records.removeValue(forKey: name)
      pendingSaves.remove(name)
    }
  }

  /// The records the server had when this device last heard of them.
  public var onServer: Set<String> {
    Set(records.values.lazy.filter { $0.tag != nil }.map(\.name))
  }

  /// The zone's whole content was fetched from the start (this device was
  /// offline too long for its place in the changes): no deletions come
  /// with it. What was on the server before the fetch (`onServer`, read
  /// before it) and isn't in `saved` was deleted there.
  public static func deleted(whileAway onServer: Set<String>,
                             saved: [SyncRecord]) -> [String] {
    Array(onServer.subtracting(saved.map(\.name))).sorted()
  }

  // MARK: - The state to show

  /// The state the records describe, for the app to show and save. `local`
  /// gives what doesn't sync (a Space's sign-ins, open folders).
  public mutating func snapshot(local: SyncSnapshot) -> SyncSnapshot {
    let result = SyncMapping.snapshot(from: Array(records.values), local: local)
    shown = Set(SyncMapping.records(from: result, now: .now).map(\.record.name))
      .intersection(records.keys)
    return result
  }

  /// The other devices' open tabs, the most recently updated first; a
  /// device silent for `staleAfter` (put away, sync turned off) no longer.
  public var otherDevices: [DeviceTabs] {
    let since = Date.now.addingTimeInterval(-Self.staleAfter)
    return records.values
      .filter { $0.type == .tabs && $0.key != device }
      .compactMap(SyncMapping.deviceTabs(from:))
      .filter { $0.updated > since }
      .sorted { $0.updated > $1.updated }
  }

  public static let staleAfter: TimeInterval = 14 * 86_400

  /// Forgets device `id`'s open tabs everywhere (a device put away).
  public mutating func forgetDevice(_ id: String) {
    delete(SyncRecord.name(.tabs, id))
  }
}
