#ifndef BRO_BROWSER_UI_SHORTCUTS_SETTINGS_H_
#define BRO_BROWSER_UI_SHORTCUTS_SETTINGS_H_

#include <memory>

#include "base/functional/callback.h"
#include "bro/browser/shortcuts/shortcut.h"
#include "third_party/skia/include/core/SkColor.h"

class PrefService;

namespace views {
class View;
class Widget;
}  // namespace views

namespace bro {

// The colors of Réglages de Bro (its Palette, and the shown Space's accent).
struct ShortcutsLook {
  SkColor text;
  SkColor secondary;
  SkColor tertiary;
  SkColor card;
  SkColor card_ring;
  SkColor hair;
  SkColor hover;
  SkColor control;
  SkColor control_ring;
  SkColor control_shadow;
  SkColor field;
  SkColor field_ring;
  SkColor accent;
};

// Réglages de Bro › Raccourcis: every command with its shortcut, by groups, a
// search over them. A click on a shortcut, the new keys, and it is saved;
// keys already taken ask first.
struct ShortcutsPane {
  // What goes under the page's title, `width` wide.
  std::unique_ptr<views::View> view;
  // The colors changed (`look` gives the new ones).
  base::RepeatingClosure refresh_look;
};
// `prefs`: the profile's, null once it is gone.
ShortcutsPane MakeShortcutsPane(
    base::RepeatingCallback<PrefService*()> prefs,
    base::RepeatingCallback<ShortcutsLook()> look,
    int width);

// The keys pressed in `widget`'s window go to `pressed` instead of the app
// (its menus included), as long as it lives. macOS:
// shortcuts_settings_mac.mm.
class KeyRecorder {
 public:
  virtual ~KeyRecorder() = default;
  static std::unique_ptr<KeyRecorder> Start(
      views::Widget* widget,
      base::RepeatingCallback<void(const shortcuts::KeyPress&)> pressed);
};

}  // namespace bro

#endif  // BRO_BROWSER_UI_SHORTCUTS_SETTINGS_H_
