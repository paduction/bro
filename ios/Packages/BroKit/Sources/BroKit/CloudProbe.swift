import CloudKit
import Foundation

/// Sync's first step (docs/SYNC.md, S0): is iCloud there, can Bro write to
/// its container and read what the other device wrote? Run by the iPhone app
/// (`-bro-sync-probe`) and by the Mac's probe (ios/Tools/SyncProbe); prints
/// what it finds.
public enum CloudProbe {
  public static let containerID = "iCloud.app.bro.Bro"
  public static let zone = CKRecordZone.ID(zoneName: "Bro")

  /// Writes this device's probe record, then lists every probe record.
  public static func run(device: String) async {
    let container = CKContainer(identifier: containerID)
    let database = container.privateCloudDatabase
    do {
      let status = try await container.accountStatus()
      print("[sync-probe] compte iCloud : \(describe(status))")
      guard status == .available else { return }
      let user = try await container.userRecordID()
      print("[sync-probe] utilisateur : \(user.recordName)")
      _ = try await database.modifyRecordZones(saving: [CKRecordZone(zoneID: zone)],
                                               deleting: [])
      print("[sync-probe] zone Bro : prête")
      let record = CKRecord(recordType: "Probe",
                            recordID: CKRecord.ID(recordName: "probe-\(device)",
                                                  zoneID: zone))
      record.encryptedValues["text"] = "Bonjour de \(device)"
      record["written"] = Date.now
      _ = try await database.modifyRecords(saving: [record], deleting: [],
                                           savePolicy: .allKeys)
      print("[sync-probe] écrit : probe-\(device)")
      let changes = try await database.recordZoneChanges(inZoneWith: zone, since: nil)
      for (id, result) in changes.modificationResultsByID {
        if case .success(let modification) = result {
          let text = modification.record.encryptedValues["text"] as? String ?? "?"
          let date = modification.record["written"] as? Date
          print("[sync-probe] lu : \(id.recordName) — \(text) — \(date.map { "\($0)" } ?? "?")")
        }
      }
      print("[sync-probe] fini")
    } catch {
      print("[sync-probe] erreur : \(error)")
    }
  }

  /// Does the database's change log report a zone changed after a write?
  public static func databaseChangesTest() async {
    let database = CKContainer(identifier: containerID).privateCloudDatabase
    do {
      let before = try await database.databaseChanges(since: nil)
      print("[sync-probe] zones : \(before.modifications.map(\.zoneID.zoneName))")
      let record = CKRecord(recordType: "Probe",
                            recordID: CKRecord.ID(recordName: "probe-db", zoneID: zone))
      record["written"] = Date.now
      _ = try await database.modifyRecords(saving: [record], deleting: [], savePolicy: .allKeys)
      for wait in [0, 2, 5, 10] {
        try await Task.sleep(for: .seconds(wait))
        let after = try await database.databaseChanges(since: before.changeToken)
        print("[sync-probe] après \(wait) s : \(after.modifications.map(\.zoneID.zoneName))")
      }
      _ = try await database.modifyRecords(saving: [], deleting: [record.recordID])
    } catch {
      print("[sync-probe] erreur : \(error)")
    }
  }

  /// `save`: notes the database's change position in `file`; `check`: lists
  /// the zones changed since (a write from another device must show).
  public static func databaseToken(_ action: String, file: URL) async {
    let database = CKContainer(identifier: containerID).privateCloudDatabase
    do {
      if action == "save" {
        let changes = try await database.databaseChanges(since: nil)
        let data = try NSKeyedArchiver.archivedData(withRootObject: changes.changeToken,
                                                    requiringSecureCoding: true)
        try data.write(to: file)
        print("[sync-probe] position notée")
      } else {
        let data = try Data(contentsOf: file)
        let token = try NSKeyedUnarchiver.unarchivedObject(ofClass: CKServerChangeToken.self, from: data)
        let changes = try await database.databaseChanges(since: token)
        print("[sync-probe] zones changées depuis : \(changes.modifications.map(\.zoneID.zoneName))")
      }
    } catch {
      print("[sync-probe] erreur : \(error)")
    }
  }

  /// Lists the records of the Bro zone, straight from the server.
  public static func dump() async {
    let database = CKContainer(identifier: containerID).privateCloudDatabase
    do {
      let changes = try await database.recordZoneChanges(inZoneWith: zone, since: nil)
      let names = changes.modificationResultsByID.keys.map(\.recordName).sorted()
      print("[sync-probe] \(names.count) fiches : \(names.joined(separator: " "))")
    } catch {
      print("[sync-probe] erreur : \(error)")
    }
  }

  /// Deletes the Bro zone and everything in it (the probes' records).
  public static func clean() async {
    let database = CKContainer(identifier: containerID).privateCloudDatabase
    do {
      _ = try await database.modifyRecordZones(saving: [], deleting: [zone])
      print("[sync-probe] zone Bro supprimée")
    } catch {
      print("[sync-probe] erreur : \(error)")
    }
  }

  private static func describe(_ status: CKAccountStatus) -> String {
    switch status {
    case .available: "disponible"
    case .noAccount: "aucun compte"
    case .restricted: "restreint"
    case .temporarilyUnavailable: "momentanément indisponible"
    case .couldNotDetermine: "indéterminé"
    @unknown default: "inconnu"
    }
  }
}
