#ifndef BRO_BROWSER_SHORTCUTS_SHORTCUT_H_
#define BRO_BROWSER_SHORTCUTS_SHORTCUT_H_

#include <array>
#include <compare>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// A keyboard shortcut, and how a key press is compared with one. Pure: no
// AppKit, so that the rules (an AZERTY keyboard's digits, its punctuation)
// are tested without a keyboard.
namespace bro::shortcuts {

enum Modifier : int {
  kNoModifier = 0,
  kControl = 1 << 0,
  kOption = 1 << 1,
  kShift = 1 << 2,
  kCommand = 1 << 3,
};

// Modifiers and a key. The key is what is written on it, in lower case and
// without Shift ("a", "1", "é", "["), or a name ("left", "tab", "f5"…). A
// digit is always the digit, also where typing it needs Shift (AZERTY).
struct Shortcut {
  int modifiers = kNoModifier;
  std::string key;

  bool IsFunctionKey() const;  // F1 to F19.
  bool IsNamedKey() const;     // "left", "f5"…, not a character.
  // The key's character; 0 for a named key.
  char16_t Character() const;

  friend auto operator<=>(const Shortcut&, const Shortcut&) = default;
  friend bool operator==(const Shortcut&, const Shortcut&) = default;
};

// "ctrl+alt+shift+cmd+k", how the preferences and the catalog write one;
// the "+" key is "plus" ("cmd+plus"). std::nullopt when it isn't one.
std::optional<Shortcut> ParseShortcut(std::string_view text);
std::string SerializeShortcut(const Shortcut& shortcut);
// The same from an extension's command in the preferences
// ("mac:Command+Shift+Y", "mac:Alt+Comma").
std::optional<Shortcut> ParseExtensionShortcut(std::string_view text);

// What each key types, alone and with Shift, by macOS's virtual key code
// (the key's place, named after the American keyboard).
struct KeyboardLayout {
  struct Key {
    char16_t plain = 0;
    char16_t shifted = 0;
  };
  std::array<Key, 128> keys = {};

  // Whether a key types `character`, alone or with Shift.
  bool CanType(char16_t character) const;

  static const KeyboardLayout& Us();
};

struct KeyPress {
  int key_code = 0;
  int modifiers = kNoModifier;
  // AppKit's charactersIgnoringModifiers (Shift counts); 0 if unknown.
  char16_t typed = 0;
};

// The shortcuts `press` stands for, the best first: the key as written on
// the keyboard (what is recorded), then the character typed with Shift (⌘+
// and ⌘? need Shift on some keyboards), then, for a character this keyboard
// can't type ("[" on AZERTY), the key at its place on an American one.
std::vector<Shortcut> Candidates(const KeyPress& press,
                                 const KeyboardLayout& layout);

// The virtual key code of `key` on `layout`.
std::optional<int> KeyCodeFor(const std::string& key,
                              const KeyboardLayout& layout);

// As macOS's menus: {"⌃", "⇧", "F"}, and "⌃⇧F". The key as written on the
// keyboard of `layout`.
std::vector<std::u16string> ShortcutCaps(const Shortcut& shortcut,
                                         const KeyboardLayout& layout);
std::u16string ShortcutText(const Shortcut& shortcut,
                            const KeyboardLayout& layout);

// Whether these keys edit text in a Mac text field: ⌃D deletes the next
// character, ⌥ types "é" or "∂". They do nothing else while typing.
bool EditsText(const Shortcut& shortcut);

}  // namespace bro::shortcuts

#endif  // BRO_BROWSER_SHORTCUTS_SHORTCUT_H_
