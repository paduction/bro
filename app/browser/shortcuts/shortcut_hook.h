#ifndef BRO_BROWSER_SHORTCUTS_SHORTCUT_HOOK_H_
#define BRO_BROWSER_SHORTCUTS_SHORTCUT_HOOK_H_

#include <optional>

namespace ui {
class Accelerator;
}

#if defined(__OBJC__)
@class NSEvent;
@class NSMenu;
@class NSMenuItem;
@class NSWindow;
#endif

// Where the user's shortcuts meet Chromium's and macOS's (macOS only).
// Dependency-light: Chromium's global_keyboard_shortcuts_mac.mm and
// main_menu_builder.mm call it.
namespace bro::shortcuts {

// After a change: macOS's menus show and run the new shortcuts.
void UpdateMenus();

// The shortcut of `command_id` where Chromium shows one: std::nullopt when
// the user hasn't changed it (Chromium's own answer), false when it has none
// any more.
std::optional<bool> ChangedAccelerator(int command_id,
                                       ui::Accelerator* accelerator);

// Whether Bro answers for the command's shortcuts: Chromium's hidden table
// leaves it alone.
bool IsInCatalog(int command_id);

// ⌘← and ⌘→, once the page left them: not any more if the user gave their
// command another shortcut.
bool AllowsDelayed(int command_id);

#if defined(__OBJC__)

// The command a key press runs, `menu_command` being the menus' (-1: none).
// std::nullopt: nothing of Bro's. -1: none, whatever Chromium has.
std::optional<int> CommandForEvent(NSEvent* event, int menu_command);

// The app's main menu, just built.
void SetMainMenu(NSMenu* menu);

// Gives `item`, of a menu Bro fills itself, its command's shortcut, now and
// after each change.
void TrackMenuItem(NSMenuItem* item, int command_id);

#endif  // defined(__OBJC__)

}  // namespace bro::shortcuts

#endif  // BRO_BROWSER_SHORTCUTS_SHORTCUT_HOOK_H_
