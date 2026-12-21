#ifndef BRO_BROWSER_SHORTCUTS_SHORTCUT_SERVICE_H_
#define BRO_BROWSER_SHORTCUTS_SHORTCUT_SERVICE_H_

#include <string>
#include <vector>

#include "base/callback_list.h"
#include "base/functional/callback.h"
#include "base/no_destructor.h"
#include "bro/browser/shortcuts/shortcut.h"
#include "bro/browser/shortcuts/shortcut_map.h"

class PrefService;

namespace bro::shortcuts {

// The keyboard in use (its layout may change at any time).
const KeyboardLayout& CurrentKeyboardLayout();

// The shortcuts in use, in the whole app (macOS's menus are the app's, not a
// window's): the ones of the profile whose window opened last.
class ShortcutService {
 public:
  static ShortcutService& Get();
  ShortcutService(const ShortcutService&) = delete;
  ShortcutService& operator=(const ShortcutService&) = delete;

  // Reads the profile's, as its window opens.
  void Load(PrefService* prefs);

  const ShortcutMap& map() const { return map_; }

  // Changes them, writes them in `prefs` and tells everyone.
  void Change(PrefService* prefs, ShortcutMap map);

  // Runs after a change, the menus updated.
  base::CallbackListSubscription RegisterOnChanged(base::RepeatingClosure run);

  // While Réglages de Bro waits for keys: no shortcut runs. Tells everyone
  // too (Little Bro's, from any app, rests).
  void SetRecording(bool recording);
  bool recording() const { return recording_; }

 private:
  friend class base::NoDestructor<ShortcutService>;
  ShortcutService();
  ~ShortcutService();

  ShortcutMap map_;
  bool recording_ = false;
  base::RepeatingClosureList on_changed_;
};

// The shortcut of `command` as the interface shows it ("⌃⇧F"); empty when
// it has none.
std::u16string ShortcutLabel(int command);
// Its keys one by one ("⌃", "⇧", "F").
std::vector<std::u16string> ShortcutKeyCaps(int command);
// `text`, with the shortcut in parentheses if there is one: "Mode lecture
// (⌃⌘R)", a tooltip's.
std::u16string WithShortcut(const std::u16string& text, int command);

}  // namespace bro::shortcuts

#endif  // BRO_BROWSER_SHORTCUTS_SHORTCUT_SERVICE_H_
