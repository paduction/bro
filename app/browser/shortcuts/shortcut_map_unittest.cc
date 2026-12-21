#include "bro/browser/shortcuts/shortcut_map.h"

#include <initializer_list>
#include <string_view>
#include <utility>
#include <vector>

#include "base/values.h"
#include "bro/browser/shortcuts/shortcut_commands.h"
#include "chrome/app/chrome_command_ids.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace bro::shortcuts {
namespace {

using Kind = KeyDecision::Kind;

constexpr int kSidebar = IDC_TOGGLE_VERTICAL_TABS_COLLAPSE;  // ⌘S.
constexpr int kSplit = IDC_BRO_TOGGLE_SPLIT;                 // ⌥⌘S.

Shortcut Key(std::string_view text) {
  return *ParseShortcut(text);
}

std::vector<Shortcut> Keys(std::initializer_list<std::string_view> texts) {
  std::vector<Shortcut> keys;
  for (std::string_view text : texts) {
    keys.push_back(Key(text));
  }
  return keys;
}

// The command that has `text`; 0: none.
int OwnerOf(const ShortcutMap& map, std::string_view text) {
  const auto found = map.Find(Keys({text}));
  return found ? found->command : 0;
}

// Preferences with these commands.
base::DictValue Saved(base::DictValue commands, int version = 1) {
  return base::DictValue()
      .Set("version", version)
      .Set("commands", std::move(commands));
}

base::ListValue List(std::initializer_list<std::string_view> texts) {
  base::ListValue list;
  for (std::string_view text : texts) {
    list.Append(text);
  }
  return list;
}

TEST(ShortcutMapTest, StartsWithTheCatalog) {
  const ShortcutMap map;
  EXPECT_FALSE(map.HasChanges());
  EXPECT_TRUE(map.ToValue().empty());
  EXPECT_EQ(map.For(kSidebar), Keys({"cmd+s"}));
  EXPECT_TRUE(map.For(IDC_BRO_COPY_LINK).empty());
  EXPECT_TRUE(map.For(-12).empty());
  EXPECT_EQ(OwnerOf(map, "ctrl+1"), IDC_BRO_SPACE_1);
  EXPECT_EQ(OwnerOf(map, "ctrl+cmd+j"), 0);
}

TEST(ShortcutMapTest, ChangingFreesTheOldKeys) {
  ShortcutMap map;
  map.Set(kSplit, Key("ctrl+cmd+d"));
  EXPECT_EQ(map.For(kSplit), Keys({"ctrl+cmd+d"}));
  EXPECT_TRUE(map.IsChanged(kSplit));
  EXPECT_EQ(OwnerOf(map, "ctrl+cmd+d"), kSplit);
  EXPECT_EQ(OwnerOf(map, "alt+cmd+s"), 0);
  // Its own again, typed by hand: nothing changed any more.
  map.Set(kSplit, Key("alt+cmd+s"));
  EXPECT_FALSE(map.HasChanges());
}

TEST(ShortcutMapTest, TakingOver) {
  ShortcutMap map;
  const std::vector<Shortcut> keys = Keys({"cmd+s"});
  const auto found = map.Find(keys, kSplit);
  ASSERT_TRUE(found);
  EXPECT_EQ(found->command, kSidebar);
  EXPECT_FALSE(map.Find(keys, kSidebar));

  map.Set(kSplit, keys.front(), keys);
  EXPECT_EQ(OwnerOf(map, "cmd+s"), kSplit);
  EXPECT_TRUE(map.For(kSidebar).empty());
  EXPECT_TRUE(map.IsChanged(kSidebar));

  // Back to its own: asked first, then taken back.
  EXPECT_EQ(map.ResetConflict(kSidebar), kSplit);
  EXPECT_FALSE(map.ResetConflict(kSplit));
  map.Reset(kSidebar);
  EXPECT_EQ(OwnerOf(map, "cmd+s"), kSidebar);
  EXPECT_TRUE(map.For(kSplit).empty());
  map.ResetAll();
  EXPECT_FALSE(map.HasChanges());
  EXPECT_EQ(map, ShortcutMap());
}

TEST(ShortcutMapTest, TakesOnlyTheKeysAsked) {
  ShortcutMap map;
  map.Set(kSplit, Key("ctrl+pagedown"));
  EXPECT_EQ(map.For(IDC_SELECT_NEXT_TAB),
            Keys({"shift+cmd+]", "alt+cmd+right"}));
}

TEST(ShortcutMapTest, TakesWhatTheSameKeysAlsoStandFor) {
  // ⇧⌘, on AZERTY is ⌘? too, the help's.
  ShortcutMap map;
  const std::vector<Shortcut> keys = Keys({"shift+cmd+,", "cmd+?"});
  EXPECT_EQ(map.Find(keys, kSplit)->command, IDC_HELP_PAGE_VIA_MENU);
  map.Set(kSplit, keys.front(), keys);
  EXPECT_EQ(map.For(kSplit), Keys({"shift+cmd+,"}));
  EXPECT_TRUE(map.For(IDC_HELP_PAGE_VIA_MENU).empty());
}

TEST(ShortcutMapTest, Removing) {
  ShortcutMap map;
  map.Remove(kSidebar);
  EXPECT_TRUE(map.For(kSidebar).empty());
  EXPECT_TRUE(map.IsChanged(kSidebar));
  EXPECT_EQ(OwnerOf(map, "cmd+s"), 0);
  // It had none: not a change.
  map.Remove(IDC_BRO_COPY_LINK);
  EXPECT_FALSE(map.IsChanged(IDC_BRO_COPY_LINK));
  map.Remove(-12);
  map.Set(-12, Key("ctrl+cmd+j"));
  EXPECT_EQ(OwnerOf(map, "ctrl+cmd+j"), 0);
}

TEST(ShortcutMapTest, SavesAndLoads) {
  ShortcutMap map;
  map.Set(kSplit, Key("cmd+s"));
  map.Set(IDC_BRO_COPY_LINK, Key("ctrl+cmd+plus"));
  map.Remove(IDC_PRINT);
  const base::DictValue value = map.ToValue();
  EXPECT_EQ(value.FindInt("version"), 1);
  EXPECT_EQ(ShortcutMap::FromValue(value), map);
}

TEST(ShortcutMapTest, AnotherVersionIsLeftOut) {
  auto commands = [] {
    return base::DictValue().Set("split", List({"ctrl+cmd+d"}));
  };
  EXPECT_TRUE(ShortcutMap::FromValue(Saved(commands())).HasChanges());
  EXPECT_FALSE(ShortcutMap::FromValue(Saved(commands(), 2)).HasChanges());
  EXPECT_FALSE(ShortcutMap::FromValue(
                   base::DictValue().Set("commands", commands()))
                   .HasChanges());
  EXPECT_FALSE(ShortcutMap::FromValue(base::DictValue()).HasChanges());
  EXPECT_FALSE(ShortcutMap::FromValue(base::DictValue()
                                          .Set("version", 1)
                                          .Set("commands", "oops"))
                   .HasChanges());
}

TEST(ShortcutMapTest, DamagedEntriesAreLeftOut) {
  const ShortcutMap map = ShortcutMap::FromValue(
      Saved(base::DictValue()
                .Set("not-a-command", List({"ctrl+cmd+j"}))
                .Set("sidebar", "cmd+j")
                .Set("print", List({"cmd+"}))
                .Set("find", List({"cmd+c"}))  // Reserved.
                .Set("reload", List({"r"}))    // Types.
                .Set("reader", base::ListValue().Append(7))
                .Set("history", List({"ctrl+cmd+1", "ctrl+cmd+2",
                                      "ctrl+cmd+3", "ctrl+cmd+4",
                                      "ctrl+cmd+5"}))
                // One right, one not: the right one.
                .Set("split", List({"oops", "ctrl+cmd+d"}))));
  EXPECT_EQ(map.For(kSplit), Keys({"ctrl+cmd+d"}));
  EXPECT_FALSE(map.IsChanged(kSidebar));
  EXPECT_FALSE(map.IsChanged(IDC_PRINT));
  EXPECT_FALSE(map.IsChanged(IDC_FIND));
  EXPECT_FALSE(map.IsChanged(IDC_RELOAD));
  EXPECT_FALSE(map.IsChanged(IDC_BRO_READER));
  EXPECT_FALSE(map.IsChanged(IDC_SHOW_HISTORY));
  EXPECT_EQ(OwnerOf(map, "ctrl+cmd+j"), 0);
}

TEST(ShortcutMapTest, AShortcutHasOneCommand) {
  // Twice in the preferences: the first command keeps it.
  const ShortcutMap twice = ShortcutMap::FromValue(
      Saved(base::DictValue()
                .Set("print", List({"ctrl+cmd+d"}))
                .Set("split", List({"ctrl+cmd+d"}))));
  EXPECT_EQ(OwnerOf(twice, "ctrl+cmd+d"), IDC_PRINT);
  EXPECT_FALSE(twice.IsChanged(kSplit));
  // Another command's own: the user's choice wins.
  const ShortcutMap taken = ShortcutMap::FromValue(
      Saved(base::DictValue().Set("split", List({"cmd+s"}))));
  EXPECT_EQ(OwnerOf(taken, "cmd+s"), kSplit);
  EXPECT_TRUE(taken.For(kSidebar).empty());
}

TEST(ShortcutMapTest, ACommandKeepsItsOwn) {
  // ⌘← is the cursor's, but goes back too.
  const ShortcutMap map = ShortcutMap::FromValue(
      Saved(base::DictValue().Set("back", List({"cmd+left"}))));
  EXPECT_EQ(map.For(IDC_BACK), Keys({"cmd+left"}));
}

KeyDecision Decide(const ShortcutMap& map,
                   std::string_view keys,
                   int menu_command = -1,
                   bool typing = false) {
  return DecideKey(map, Keys({keys}), menu_command, typing);
}

TEST(DecideKeyTest, UnchangedMenusAreAppKits) {
  const ShortcutMap map;
  EXPECT_EQ(Decide(map, "cmd+t", IDC_NEW_TAB).kind, Kind::kChromium);
  EXPECT_EQ(Decide(map, "ctrl+shift+f").kind, Kind::kChromium);
  // Nobody's.
  EXPECT_EQ(Decide(map, "ctrl+cmd+j").kind, Kind::kChromium);
  // Once the page left it.
  EXPECT_EQ(Decide(map, "cmd+left").kind, Kind::kChromium);
}

TEST(DecideKeyTest, BroRunsItsOwn) {
  const ShortcutMap map;
  KeyDecision decision = Decide(map, "ctrl+2");
  EXPECT_EQ(decision.kind, Kind::kRun);
  EXPECT_EQ(decision.command, IDC_BRO_SPACE_1 + 1);
  decision = Decide(map, "shift+cmd+]");
  EXPECT_EQ(decision.kind, Kind::kRun);
  EXPECT_EQ(decision.command, IDC_SELECT_NEXT_TAB);
}

TEST(DecideKeyTest, TheUsersComesBeforeTheMenu) {
  ShortcutMap map;
  map.Set(kSplit, Key("cmd+s"));
  // A menu that would still have it.
  const KeyDecision decision = Decide(map, "cmd+s", kSidebar);
  EXPECT_EQ(decision.kind, Kind::kRun);
  EXPECT_EQ(decision.command, kSplit);
  // The old keys do nothing of Bro's.
  EXPECT_EQ(Decide(map, "alt+cmd+s").kind, Kind::kChromium);
}

TEST(DecideKeyTest, DevModeRunsOutsideTextFields) {
  ShortcutMap map;
  const KeyDecision decision = Decide(map, "ctrl+d");
  EXPECT_EQ(decision.kind, Kind::kRun);
  EXPECT_EQ(decision.command, IDC_BRO_TOGGLE_DEV_MODE);
  EXPECT_EQ(Decide(map, "ctrl+d", -1, /*typing=*/true).kind, Kind::kNothing);
}

TEST(DecideKeyTest, NotWhileTyping) {
  ShortcutMap map;
  map.Set(kSplit, Key("ctrl+d"));
  EXPECT_EQ(Decide(map, "ctrl+d").kind, Kind::kRun);
  EXPECT_EQ(Decide(map, "ctrl+d", -1, /*typing=*/true).kind, Kind::kNothing);
  // Through a menu too.
  map.Set(IDC_NEW_TAB, Key("ctrl+b"));
  EXPECT_EQ(Decide(map, "ctrl+b", IDC_NEW_TAB).kind, Kind::kChromium);
  EXPECT_EQ(Decide(map, "ctrl+b", IDC_NEW_TAB, /*typing=*/true).kind,
            Kind::kNothing);
  // The ones that don't edit text work everywhere.
  EXPECT_EQ(Decide(map, "ctrl+2", -1, /*typing=*/true).kind, Kind::kRun);
  map.Set(kSplit, Key("ctrl+cmd+d"));
  EXPECT_EQ(Decide(map, "ctrl+cmd+d", -1, /*typing=*/true).kind, Kind::kRun);
}

}  // namespace
}  // namespace bro::shortcuts
