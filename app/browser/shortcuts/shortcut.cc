#include "bro/browser/shortcuts/shortcut.h"

#include <algorithm>
#include <utility>

#include "base/strings/strcat.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "bro/browser/ui/bro_strings.h"

namespace bro::shortcuts {

namespace {

// The keys that aren't characters: name, virtual key code, as shown.
struct NamedKey {
  std::string_view name;
  int key_code;
  std::u16string_view label;
};

constexpr NamedKey kNamedKeys[] = {
    {"left", 123, u"←"},     {"right", 124, u"→"},    {"down", 125, u"↓"},
    {"up", 126, u"↑"},       {"tab", 48, u"⇥"},       {"return", 36, u"↩"},
    {"return", 76, u"↩"},    {"space", 49, u""},      {"escape", 53, u"⎋"},
    {"backspace", 51, u"⌫"}, {"delete", 117, u"⌦"},   {"home", 115, u"↖"},
    {"end", 119, u"↘"},      {"pageup", 116, u"⇞"},   {"pagedown", 121, u"⇟"},
    {"f1", 122, u"F1"},      {"f2", 120, u"F2"},      {"f3", 99, u"F3"},
    {"f4", 118, u"F4"},      {"f5", 96, u"F5"},       {"f6", 97, u"F6"},
    {"f7", 98, u"F7"},       {"f8", 100, u"F8"},      {"f9", 101, u"F9"},
    {"f10", 109, u"F10"},    {"f11", 103, u"F11"},    {"f12", 111, u"F12"},
    {"f13", 105, u"F13"},    {"f14", 107, u"F14"},    {"f15", 113, u"F15"},
    {"f16", 106, u"F16"},    {"f17", 64, u"F17"},     {"f18", 79, u"F18"},
    {"f19", 80, u"F19"},
};

// The keypad: the same on every keyboard.
constexpr std::pair<int, char16_t> kKeypad[] = {
    {65, u'.'}, {67, u'*'}, {69, u'+'}, {75, u'/'}, {78, u'-'}, {81, u'='},
    {82, u'0'}, {83, u'1'}, {84, u'2'}, {85, u'3'}, {86, u'4'}, {87, u'5'},
    {88, u'6'}, {89, u'7'}, {91, u'8'}, {92, u'9'},
};

// In the order macOS shows them.
struct ModifierName {
  int modifier;
  std::string_view name;
  std::u16string_view symbol;
};
constexpr ModifierName kModifiers[] = {
    {kControl, "ctrl", u"⌃"},
    {kOption, "alt", u"⌥"},
    {kShift, "shift", u"⇧"},
    {kCommand, "cmd", u"⌘"},
};

const NamedKey* FindNamedKey(std::string_view name) {
  for (const NamedKey& key : kNamedKeys) {
    if (key.name == name) {
      return &key;
    }
  }
  return nullptr;
}

constexpr bool IsDigit(char16_t c) {
  return c >= u'0' && c <= u'9';
}

// Letters of the Western keyboards (Latin-1): é, ç, ñ… The ICU tables would
// be a heavy dependency for them.
constexpr bool IsUpper(char16_t c) {
  return (c >= u'A' && c <= u'Z') || (c >= 0xC0 && c <= 0xDE && c != 0xD7);
}
constexpr bool IsLower(char16_t c) {
  return (c >= u'a' && c <= u'z') || (c >= 0xE0 && c <= 0xFE && c != 0xF7);
}
constexpr char16_t ToLower(char16_t c) {
  return IsUpper(c) ? c + 0x20 : c;
}
constexpr char16_t ToUpper(char16_t c) {
  return IsLower(c) ? c - 0x20 : c;
}

// A character a key can be named after: not a space, a control character or
// AppKit's private ones for the arrows.
constexpr bool IsKeyCharacter(char16_t c) {
  return c > 0x20 && !(c >= 0x7F && c <= 0xA0) && !(c >= 0xD800 && c <= 0xF8FF);
}

std::string KeyName(char16_t c) {
  return base::UTF16ToUTF8(std::u16string(1, c));
}

// A letter the shortcuts of a Mac app can't be written with (Cyrillic,
// Greek…): macOS takes the Latin letter at the same place.
constexpr bool IsForeignLetter(char16_t c) {
  return c >= 0x0370;
}

}  // namespace

bool Shortcut::IsFunctionKey() const {
  return key.size() >= 2 && key[0] == 'f' && IsNamedKey();
}

bool Shortcut::IsNamedKey() const {
  return FindNamedKey(key) != nullptr;
}

char16_t Shortcut::Character() const {
  if (IsNamedKey()) {
    return 0;
  }
  const std::u16string text = base::UTF8ToUTF16(key);
  return text.size() == 1 ? text[0] : 0;
}

std::optional<Shortcut> ParseShortcut(std::string_view text) {
  const std::vector<std::string_view> parts = base::SplitStringPiece(
      text, "+", base::KEEP_WHITESPACE, base::SPLIT_WANT_ALL);
  if (parts.empty()) {
    return std::nullopt;
  }
  Shortcut shortcut;
  for (size_t i = 0; i + 1 < parts.size(); ++i) {
    const auto it = std::ranges::find(kModifiers, parts[i],
                                      &ModifierName::name);
    if (it == std::end(kModifiers) || (shortcut.modifiers & it->modifier)) {
      return std::nullopt;
    }
    shortcut.modifiers |= it->modifier;
  }
  const std::string_view key = parts.back();
  if (key == "plus") {
    shortcut.key = "+";
    return shortcut;
  }
  if (FindNamedKey(key)) {
    shortcut.key = std::string(key);
    return shortcut;
  }
  if (!base::IsStringUTF8(key)) {
    return std::nullopt;
  }
  const std::u16string character = base::UTF8ToUTF16(key);
  if (character.size() != 1 || !IsKeyCharacter(character[0]) ||
      IsUpper(character[0])) {
    return std::nullopt;
  }
  shortcut.key = std::string(key);
  return shortcut;
}

std::string SerializeShortcut(const Shortcut& shortcut) {
  std::string text;
  for (const ModifierName& modifier : kModifiers) {
    if (shortcut.modifiers & modifier.modifier) {
      base::StrAppend(&text, {modifier.name, "+"});
    }
  }
  text += shortcut.key == "+" ? "plus" : shortcut.key;
  return text;
}

std::optional<Shortcut> ParseExtensionShortcut(std::string_view text) {
  constexpr std::string_view kPlatform = "mac:";
  if (!text.starts_with(kPlatform)) {
    return std::nullopt;
  }
  static constexpr std::pair<std::string_view, std::string_view> kNames[] = {
      {"command", "cmd"}, {"macctrl", "ctrl"}, {"comma", ","}, {"period", "."},
  };
  std::vector<std::string> parts;
  for (std::string_view part : base::SplitStringPiece(
           text.substr(kPlatform.size()), "+", base::KEEP_WHITESPACE,
           base::SPLIT_WANT_ALL)) {
    std::string name = base::ToLowerASCII(part);
    for (const auto& [theirs, ours] : kNames) {
      if (name == theirs) {
        name = std::string(ours);
      }
    }
    parts.push_back(std::move(name));
  }
  return ParseShortcut(base::JoinString(parts, "+"));
}

bool KeyboardLayout::CanType(char16_t character) const {
  return std::ranges::any_of(keys, [character](const Key& key) {
    return key.plain == character || key.shifted == character;
  });
}

// static
const KeyboardLayout& KeyboardLayout::Us() {
  static const KeyboardLayout layout = [] {
    KeyboardLayout us;
    struct Place {
      int key_code;
      char16_t plain;
      char16_t shifted;
    };
    constexpr Place kPlaces[] = {
        {0, u'a', u'A'},  {1, u's', u'S'},  {2, u'd', u'D'},
        {3, u'f', u'F'},  {4, u'h', u'H'},  {5, u'g', u'G'},
        {6, u'z', u'Z'},  {7, u'x', u'X'},  {8, u'c', u'C'},
        {9, u'v', u'V'},  {11, u'b', u'B'}, {12, u'q', u'Q'},
        {13, u'w', u'W'}, {14, u'e', u'E'}, {15, u'r', u'R'},
        {16, u'y', u'Y'}, {17, u't', u'T'}, {18, u'1', u'!'},
        {19, u'2', u'@'}, {20, u'3', u'#'}, {21, u'4', u'$'},
        {22, u'6', u'^'}, {23, u'5', u'%'}, {24, u'=', u'+'},
        {25, u'9', u'('}, {26, u'7', u'&'}, {27, u'-', u'_'},
        {28, u'8', u'*'}, {29, u'0', u')'}, {30, u']', u'}'},
        {31, u'o', u'O'}, {32, u'u', u'U'}, {33, u'[', u'{'},
        {34, u'i', u'I'}, {35, u'p', u'P'}, {37, u'l', u'L'},
        {38, u'j', u'J'}, {39, u'\'', u'"'}, {40, u'k', u'K'},
        {41, u';', u':'}, {42, u'\\', u'|'}, {43, u',', u'<'},
        {44, u'/', u'?'}, {45, u'n', u'N'}, {46, u'm', u'M'},
        {47, u'.', u'>'}, {50, u'`', u'~'},
    };
    for (const Place& place : kPlaces) {
      us.keys[place.key_code] = {place.plain, place.shifted};
    }
    return us;
  }();
  return layout;
}

std::vector<Shortcut> Candidates(const KeyPress& press,
                                 const KeyboardLayout& layout) {
  std::vector<Shortcut> found;
  auto add = [&found](int modifiers, std::string key) {
    Shortcut shortcut{modifiers, std::move(key)};
    if (std::ranges::find(found, shortcut) == found.end()) {
      found.push_back(std::move(shortcut));
    }
  };
  for (const NamedKey& key : kNamedKeys) {
    if (key.key_code == press.key_code) {
      add(press.modifiers, std::string(key.name));
      return found;
    }
  }
  for (const auto& [key_code, character] : kKeypad) {
    if (key_code == press.key_code) {
      add(press.modifiers, KeyName(character));
      return found;
    }
  }
  if (press.key_code < 0 ||
      press.key_code >= static_cast<int>(layout.keys.size())) {
    return found;
  }

  const bool shift = press.modifiers & kShift;
  const KeyboardLayout::Key& here = layout.keys[press.key_code];
  const KeyboardLayout::Key& us = KeyboardLayout::Us().keys[press.key_code];
  // What the key types alone and with Shift. The event first: Chromium makes
  // up American ones to ask what some keys do.
  char16_t plain = here.plain;
  char16_t shifted = here.shifted;
  if (press.typed && shift && press.typed != here.shifted) {
    shifted = press.typed;
    plain = press.typed == us.shifted ? us.plain : ToLower(press.typed);
  } else if (press.typed && !shift && press.typed != here.plain) {
    plain = press.typed;
    shifted = press.typed == us.plain ? us.shifted : 0;
  }
  if (IsForeignLetter(plain) || !plain) {
    plain = us.plain;
    shifted = us.shifted;
  }
  plain = ToLower(plain);
  if (!IsKeyCharacter(plain)) {
    return found;
  }

  // A digit, with or without Shift.
  if (!IsDigit(plain) && IsDigit(shifted)) {
    add(press.modifiers, KeyName(shifted));
  }
  add(press.modifiers, KeyName(plain));
  if (shift && IsKeyCharacter(shifted) && !IsDigit(shifted) &&
      !IsUpper(shifted) && !IsLower(shifted)) {
    add(press.modifiers & ~kShift, KeyName(shifted));
  }
  if (IsKeyCharacter(us.plain) && !IsDigit(us.plain) && !IsLower(us.plain) &&
      !layout.CanType(us.plain)) {
    add(press.modifiers, KeyName(us.plain));
  }
  return found;
}

std::optional<int> KeyCodeFor(const std::string& key,
                              const KeyboardLayout& layout) {
  if (const NamedKey* named = FindNamedKey(key)) {
    return named->key_code;
  }
  const char16_t character = Shortcut{kNoModifier, key}.Character();
  if (!character) {
    return std::nullopt;
  }
  auto find = [character](const KeyboardLayout& in) -> std::optional<int> {
    for (size_t i = 0; i < in.keys.size(); ++i) {
      if (in.keys[i].plain == character) {
        return static_cast<int>(i);
      }
    }
    for (size_t i = 0; i < in.keys.size(); ++i) {
      if (in.keys[i].shifted == character) {
        return static_cast<int>(i);
      }
    }
    return std::nullopt;
  };
  if (const std::optional<int> code = find(layout)) {
    return code;
  }
  return find(KeyboardLayout::Us());
}

std::vector<std::u16string> ShortcutCaps(const Shortcut& shortcut,
                                         const KeyboardLayout& layout) {
  std::vector<std::u16string> caps;
  for (const ModifierName& modifier : kModifiers) {
    if (shortcut.modifiers & modifier.modifier) {
      caps.emplace_back(modifier.symbol);
    }
  }
  if (const NamedKey* named = FindNamedKey(shortcut.key)) {
    caps.push_back(named->label.empty() ? Tr(u"Espace")
                                        : std::u16string(named->label));
    return caps;
  }
  char16_t character = shortcut.Character();
  // A key this keyboard doesn't have: what is written at its place.
  if (character && !layout.CanType(character)) {
    const std::optional<int> code =
        KeyCodeFor(shortcut.key, KeyboardLayout::Us());
    if (code && IsKeyCharacter(layout.keys[*code].plain) &&
        !IsForeignLetter(layout.keys[*code].plain)) {
      character = layout.keys[*code].plain;
    }
  }
  if (character) {
    caps.emplace_back(1, ToUpper(character));
  }
  return caps;
}

std::u16string ShortcutText(const Shortcut& shortcut,
                            const KeyboardLayout& layout) {
  return base::StrCat(ShortcutCaps(shortcut, layout));
}

bool EditsText(const Shortcut& shortcut) {
  if (shortcut.modifiers & kCommand) {
    return false;
  }
  if (shortcut.modifiers & kControl) {
    // The Emacs keys of every Mac text field.
    constexpr std::string_view kEmacsKeys = "abdefhklnoptvy";
    return !(shortcut.modifiers & kOption) && shortcut.key.size() == 1 &&
           kEmacsKeys.find(shortcut.key[0]) != std::string_view::npos;
  }
  return (shortcut.modifiers & kOption) && !shortcut.IsFunctionKey();
}

}  // namespace bro::shortcuts
