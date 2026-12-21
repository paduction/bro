#include "bro/browser/shortcuts/shortcut_commands.h"

#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "chrome/app/chrome_command_ids.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace bro::shortcuts {
namespace {

Problem ProblemOf(std::string_view text) {
  return CheckShortcut(*ParseShortcut(text)).problem;
}

TEST(ShortcutCommandsTest, EachCommandOnce) {
  std::set<int> ids;
  std::set<std::string> names;
  for (const Command& command : Commands()) {
    EXPECT_TRUE(ids.insert(command.id).second) << command.name;
    EXPECT_TRUE(names.insert(command.name).second) << command.name;
    EXPECT_EQ(FindCommand(command.id), &command);
    EXPECT_EQ(FindCommandByName(command.name), &command);
    EXPECT_FALSE(command.Title().empty()) << command.name;
  }
  EXPECT_EQ(FindCommand(0), nullptr);
  EXPECT_EQ(FindCommandByName(""), nullptr);
}

TEST(ShortcutCommandsTest, NoShortcutTwice) {
  std::map<Shortcut, std::string> owners;
  for (const Command& command : Commands()) {
    for (const Shortcut& shortcut : command.defaults) {
      const auto [it, added] = owners.emplace(shortcut, command.name);
      EXPECT_TRUE(added) << SerializeShortcut(shortcut) << " of "
                         << command.name << " and " << it->second;
    }
  }
}

TEST(ShortcutCommandsTest, DefaultsFollowTheRules) {
  for (const Command& command : Commands()) {
    for (const Shortcut& shortcut : command.defaults) {
      EXPECT_TRUE(IsDelayedShortcut(shortcut) ||
                  CheckShortcut(shortcut).problem == Problem::kNone)
          << SerializeShortcut(shortcut) << " of " << command.name;
    }
  }
}

TEST(ShortcutCommandsTest, SpacesTabsAndLayoutsByNumber) {
  const Command* space = FindCommand(IDC_BRO_SPACE_1 + 2);
  ASSERT_TRUE(space);
  EXPECT_EQ(space->name, "space-3");
  EXPECT_EQ(space->defaults, std::vector{*ParseShortcut("ctrl+3")});
  // ⌘3 and ⌃⇧3 stay what they were.
  EXPECT_EQ(FindCommand(IDC_SELECT_TAB_2)->defaults,
            std::vector{*ParseShortcut("cmd+3")});
  EXPECT_EQ(FindCommand(IDC_BRO_LAYOUT_1 + 2)->defaults,
            std::vector{*ParseShortcut("ctrl+shift+3")});
  EXPECT_EQ(FindCommand(IDC_SELECT_LAST_TAB)->defaults,
            std::vector{*ParseShortcut("cmd+9")});
}

TEST(ShortcutCommandsTest, ReservedKeys) {
  for (const char* text :
       {"cmd+c", "cmd+v", "cmd+x", "cmd+z", "shift+cmd+z", "cmd+a", "cmd+q",
        "cmd+h", "cmd+m", "cmd+tab", "cmd+space", "alt+cmd+escape",
        "cmd+left"}) {
    const Check check = CheckShortcut(*ParseShortcut(text));
    EXPECT_EQ(check.problem, Problem::kReserved) << text;
    EXPECT_FALSE(check.use.empty()) << text;
  }
}

TEST(ShortcutCommandsTest, NeedsAModifier) {
  for (const char* text : {"k", "shift+k", "1", "left", "space", "shift+tab"}) {
    EXPECT_EQ(ProblemOf(text), Problem::kNeedsModifier) << text;
  }
  for (const char* text :
       {"cmd+k", "ctrl+k", "alt+k", "f1", "f19", "shift+f5", "ctrl+cmd+c"}) {
    EXPECT_EQ(ProblemOf(text), Problem::kNone) << text;
  }
}

}  // namespace
}  // namespace bro::shortcuts
