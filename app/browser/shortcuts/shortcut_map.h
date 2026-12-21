#ifndef BRO_BROWSER_SHORTCUTS_SHORTCUT_MAP_H_
#define BRO_BROWSER_SHORTCUTS_SHORTCUT_MAP_H_

#include <map>
#include <optional>
#include <vector>

#include "base/containers/span.h"
#include "base/values.h"
#include "bro/browser/shortcuts/shortcut.h"

// Which shortcuts each command has now: its own, or the user's. A shortcut
// always belongs to one command only.
namespace bro::shortcuts {

class ShortcutMap {
 public:
  ShortcutMap();
  ShortcutMap(const ShortcutMap&);
  ShortcutMap& operator=(const ShortcutMap&);
  ~ShortcutMap();

  // The command's shortcuts, the one to show first (empty: none, or not a
  // command of the catalog).
  const std::vector<Shortcut>& For(int command) const;
  bool IsChanged(int command) const;
  bool HasChanges() const { return !changed_.empty(); }

  struct Found {
    int command = 0;
    Shortcut shortcut;
  };
  // The command the best of `candidates` belongs to, other than `except`.
  std::optional<Found> Find(base::span<const Shortcut> candidates,
                            int except = 0) const;
  // The command, other than `command`, that has one of its own shortcuts
  // now: asked before giving them back.
  std::optional<int> ResetConflict(int command) const;

  // `shortcut` becomes the command's only one; the command that had it loses
  // it (and keeps its others). `candidates`: what the same keys also stand
  // for, taken from the others too.
  void Set(int command,
           const Shortcut& shortcut,
           base::span<const Shortcut> candidates = {});
  // The command has none any more.
  void Remove(int command);
  // The command's own again, taken back from whoever has them.
  void Reset(int command);
  void ResetAll() { changed_.clear(); }

  // What differs from the catalog: {"version": 1, "commands": {"split":
  // ["ctrl+cmd+d"], "sidebar": []}}; empty without changes.
  base::DictValue ToValue() const;
  // Damaged entries, unknown commands and keys that aren't allowed are left
  // out; another version, or no version, gives the catalog's own.
  static ShortcutMap FromValue(const base::DictValue& value);

  friend bool operator==(const ShortcutMap&, const ShortcutMap&) = default;

 private:
  void Change(int command, std::vector<Shortcut> shortcuts);
  // Takes `shortcuts` from every command but `command`.
  void TakeFromOthers(int command, base::span<const Shortcut> shortcuts);

  // By command id: only the ones that aren't the catalog's.
  std::map<int, std::vector<Shortcut>> changed_;
};

// What a key press does in a browser window.
struct KeyDecision {
  enum class Kind {
    kChromium,  // Nothing of Bro's: Chromium and its menus go on.
    kRun,       // Runs `command`.
    kNothing,   // No command, not even `command`'s menu item.
  };
  Kind kind = Kind::kChromium;
  int command = 0;
};
// `menu_command`: the one the macOS menus have for these keys (0 or less:
// none). `typing`: the cursor is in a text field, the page's or Bro's.
KeyDecision DecideKey(const ShortcutMap& map,
                      base::span<const Shortcut> candidates,
                      int menu_command,
                      bool typing);

}  // namespace bro::shortcuts

#endif  // BRO_BROWSER_SHORTCUTS_SHORTCUT_MAP_H_
