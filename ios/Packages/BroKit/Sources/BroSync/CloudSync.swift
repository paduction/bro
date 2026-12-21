import CloudKit
import Foundation
import Observation

/// The sync through iCloud (docs/SYNC.md §4): CloudKit's sync engine moves
/// the replica's records between this device and the user's private
/// database, zone "Bro". The app gives its state when it changes
/// (`localChanged()`) and takes the merged one (`adopt`).
///
/// Records go up with their fields and stamps as JSON, encrypted
/// (`encryptedValues`): neither Apple's servers nor anyone reading the
/// database sees addresses or titles. The record's system fields (its
/// version) come back as the replica's `tag`.
@available(macOS 14, iOS 17, *)
@MainActor @Observable
public final class CloudSync: CKSyncEngineDelegate {
  public enum Status: Equatable, Sendable {
    case starting
    case syncing
    case upToDate(Date)
    case noAccount
    case full
    case failed(String)
    /// Bro's data was erased from iCloud, here or on another device: the
    /// sync stopped here (the app turns it off: `onErased`).
    case erased
  }

  public private(set) var status: Status = .starting {
    didSet { if status != oldValue { onChange?() } }
  }
  /// The other devices' open tabs.
  public private(set) var otherDevices: [DeviceTabs] = [] {
    didSet {
      guard otherDevices != oldValue else { return }
      Self.log("appareils : " + otherDevices.map { "\($0.name) (\($0.tabs.count) onglets)" }
        .joined(separator: ", "))
      onChange?()
    }
  }
  /// The status or the other devices changed (the Mac's settings, which
  /// don't observe).
  @ObservationIgnored public var onChange: (@MainActor () -> Void)?
  /// Tabs other devices sent here: the app opens them (each once).
  @ObservationIgnored public var onTabsReceived: (@MainActor ([SentTab]) -> Void)?
  /// Bro's data was erased from iCloud: the app turns the sync off (on
  /// again, it sends this device's data).
  @ObservationIgnored public var onErased: (@MainActor () -> Void)?
  /// This device's name for the others ("iPhone", the Mac's name).
  @ObservationIgnored public var deviceName = ""

  public static let containerID = "iCloud.app.bro.Bro"
  static let batchSize = 400
  static let zoneID = CKRecordZone.ID(zoneName: "Bro")

  @ObservationIgnored private let storeURL: URL
  /// nil: the app's state can't be read now (the sync waits: never as if
  /// the app had nothing, the first sync would erase its elements).
  @ObservationIgnored private let currentState: @MainActor () -> SyncSnapshot?
  @ObservationIgnored private let adopt: @MainActor (SyncSnapshot, [String: String]) -> Void
  @ObservationIgnored private var stored: Stored
  @ObservationIgnored private var engine: CKSyncEngine?
  @ObservationIgnored private let container = CKContainer(identifier: containerID)
  /// Records fetched before the first sync's matching.
  @ObservationIgnored private var fetchedBeforeJoin: [String: SyncRecord] = [:]
  @ObservationIgnored private var saveTask: Task<Void, Never>?
  /// Received while the app's state couldn't be read.
  @ObservationIgnored private var held: (saved: [SyncRecord], deleted: [String]) = ([], [])
  /// A sync runs; another asked meanwhile runs after it.
  @ObservationIgnored private var syncing = false
  @ObservationIgnored private var syncAgain = false
  /// Started by the app (and not stopped): without an iCloud account, the
  /// sync starts when one signs in.
  @ObservationIgnored private var wanted = false
  @ObservationIgnored private var starting = false
  @ObservationIgnored private var accountObserver: (any NSObjectProtocol)?

  struct Stored: Codable {
    var engine: CKSyncEngine.State.Serialization?
    var replica: SyncReplica
    /// Where `fetchZone()` stands in the zone's changes (an archived
    /// CKServerChangeToken).
    var zoneToken: Data?
  }

  /// `storeURL`: where the sync's own state goes (a JSON file).
  /// `currentState`: the app's state now. `adopt`: the merged state to show
  /// and save, and the ids the first sync changed (tabs follow them).
  public init(storeURL: URL,
              currentState: @escaping @MainActor () -> SyncSnapshot?,
              adopt: @escaping @MainActor (SyncSnapshot, [String: String]) -> Void) {
    self.storeURL = storeURL
    self.currentState = currentState
    self.adopt = adopt
    if let data = try? Data(contentsOf: storeURL),
      let stored = try? JSONDecoder().decode(Stored.self, from: data)
    {
      self.stored = stored
    } else {
      // A new id per installation.
      stored = Stored(engine: nil, replica: SyncReplica(device: UUID().uuidString.lowercased()),
                      zoneToken: nil)
    }
    otherDevices = stored.replica.otherDevices
  }

  public var deviceID: String { stored.replica.device }

  // MARK: - Starting, stopping

  public func start() {
    wanted = true
    if accountObserver == nil {
      accountObserver = NotificationCenter.default.addObserver(
        forName: .CKAccountChanged, object: nil, queue: .main
      ) { [weak self] _ in
        MainActor.assumeIsolated { self?.accountChanged() }
      }
    }
    guard engine == nil, !starting else { return }
    starting = true
    Self.log("démarrage")
    Task {
      defer { starting = false }
      let account = try? await container.accountStatus()
      Self.log("compte iCloud : \(String(describing: account))")
      // Stopped meanwhile.
      guard wanted, engine == nil else { return }
      guard account == .available else {
        status = .noAccount
        return
      }
      // Its other devices, until the first fetch.
      otherDevices = stored.replica.otherDevices
      let configuration = CKSyncEngine.Configuration(
        database: container.privateCloudDatabase,
        stateSerialization: stored.engine, delegate: self)
      let engine = CKSyncEngine(configuration)
      self.engine = engine
      // The zone, once (saving it again each time hides the other devices'
      // changes from the next fetch); a missing zone is saved again when a
      // save says so.
      if stored.engine == nil {
        engine.state.add(pendingDatabaseChanges: [.saveZone(CKRecordZone(zoneID: Self.zoneID))])
      }
      if stored.replica.joined {
        queuePending()
      }
      await syncNow()
    }
  }

  /// Off: this device stops syncing and forgets its sync state (turned on
  /// again, it joins as a new device; nothing local is lost).
  public func stop() {
    wanted = false
    if let accountObserver { NotificationCenter.default.removeObserver(accountObserver) }
    accountObserver = nil
    forget()
  }

  /// The sync state goes (this device's id stays): the next start joins
  /// again, from what the app has.
  private func forget() {
    engine = nil
    stored = Stored(engine: nil, replica: SyncReplica(device: stored.replica.device), zoneToken: nil)
    fetchedBeforeJoin = [:]
    held = ([], [])
    otherDevices = []
    try? FileManager.default.removeItem(at: storeURL)
  }

  /// iCloud signed in or out (System Settings). Signed out, the sync
  /// pauses; signed in, it starts (or goes on: the sync engine says if it's
  /// another account, `.switchAccounts`).
  private func accountChanged() {
    guard wanted else { return }
    Task {
      let account = try? await container.accountStatus()
      Self.log("compte iCloud changé : \(String(describing: account))")
      guard wanted else { return }
      if account == .available {
        if engine == nil { start() }
      } else if engine != nil {
        engine = nil
        otherDevices = []
        status = .noAccount
      }
    }
  }

  /// Fetches what changed, then sends what's waiting.
  ///
  /// The zone is fetched here, from this device's own place in its changes:
  /// the sync engine refetches only when a notification says something
  /// changed (a Mac without them, or a notification lost, would never see
  /// the other devices' changes). The engine sends, retries, and handles
  /// the notifications; a record received twice merges the same.
  public func syncNow() async {
    guard engine != nil else {
      // No account at the start, or signed out: maybe one now.
      if wanted { start() }
      return
    }
    if syncing {
      syncAgain = true
      return
    }
    syncing = true
    defer { syncing = false }
    repeat {
      syncAgain = false
      do {
        let token = try await fetchZone()
        // Erased from iCloud meanwhile: stopped.
        guard engine != nil else { return }
        if !stored.replica.joined { join() }
        // Kept once joined only: else the next first sync would start from
        // here and miss the records already there.
        if stored.replica.joined, let token {
          stored.zoneToken = token
          scheduleStore()
        }
        // What changed while the app was closed, or without a notice: the
        // state as it is now, compared with what was sent.
        localChanged()
        try await engine?.sendChanges()
      } catch {
        report(error)
      }
    } while syncAgain
  }

  /// Fetches the zone's changes since this device's place; returns the new
  /// place (archived), or nil when there's no zone yet.
  private func fetchZone() async throws -> Data? {
    let database = container.privateCloudDatabase
    var token = stored.zoneToken.flatMap {
      try? NSKeyedUnarchiver.unarchivedObject(ofClass: CKServerChangeToken.self, from: $0)
    }
    // Fetched from the start (the first time, or this device's place too
    // old: offline for long), the zone's whole content comes, without the
    // deletions: what the server had and no longer has was deleted.
    var fromStart = token == nil
    let onServer = stored.replica.onServer
    var saved: [SyncRecord] = []
    var deleted: [String] = []
    while true {
      let changes: (modificationResultsByID: [CKRecord.ID: Result<CKDatabase.RecordZoneChange.Modification, any Error>],
                    deletions: [CKDatabase.RecordZoneChange.Deletion],
                    changeToken: CKServerChangeToken, moreComing: Bool)
      do {
        changes = try await database.recordZoneChanges(inZoneWith: Self.zoneID, since: token)
      } catch let error as CKError where error.code == .changeTokenExpired && token != nil {
        Self.log("place dans la zone trop ancienne : tout est relu")
        token = nil
        fromStart = true
        (saved, deleted) = ([], [])
        continue
      } catch let error as CKError where error.code == .zoneNotFound
        || error.code == .userDeletedZone
      {
        // Fetched before: Bro's data was erased from iCloud (on another
        // device, or in iCloud's settings). Else no zone yet (the first
        // device): nothing to fetch.
        if stored.replica.joined, stored.zoneToken != nil { erased() }
        return nil
      }
      for (_, result) in changes.modificationResultsByID {
        if case .success(let modification) = result,
          let record = Self.syncRecord(modification.record)
        {
          saved.append(record)
        }
      }
      deleted += changes.deletions.map(\.recordID.recordName)
      token = changes.changeToken
      if !changes.moreComing { break }
    }
    if fromStart, stored.replica.joined {
      deleted = SyncReplica.deleted(whileAway: onServer, saved: saved)
    }
    Self.log("lu dans la zone : \(saved.count) fiches, \(deleted.count) suppressions")
    if stored.replica.joined {
      if !saved.isEmpty || !deleted.isEmpty { receive(saved: saved, deleted: deleted) }
    } else {
      for record in saved { fetchedBeforeJoin[record.name] = record }
      for name in deleted { fetchedBeforeJoin.removeValue(forKey: name) }
    }
    return token.flatMap {
      try? NSKeyedArchiver.archivedData(withRootObject: $0, requiringSecureCoding: true)
    }
  }

  /// Deletes Bro's data from iCloud (the zone and its records). Done, the
  /// sync stops here (`.erased`), and on the other devices when they see
  /// it; failed, it goes on (`.failed`: nothing was deleted).
  public func deleteCloudData() async {
    guard let engine else { return }
    status = .syncing
    // Nothing left to send: a save on its way would bring the zone back.
    engine.state.remove(pendingRecordZoneChanges: engine.state.pendingRecordZoneChanges)
    engine.state.remove(pendingDatabaseChanges: engine.state.pendingDatabaseChanges)
    await engine.cancelOperations()
    do {
      try await container.privateCloudDatabase.deleteRecordZone(withID: Self.zoneID)
    } catch let error as CKError where error.code == .zoneNotFound {
      // Nothing there.
    } catch {
      Self.log("effacement refusé : \(error)")
      queuePending()
      report(error)
      return
    }
    erased()
  }

  /// Bro's data is no longer in iCloud: the sync stops here, and forgets.
  private func erased() {
    Self.log("données de Bro effacées d'iCloud : synchro arrêtée")
    stop()
    status = .erased
    onErased?()
  }

  // MARK: - Local changes

  /// The app's state changed: what differs goes up.
  public func localChanged(tabs: DeviceTabs? = nil) {
    guard engine != nil, stored.replica.joined, let state = readState() else { return }
    stored.replica.record(state, tabs: tabs)
    queuePending()
    scheduleStore()
  }

  /// Sends a tab to another device (`to`: its id, from `otherDevices`).
  public func sendTab(url: String, title: String, to device: String) {
    guard engine != nil, stored.replica.joined else { return }
    stored.replica.sendTab(url: url, title: title, to: device, from: deviceName)
    queuePending()
    scheduleStore()
    Task { try? await engine?.sendChanges() }
  }

  /// Forgets device `id`'s open tabs everywhere.
  public func forgetDevice(_ id: String) {
    guard engine != nil, stored.replica.joined else { return }
    stored.replica.forgetDevice(id)
    otherDevices = stored.replica.otherDevices
    queuePending()
    scheduleStore()
  }

  /// The tabs sent here since the last time, to the app.
  private func deliverReceivedTabs() {
    let tabs = stored.replica.takeReceivedTabs()
    guard !tabs.isEmpty else { return }
    Self.log("onglets reçus : \(tabs.count)")
    onTabsReceived?(tabs)
    queuePending()
    scheduleStore()
  }

  /// "Effacer l'historique": gone from iCloud too, so from the other
  /// devices.
  public func clearHistory() {
    guard engine != nil, stored.replica.joined else { return }
    stored.replica.clearHistory()
    queuePending()
    scheduleStore()
  }

  /// Deletes these pages from the history everywhere.
  public func deleteVisits(_ urls: Set<String>) {
    guard engine != nil, stored.replica.joined else { return }
    stored.replica.deleteVisits(urls)
    queuePending()
    scheduleStore()
  }

  private func queuePending() {
    guard let engine else { return }
    let waiting = engine.state.pendingRecordZoneChanges
    var changes: [CKSyncEngine.PendingRecordZoneChange] = []
    for name in stored.replica.pendingSaves {
      let change = CKSyncEngine.PendingRecordZoneChange.saveRecord(Self.recordID(name))
      if !waiting.contains(change) { changes.append(change) }
    }
    for name in stored.replica.pendingDeletes {
      let change = CKSyncEngine.PendingRecordZoneChange.deleteRecord(Self.recordID(name))
      if !waiting.contains(change) { changes.append(change) }
    }
    if !changes.isEmpty { engine.state.add(pendingRecordZoneChanges: changes) }
  }

  // MARK: - First sync

  private func join() {
    guard let local = readState() else { return }
    let result = stored.replica.join(remote: Array(fetchedBeforeJoin.values),
                                     local: local)
    fetchedBeforeJoin = [:]
    adopt(result.snapshot, result.ids)
    otherDevices = stored.replica.otherDevices
    deliverReceivedTabs()
    queuePending()
    scheduleStore()
  }

  // MARK: - CKSyncEngineDelegate

  public func handleEvent(_ event: CKSyncEngine.Event, syncEngine: CKSyncEngine) async {
    if ProcessInfo.processInfo.environment["BRO_SYNC_DEBUG"] != nil {
      Self.log("événement : " + String(String(describing: event).prefix(300)))
    }
    guard syncEngine === engine else { return }
    switch event {
    case .stateUpdate(let update):
      stored.engine = update.stateSerialization
      scheduleStore()

    case .accountChange(let change):
      switch change.changeType {
      case .signIn:
        break
      case .signOut:
        // Signed out: what this device has stays; signed in again, it
        // joins as at the first sync (nothing doubles).
        forget()
        status = .noAccount
      case .switchAccounts:
        // Another account: its own first sync, from what this device has.
        forget()
        start()
      @unknown default:
        break
      }

    case .fetchedDatabaseChanges(let changes):
      if let deletion = changes.deletions.first(where: { $0.zoneID == Self.zoneID }) {
        // A deletion from before this device knew the zone (sync turned on
        // again after an erase: a new engine may hear of the old one): the
        // zone is made again, nothing stops.
        guard stored.zoneToken != nil else {
          syncEngine.state.add(pendingDatabaseChanges: [.saveZone(CKRecordZone(zoneID: Self.zoneID))])
          return
        }
        guard deletion.reason == .encryptedDataReset else {
          // Erased by the user (on another device, or in iCloud's settings).
          erased()
          return
        }
        // The encrypted data was reset (the user's keys changed): this
        // device joins again, from what it has.
        let device = stored.replica.device
        stored.replica = SyncReplica(device: device)
        stored.zoneToken = nil
        fetchedBeforeJoin = [:]
        syncEngine.state.add(pendingDatabaseChanges: [.saveZone(CKRecordZone(zoneID: Self.zoneID))])
      }

    case .fetchedRecordZoneChanges(let changes):
      Self.log("reçu d'iCloud : \(changes.modifications.count) fiches, \(changes.deletions.count) suppressions")
      let saved = changes.modifications.compactMap { Self.syncRecord($0.record) }
      let deleted = changes.deletions.map(\.recordID.recordName)
      if stored.replica.joined {
        receive(saved: saved, deleted: deleted)
      } else {
        for record in saved { fetchedBeforeJoin[record.name] = record }
        for name in deleted { fetchedBeforeJoin.removeValue(forKey: name) }
      }

    case .sentRecordZoneChanges(let sent):
      Self.log("envoyé : \(sent.savedRecords.count) fiches, \(sent.deletedRecordIDs.count) suppressions, "
        + "\(sent.failedRecordSaves.count) refus \(sent.failedRecordSaves.map { "\($0.error.code.rawValue)" })")
      stored.replica.didSave(sent.savedRecords.compactMap(Self.syncRecord))
      stored.replica.didDelete(sent.deletedRecordIDs.map(\.recordName))
      var retry: [CKSyncEngine.PendingRecordZoneChange] = []
      var serverVersions: [SyncRecord] = []
      for failure in sent.failedRecordSaves {
        let id = failure.record.recordID
        switch failure.error.code {
        case .serverRecordChanged:
          // Another device wrote first: merge its version, send ours again.
          if let server = failure.error.serverRecord.flatMap(Self.syncRecord) {
            serverVersions.append(server)
          }
        case .zoneNotFound, .userDeletedZone:
          // Fetched before: erased from iCloud (saving the zone again would
          // bring back what the user erased). Else not made yet: made now.
          if stored.zoneToken != nil {
            erased()
            return
          }
          syncEngine.state.add(pendingDatabaseChanges: [.saveZone(CKRecordZone(zoneID: Self.zoneID))])
          retry.append(.saveRecord(id))
        case .unknownItem:
          // Deleted on the server meanwhile: the deletion wins (it arrives
          // with the next fetch).
          break
        case .quotaExceeded:
          status = .full
          retry.append(.saveRecord(id))
        case .networkFailure, .networkUnavailable, .serviceUnavailable,
          .requestRateLimited, .zoneBusy:
          retry.append(.saveRecord(id))
        default:
          report(failure.error)
        }
      }
      // Room again in iCloud.
      if status == .full, !sent.savedRecords.isEmpty,
        !sent.failedRecordSaves.contains(where: { $0.error.code == .quotaExceeded })
      {
        status = .upToDate(.now)
      }
      if !serverVersions.isEmpty { receive(saved: serverVersions, deleted: []) }
      if !retry.isEmpty { syncEngine.state.add(pendingRecordZoneChanges: retry) }
      queuePending()
      scheduleStore()

    case .willFetchChanges, .willSendChanges:
      if status != .full { status = .syncing }

    case .didFetchChanges:
      if !stored.replica.joined { join() }
      if status == .syncing { status = .upToDate(.now) }

    case .didSendChanges:
      if status == .syncing { status = .upToDate(.now) }

    default:
      break
    }
  }

  public func nextRecordZoneChangeBatch(_ context: CKSyncEngine.SendChangesContext,
                                        syncEngine: CKSyncEngine) async
    -> CKSyncEngine.RecordZoneChangeBatch?
  {
    // One batch at a time (CloudKit takes 400 records a request): a big
    // account's first sync doesn't build its thousands of records for each.
    let changes = Array(syncEngine.state.pendingRecordZoneChanges.lazy.filter {
      context.options.scope.contains($0)
    }.prefix(Self.batchSize))
    guard !changes.isEmpty else { return nil }
    // Built here, on the main actor: the provider below only looks them up.
    var records: [CKRecord.ID: CKRecord] = [:]
    var unknown: [CKSyncEngine.PendingRecordZoneChange] = []
    for change in changes {
      guard case .saveRecord(let id) = change else { continue }
      if let record = stored.replica.records[id.recordName] {
        records[id] = Self.ckRecord(record)
      } else {
        unknown.append(change)
      }
    }
    // Saved then deleted before leaving: nothing to save.
    if !unknown.isEmpty { syncEngine.state.remove(pendingRecordZoneChanges: unknown) }
    let ready = records
    return await CKSyncEngine.RecordZoneChangeBatch(
      pendingChanges: changes.filter { !unknown.contains($0) }) { id in ready[id] }
  }

  // MARK: - Receiving

  private func receive(saved: [SyncRecord], deleted: [String]) {
    held.saved += saved
    held.deleted += deleted
    // Unreadable now: kept for the next time.
    guard let state = readState() else { return }
    let (saved, deleted) = held
    held = ([], [])
    // This device's last changes first, so that merging keeps them.
    stored.replica.record(state)
    stored.replica.receive(saved: saved, deleted: deleted)
    adopt(stored.replica.snapshot(local: state), [:])
    otherDevices = stored.replica.otherDevices
    deliverReceivedTabs()
    queuePending()
    scheduleStore()
  }

  private func readState() -> SyncSnapshot? {
    let state = currentState()
    if state == nil { Self.log("état de l'app illisible : rien n'est fait") }
    return state
  }

  private func report(_ error: Error) {
    // Some records refused: each is handled with the sent changes' event.
    if let error = error as? CKError, error.code == .partialFailure { return }
    Self.log("erreur : \(error)")
    if let error = error as? CKError, error.code == .notAuthenticated {
      status = .noAccount
    } else if let error = error as? CKError, error.code == .quotaExceeded {
      status = .full
    } else {
      status = .failed(error.localizedDescription)
    }
  }

  // MARK: - Records

  static func recordID(_ name: String) -> CKRecord.ID {
    CKRecord.ID(recordName: name, zoneID: zoneID)
  }

  static func ckRecord(_ record: SyncRecord) -> CKRecord {
    var ck: CKRecord?
    if let tag = record.tag, let data = Data(base64Encoded: tag),
      let coder = try? NSKeyedUnarchiver(forReadingFrom: data)
    {
      coder.requiresSecureCoding = true
      ck = CKRecord(coder: coder)
      coder.finishDecoding()
    }
    let result = ck ?? CKRecord(recordType: recordType(record.type), recordID: recordID(record.name))
    let encoder = JSONEncoder()
    result.encryptedValues["fields"] = (try? encoder.encode(record.fields))
      .flatMap { String(data: $0, encoding: .utf8) }
    result.encryptedValues["stamps"] = (try? encoder.encode(record.stamps))
      .flatMap { String(data: $0, encoding: .utf8) }
    return result
  }

  static func syncRecord(_ ck: CKRecord) -> SyncRecord? {
    guard let type = RecordType.allCases.first(where: { recordType($0) == ck.recordType }),
      let fieldsJSON = ck.encryptedValues["fields"] as? String,
      let fields = try? JSONDecoder().decode([String: SyncValue].self, from: Data(fieldsJSON.utf8))
    else { return nil }
    let stamps = (ck.encryptedValues["stamps"] as? String).flatMap {
      try? JSONDecoder().decode([String: Stamp].self, from: Data($0.utf8))
    } ?? [:]
    let archiver = NSKeyedArchiver(requiringSecureCoding: true)
    ck.encodeSystemFields(with: archiver)
    archiver.finishEncoding()
    let name = ck.recordID.recordName
    let prefix = type.rawValue + "."
    guard name.hasPrefix(prefix) else { return nil }
    return SyncRecord(type: type, key: String(name.dropFirst(prefix.count)), fields: fields,
                      stamps: stamps, tag: archiver.encodedData.base64EncodedString())
  }

  /// "Space", "Pinned"…
  static func recordType(_ type: RecordType) -> String {
    type.rawValue.prefix(1).uppercased() + type.rawValue.dropFirst()
  }

  /// What the sync does, for checking it: printed with `-bro-sync-log` (or
  /// BRO_SYNC_DEBUG set).
  public static func log(_ message: @autoclosure () -> String) {
    let process = ProcessInfo.processInfo
    guard process.arguments.contains("-bro-sync-log") || process.environment["BRO_SYNC_DEBUG"] != nil
    else { return }
    // Standard error: not buffered (a Mac app's standard output is, when it
    // goes to a file).
    FileHandle.standardError.write(Data(("[sync] " + message() + "\n").utf8))
  }

  // MARK: - Storing

  private func scheduleStore() {
    saveTask?.cancel()
    saveTask = Task {
      try? await Task.sleep(for: .seconds(1))
      if !Task.isCancelled { storeNow() }
    }
  }

  /// Writes the sync's state now (the app is going to the background).
  public func storeNow() {
    guard engine != nil || stored.replica.joined else { return }
    if let data = try? JSONEncoder().encode(stored) {
      try? FileManager.default.createDirectory(at: storeURL.deletingLastPathComponent(),
                                               withIntermediateDirectories: true)
      try? data.write(to: storeURL, options: .atomic)
    }
  }
}
