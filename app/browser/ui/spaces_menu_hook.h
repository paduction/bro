#ifndef BRO_BROWSER_UI_SPACES_MENU_HOOK_H_
#define BRO_BROWSER_UI_SPACES_MENU_HOOK_H_

#include "base/functional/callback.h"

#if defined(__OBJC__)
@class NSMenu;
#else
class NSMenu;
#endif

// The menu bar's "Spaces" menu (Chromium's Bookmarks menu, whose bookmarks
// Bro does not use): Bro fills it each time it opens (spaces_menu.h).
// Dependency-light: Chromium's bookmark menu bridge calls it.
namespace bro {

using SpacesMenuFiller = base::RepeatingCallback<void(NSMenu* menu)>;

// Set once, by the first Bro window.
void SetSpacesMenuFiller(SpacesMenuFiller filler);

// Fills `menu`; false without a filler (Chromium's bookmarks then).
bool MaybeFillSpacesMenu(NSMenu* menu);

}  // namespace bro

#endif  // BRO_BROWSER_UI_SPACES_MENU_HOOK_H_
