#ifndef BRO_BROWSER_UI_SPACES_MENU_H_
#define BRO_BROWSER_UI_SPACES_MENU_H_

#include <string>

#if defined(__OBJC__)
@class NSMenu;
#else
class NSMenu;
#endif

namespace bro {

// The menu bar's "Spaces" menu, for the window used last: "Épingler
// l'onglet" (⌘D) and "Ajouter aux favoris"; the favorites; then each Space,
// a submenu: "Afficher ce Space" and its pinned sites, its folders as
// submenus. Rebuilt each time it opens (spaces_menu_hook.h).
void FillSpacesMenu(NSMenu* menu);

// Makes FillSpacesMenu the menu's filler (SetSpacesMenuFiller). Bound here,
// in Objective-C++: ARC passes an NSMenu* to a callback by reference, plain
// C++ by value, so a callback bound in a .cc and run from a .mm gets the
// wrong pointer.
void InstallSpacesMenu();

// Development aid (--bro-spaces-menu-test[=TITLE]): fills a menu as the
// menu bar does (MaybeFillSpacesMenu) and logs it, item by item; with
// TITLE, runs that item, then logs it again.
void TestSpacesMenu(const std::string& title);

}  // namespace bro

#endif  // BRO_BROWSER_UI_SPACES_MENU_H_
