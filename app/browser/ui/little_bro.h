#ifndef BRO_BROWSER_UI_LITTLE_BRO_H_
#define BRO_BROWSER_UI_LITTLE_BRO_H_

#include <optional>
#include <string>
#include <vector>

#include "base/functional/callback_forward.h"
#include "bro/browser/shortcuts/shortcut.h"
#include "bro/browser/ui/external_links_hook.h"

class GURL;
class PrefService;

namespace views {
class NativeWidget;
class Widget;
}

namespace bro {

class SpacesController;

// Links opened from other apps (external_links_hook.h): a link a rule sends
// to a Space (spaces/link_rules.h) opens there; the others in Little Bro
// (like Little Arc), unless it is turned off in Réglages de Bro, then in the
// shown Space. Installed by the first Bro window.
bool RouteExternalLinks(const std::vector<GURL>& urls,
                        const ExternalLinkSource& source);

// Little Bro: a small window of its own over the other apps, to read a link
// without filling the sidebar. Its header shows the page, the Space it
// would go to (a menu to change it, or to always send this site or this
// app's links there). Beside it (side_actions.h): close it (⌘W), make it a
// tab of that Space (⌘↵), or open it next to the page Bro shows (⌥⌘S).
// Several can be open.
void OpenInLittleBro(SpacesController* controller,
                     const GURL& url,
                     const ExternalLinkSource& source);

// ⌥⌘N (Little Arc's): an empty Little Bro, its address field focused, in
// `controller`'s window's shown Space (null: the last used window).
void OpenNewLittleBro(SpacesController* controller);

// ⌥⌘N (or the user's own shortcut) from any app while Little Bro is on
// (Réglages de Bro); called by every window, and when the setting changes.
void ApplyLittleBroHotKey(PrefService* prefs);

// macOS (little_bro_mac.mm): the system-wide hotkey, `run` when pressed;
// std::nullopt: none.
void SetLittleBroHotKey(const std::optional<shortcuts::Shortcut>& shortcut,
                        base::RepeatingClosure run);

// The open Little Bro windows (tests).
std::vector<views::Widget*> LittleBroWidgets();

// macOS (little_bro_mac.mm): its window, whose enlarging (a double click on
// its header, Window › Zoom) is animated without stopping the app, or its page
// would keep its former width until the end. `gliding` runs when such an
// animation starts (true) and ends (false).
views::NativeWidget* CreateLittleBroNativeWidget(
    views::Widget* widget,
    base::RepeatingCallback<void(bool)> gliding);

// macOS (little_bro_mac.mm): the window resizable from its edges, the app
// brought forward.
void PrepareLittleBroWindow(views::Widget* widget);

// macOS: the window listed under `title` (its page's) in the Dock icon's menu
// and the Window menu. A window without a title bar is left out of them;
// Little Bro has none.
void ListLittleBroWindow(views::Widget* widget, const std::u16string& title);

}  // namespace bro

#endif  // BRO_BROWSER_UI_LITTLE_BRO_H_
