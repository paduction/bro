#ifndef BRO_BROWSER_SHORTCUTS_SHORTCUT_COMMANDS_H_
#define BRO_BROWSER_SHORTCUTS_SHORTCUT_COMMANDS_H_

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "bro/browser/shortcuts/shortcut.h"

// Every command whose shortcut can be changed (Réglages de Bro › Raccourcis),
// with the shortcuts it comes with, and the keys that stay macOS's.
namespace bro::shortcuts {

// The page's groups, in order.
enum class Group { kTabs, kSpaces, kPage, kWindow, kBro, kDeveloper };
inline constexpr Group kGroups[] = {Group::kTabs,   Group::kSpaces,
                                    Group::kPage,   Group::kWindow,
                                    Group::kBro,    Group::kDeveloper};
std::u16string GroupTitle(Group group);

struct Command {
  int id = 0;  // chrome/app/chrome_command_ids.h.
  // In the preferences: never change one.
  std::string name;
  Group group = Group::kTabs;
  // French; $1 is `number`.
  std::u16string_view title;
  int number = 0;
  // The first is the one shown in the menus.
  std::vector<Shortcut> defaults;
  // macOS's menus have it: while unchanged, the first default is theirs to
  // run (they adapt it to the keyboard themselves).
  bool in_menu = false;
  // Not on the page unless changed (accessibility, what Bro replaces).
  bool unlisted = false;
  // Its keys type or edit text: nothing while typing, whatever they are.
  bool not_while_typing = false;

  std::u16string Title() const;
};

const std::vector<Command>& Commands();
const Command* FindCommand(int id);
const Command* FindCommandByName(std::string_view name);

// ⌘← and ⌘→ (back, forward) move the cursor while typing: Chromium runs
// them only once the page left them alone (DelayedWebContentsCommand…).
bool IsDelayedShortcut(const Shortcut& shortcut);

enum class Problem {
  kNone,
  kNeedsModifier,  // A key alone, or with Shift: it types.
  kReserved,       // macOS's, or text editing's.
};
struct Check {
  Problem problem = Problem::kNone;
  // kReserved: what it does ("Copier").
  std::u16string use;
};
Check CheckShortcut(const Shortcut& shortcut);

}  // namespace bro::shortcuts

#endif  // BRO_BROWSER_SHORTCUTS_SHORTCUT_COMMANDS_H_
