import Foundation

/// What syncs (docs/SYNC.md §3): one record per Space, pinned entry,
/// favorite, shared setting, ad blocker exception, visited page, and one per
/// device for its open tabs. A record is a name, a type and fields; each
/// field remembers when and where it last changed, so that two devices
/// editing different fields of the same record both keep their change.
public enum RecordType: String, Codable, CaseIterable, Sendable {
  case space
  case pinned
  case favorite
  case setting
  case adblock
  case visit
  case tabs
  /// A tab sent to another device ("Continuer sur le Mac"): it opens
  /// there, then the record is deleted.
  case sent
}

/// A field's value: what CloudKit can hold, and JSON too.
public enum SyncValue: Codable, Hashable, Sendable {
  case string(String)
  case int(Int)
  case bool(Bool)
  case date(Date)
  case null

  public var string: String? { if case .string(let s) = self { s } else { nil } }
  public var int: Int? { if case .int(let i) = self { i } else { nil } }
  public var bool: Bool? { if case .bool(let b) = self { b } else { nil } }
  public var date: Date? { if case .date(let d) = self { d } else { nil } }
}

/// When a field changed, and on which device: the later wins; on the same
/// date (rare), the device id decides, the same way everywhere.
public struct Stamp: Codable, Hashable, Comparable, Sendable {
  public var date: Date
  public var device: String

  public init(date: Date, device: String) {
    self.date = date
    self.device = device
  }

  public static func < (a: Stamp, b: Stamp) -> Bool {
    a.date != b.date ? a.date < b.date : a.device < b.device
  }
}

public struct SyncRecord: Codable, Hashable, Sendable {
  public var type: RecordType
  /// "type.key": the element's id (a Space's, a pinned entry's…), a
  /// setting's key, a host, an address's digest, a device's id.
  public var name: String
  public var fields: [String: SyncValue]
  public var stamps: [String: Stamp]
  /// The server's version this record is based on (CloudKit's change tag,
  /// with its system fields); nil until the server has it.
  public var tag: String?

  public init(type: RecordType, key: String, fields: [String: SyncValue] = [:],
              stamps: [String: Stamp] = [:], tag: String? = nil) {
    self.type = type
    self.name = Self.name(type, key)
    self.fields = fields
    self.stamps = stamps
    self.tag = tag
  }

  public static func name(_ type: RecordType, _ key: String) -> String {
    "\(type.rawValue).\(key)"
  }

  /// The element's id (or key), without the type.
  public var key: String { String(name.dropFirst(type.rawValue.count + 1)) }

  public subscript(field: String) -> SyncValue? { fields[field] }

  /// This record with `other`'s fields where they changed later; the fields
  /// only one of them has, kept. True in `localWins` when a field of `self`
  /// beat `other`'s (`self` must then go to the server again).
  public func merged(with other: SyncRecord) -> (record: SyncRecord, localWins: Bool) {
    var result = self
    var localWins = false
    for key in Set(fields.keys).union(other.fields.keys) {
      let mine = stamps[key], theirs = other.stamps[key]
      switch (mine, theirs) {
      case (_, nil):
        if fields[key] != nil, other.fields[key] != fields[key] { localWins = true }
      case (nil, .some(let t)):
        result.fields[key] = other.fields[key]
        result.stamps[key] = t
      case (.some(let m), .some(let t)):
        if t > m {
          result.fields[key] = other.fields[key]
          result.stamps[key] = t
        } else if m > t, other.fields[key] != fields[key] {
          localWins = true
        }
      }
    }
    result.tag = other.tag ?? tag
    return (result, localWins)
  }
}
