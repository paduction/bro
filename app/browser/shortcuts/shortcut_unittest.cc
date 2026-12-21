#include "bro/browser/shortcuts/shortcut.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "testing/gtest/include/gtest/gtest.h"

namespace bro::shortcuts {
namespace {

// macOS's "Français" keyboard: the digits need Shift, "[" isn't on a key.
const KeyboardLayout& Azerty() {
  static const KeyboardLayout layout = [] {
    KeyboardLayout azerty = KeyboardLayout::Us();
    azerty.keys[0] = {u'q', u'Q'};
    azerty.keys[6] = {u'w', u'W'};
    azerty.keys[10] = {u'@', u'#'};
    azerty.keys[12] = {u'a', u'A'};
    azerty.keys[13] = {u'z', u'Z'};
    azerty.keys[18] = {u'&', u'1'};
    azerty.keys[19] = {u'é', u'2'};
    azerty.keys[20] = {u'"', u'3'};
    azerty.keys[21] = {u'\'', u'4'};
    azerty.keys[22] = {u'§', u'6'};
    azerty.keys[23] = {u'(', u'5'};
    azerty.keys[24] = {u'-', u'_'};
    azerty.keys[25] = {u'ç', u'9'};
    azerty.keys[26] = {u'è', u'7'};
    azerty.keys[27] = {u')', u'°'};
    azerty.keys[28] = {u'!', u'8'};
    azerty.keys[29] = {u'à', u'0'};
    azerty.keys[30] = {u'$', u'*'};
    azerty.keys[33] = {u'^', u'¨'};
    azerty.keys[39] = {u'ù', u'%'};
    azerty.keys[41] = {u'm', u'M'};
    azerty.keys[42] = {u'`', u'£'};
    azerty.keys[43] = {u';', u'.'};
    azerty.keys[44] = {u'=', u'+'};
    azerty.keys[46] = {u',', u'?'};
    azerty.keys[47] = {u':', u'/'};
    azerty.keys[50] = {u'<', u'>'};
    return azerty;
  }();
  return layout;
}

std::vector<std::string> Pressed(int key_code,
                                 int modifiers,
                                 char16_t typed,
                                 const KeyboardLayout& layout) {
  std::vector<std::string> found;
  for (const Shortcut& shortcut :
       Candidates({key_code, modifiers, typed}, layout)) {
    found.push_back(SerializeShortcut(shortcut));
  }
  return found;
}

std::u16string Shown(std::string_view text, const KeyboardLayout& layout) {
  return ShortcutText(*ParseShortcut(text), layout);
}

using Keys = std::vector<std::string>;

TEST(ShortcutTest, ParsesAndWrites) {
  for (const char* text :
       {"cmd+t", "ctrl+alt+shift+cmd+k", "shift+cmd+[", "cmd+plus", "cmd+-",
        "ctrl+1", "f5", "cmd+f19", "alt+cmd+left", "ctrl+tab", "cmd+é"}) {
    const std::optional<Shortcut> shortcut = ParseShortcut(text);
    ASSERT_TRUE(shortcut) << text;
    EXPECT_EQ(SerializeShortcut(*shortcut), text);
  }
  // The modifiers in any order.
  EXPECT_EQ(ParseShortcut("cmd+shift+t"), ParseShortcut("shift+cmd+t"));
}

TEST(ShortcutTest, RefusesWhatIsNotAShortcut) {
  for (const char* text :
       {"", "+", "cmd+", "cmd", "cmd++", "T", "cmd+T", "cmd+tt", "cmd+cmd+t",
        "super+t", "cmd+f20", "cmd +t", "cmd+ ", "cmd+É", "\xFF", "cmd+\xC3"}) {
    EXPECT_FALSE(ParseShortcut(text)) << text;
  }
}

TEST(ShortcutTest, KindsOfKeys) {
  EXPECT_TRUE(ParseShortcut("f5")->IsFunctionKey());
  EXPECT_FALSE(ParseShortcut("cmd+f")->IsFunctionKey());
  EXPECT_FALSE(ParseShortcut("left")->IsFunctionKey());
  EXPECT_TRUE(ParseShortcut("left")->IsNamedKey());
  EXPECT_EQ(ParseShortcut("cmd+é")->Character(), u'é');
  EXPECT_EQ(ParseShortcut("f5")->Character(), 0);
}

TEST(ShortcutTest, ReadsTheExtensions) {
  EXPECT_EQ(ParseExtensionShortcut("mac:Command+Shift+Y"),
            ParseShortcut("shift+cmd+y"));
  EXPECT_EQ(ParseExtensionShortcut("mac:Alt+Comma"), ParseShortcut("alt+,"));
  EXPECT_EQ(ParseExtensionShortcut("mac:Ctrl+PageUp"),
            ParseShortcut("ctrl+pageup"));
  EXPECT_FALSE(ParseExtensionShortcut("linux:Ctrl+Shift+Y"));
  EXPECT_FALSE(ParseExtensionShortcut("mac:MediaPlayPause:abcdef"));
  EXPECT_FALSE(ParseExtensionShortcut(""));
}

TEST(ShortcutTest, ShownAsInTheMenus) {
  const KeyboardLayout& us = KeyboardLayout::Us();
  EXPECT_EQ(Shown("shift+ctrl+f", us), u"⌃⇧F");
  EXPECT_EQ(Shown("cmd+alt+ctrl+shift+1", us), u"⌃⌥⇧⌘1");
  EXPECT_EQ(Shown("cmd+plus", us), u"⌘+");
  EXPECT_EQ(Shown("alt+cmd+left", us), u"⌥⌘←");
  EXPECT_EQ(Shown("f5", us), u"F5");
  EXPECT_EQ(ShortcutCaps(*ParseShortcut("ctrl+shift+f"), us),
            (std::vector<std::u16string>{u"⌃", u"⇧", u"F"}));
}

TEST(ShortcutTest, AmericanKeyboard) {
  const KeyboardLayout& us = KeyboardLayout::Us();
  EXPECT_EQ(Pressed(17, kCommand, u't', us), (Keys{"cmd+t"}));
  EXPECT_EQ(Pressed(17, kCommand | kShift, u'T', us), (Keys{"shift+cmd+t"}));
  EXPECT_EQ(Pressed(18, kControl, u'1', us), (Keys{"ctrl+1"}));
  // ⇧1 types "!": still the digit first.
  EXPECT_EQ(Pressed(18, kControl | kShift, u'!', us),
            (Keys{"ctrl+shift+1", "ctrl+!"}));
  // ⌘+ with Shift, as written in the menus.
  EXPECT_EQ(Pressed(24, kCommand | kShift, u'+', us),
            (Keys{"shift+cmd+=", "cmd+plus"}));
  EXPECT_EQ(Pressed(96, kNoModifier, 0xF708, us), (Keys{"f5"}));
  EXPECT_EQ(Pressed(123, kOption | kCommand, 0xF702, us),
            (Keys{"alt+cmd+left"}));
}

TEST(ShortcutTest, AzertyDigits) {
  // "1" to "9" and "0", by their keys' places.
  constexpr int kPlaces[] = {18, 19, 20, 21, 23, 22, 26, 28, 25, 29};
  int digit = 1;
  for (const int place : kPlaces) {
    const std::string number = std::to_string(digit % 10);
    const KeyboardLayout::Key& key = Azerty().keys[place];
    // ⌃1 without Shift, though the key alone types "&".
    Keys found = Pressed(place, kControl, key.plain, Azerty());
    ASSERT_FALSE(found.empty());
    EXPECT_EQ(found.front(), "ctrl+" + number);
    // ⌃⇧1 is another one: Shift is there.
    found = Pressed(place, kControl | kShift, key.shifted, Azerty());
    ASSERT_FALSE(found.empty());
    EXPECT_EQ(found.front(), "ctrl+shift+" + number);
    ++digit;
  }
  EXPECT_EQ(Shown("ctrl+1", Azerty()), u"⌃1");
  EXPECT_EQ(KeyCodeFor("1", Azerty()), 18);
}

TEST(ShortcutTest, AzertyLettersAndPunctuation) {
  // By what is written on the key, not by its place.
  EXPECT_EQ(Pressed(12, kCommand, u'a', Azerty()), (Keys{"cmd+a"}));
  EXPECT_EQ(KeyCodeFor("a", Azerty()), 12);
  EXPECT_EQ(Pressed(46, kCommand, u',', Azerty()), (Keys{"cmd+,"}));
  // ⌘? and ⌘. need Shift there.
  EXPECT_EQ(Pressed(46, kCommand | kShift, u'?', Azerty()),
            (Keys{"shift+cmd+,", "cmd+?"}));
  EXPECT_EQ(Pressed(43, kCommand | kShift, u'.', Azerty()),
            (Keys{"shift+cmd+;", "cmd+."}));
  EXPECT_EQ(Pressed(19, kOption | kCommand, u'é', Azerty()),
            (Keys{"alt+cmd+2", "alt+cmd+é"}));
}

TEST(ShortcutTest, AzertyKeysItDoesNotHave) {
  // "[" is at the place of "^", a dead key: the event types nothing.
  EXPECT_EQ(Pressed(33, kCommand, 0, Azerty()), (Keys{"cmd+^", "cmd+["}));
  // Shown as written on this keyboard.
  EXPECT_EQ(Shown("cmd+[", Azerty()), u"⌘^");
  EXPECT_EQ(Shown("cmd+[", KeyboardLayout::Us()), u"⌘[");
  EXPECT_EQ(KeyCodeFor("[", Azerty()), 33);
}

TEST(ShortcutTest, AmericanEventsOnAzerty) {
  // Chromium's own events, made of an American keyboard's characters.
  EXPECT_EQ(Pressed(33, kCommand | kShift, u'{', Azerty()).front(),
            "shift+cmd+[");
  EXPECT_EQ(Pressed(18, kCommand, u'1', Azerty()).front(), "cmd+1");
}

TEST(ShortcutTest, OtherAlphabets) {
  KeyboardLayout russian = KeyboardLayout::Us();
  russian.keys[17] = {u'\u0435', u'\u0415'};
  EXPECT_EQ(Pressed(17, kCommand, u'\u0435', russian), (Keys{"cmd+t"}));
  EXPECT_EQ(Pressed(17, kCommand | kShift, u'\u0415', russian),
            (Keys{"shift+cmd+t"}));
}

TEST(ShortcutTest, Keypad) {
  EXPECT_EQ(Pressed(83, kCommand, u'1', Azerty()), (Keys{"cmd+1"}));
  EXPECT_EQ(Pressed(69, kCommand, u'+', Azerty()), (Keys{"cmd+plus"}));
}

TEST(ShortcutTest, NothingToRecord) {
  EXPECT_TRUE(Candidates({-1, kCommand, 0}, KeyboardLayout::Us()).empty());
  EXPECT_TRUE(Candidates({200, kCommand, 0}, KeyboardLayout::Us()).empty());
  // A modifier alone (the Command key's own code).
  EXPECT_TRUE(Candidates({55, kCommand, 0}, KeyboardLayout::Us()).empty());
}

TEST(ShortcutTest, KeysThatEditText) {
  for (const char* text : {"ctrl+d", "ctrl+shift+f", "alt+e", "alt+left"}) {
    EXPECT_TRUE(EditsText(*ParseShortcut(text))) << text;
  }
  for (const char* text :
       {"ctrl+1", "ctrl+r", "cmd+d", "alt+cmd+e", "alt+f5", "f5", "ctrl+tab",
        "ctrl+alt+d"}) {
    EXPECT_FALSE(EditsText(*ParseShortcut(text))) << text;
  }
}

}  // namespace
}  // namespace bro::shortcuts
