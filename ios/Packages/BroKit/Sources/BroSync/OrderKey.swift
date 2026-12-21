/// Where an element stands among its siblings (Spaces, a folder's entries,
/// the favorites): a string between its neighbors' ("fractional indexing",
/// as Figma's or Linear's). A move rewrites the moved element's key only,
/// and two moves on two devices don't undo each other.
///
/// Keys are base 62 fractions ("0"–"9", "A"–"Z", "a"–"z", in ASCII order,
/// which is String's order for them), never ending in "0": there is always
/// room before and after.
public enum OrderKey {
  static let digits = Array("0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz")

  static func value(_ c: Character) -> Int {
    digits.firstIndex(of: c) ?? 0
  }

  /// A key after `low` and before `high` (nil: no bound). `low` < `high`.
  public static func between(_ low: String?, _ high: String?) -> String {
    let lo = Array(low ?? ""), hiChars = high.map(Array.init)
    var hi = hiChars
    var result = ""
    var i = 0
    while true {
      let a = i < lo.count ? value(lo[i]) : 0
      let b = hi.map { i < $0.count ? value($0[i]) : 0 } ?? digits.count
      // A higher bound shorter than the lower one at this digit means it was
      // already passed: no bound from here.
      if b - a > 1 {
        result.append(digits[(a + b) / 2])
        return result
      }
      result.append(digits[a])
      if b > a { hi = nil }
      i += 1
    }
  }

  /// Keys for `ids` in this order, keeping as many of `existing`'s as
  /// possible (those already in order: the longest increasing run), new
  /// ones between their neighbors for the rest.
  public static func assign(_ ids: [String], existing: [String: String]) -> [String: String] {
    let keys = ids.map { existing[$0] }
    let kept = longestIncreasing(keys)
    var result: [String: String] = [:]
    var previous: String?
    var i = 0
    while i < ids.count {
      if kept.contains(i), let key = keys[i] {
        result[ids[i]] = key
        previous = key
        i += 1
        continue
      }
      // A run of elements to key, up to the next kept one.
      var end = i
      while end < ids.count, !kept.contains(end) { end += 1 }
      let next = end < ids.count ? keys[end] : nil
      for j in i..<end {
        let key = between(previous, next)
        result[ids[j]] = key
        previous = key
      }
      i = end
    }
    return result
  }

  /// The indices of a longest strictly increasing subsequence of the
  /// non-nil keys.
  static func longestIncreasing(_ keys: [String?]) -> Set<Int> {
    let present = keys.indices.filter { keys[$0] != nil }
    guard !present.isEmpty else { return [] }
    var length = [Int](repeating: 1, count: present.count)
    var before = [Int](repeating: -1, count: present.count)
    for j in present.indices {
      for k in 0..<j where keys[present[k]]! < keys[present[j]]! && length[k] + 1 > length[j] {
        length[j] = length[k] + 1
        before[j] = k
      }
    }
    var best = length.indices.max { length[$0] < length[$1] }!
    var result: Set<Int> = []
    while best >= 0 {
      result.insert(present[best])
      best = before[best]
    }
    return result
  }
}
