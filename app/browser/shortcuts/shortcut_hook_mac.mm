#include "bro/browser/shortcuts/shortcut_hook.h"

#import <AppKit/AppKit.h>
#include <Carbon/Carbon.h>

#include <optional>
#include <string_view>
#include <tuple>
#include <vector>

#include "base/no_destructor.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/sys_string_conversions.h"
#include "bro/browser/shortcuts/shortcut.h"
#include "bro/browser/shortcuts/shortcut_commands.h"
#include "bro/browser/shortcuts/shortcut_event_mac.h"
#include "bro/browser/shortcuts/shortcut_map.h"
#include "bro/browser/shortcuts/shortcut_service.h"
#include "chrome/app/chrome_command_ids.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/events/event_constants.h"
#include "ui/events/keycodes/keyboard_code_conversion_mac.h"

namespace bro::shortcuts {

namespace {

// An item of the main menu, as Chromium built it: before the File menu's
// ⌘W and ⇧⌘W items trade places (AppController's
// updateMenuItemKeyEquivalents).
struct MainMenuItem {
  NSMenuItem* __strong item;
  int command;
  NSString* __strong key;
  NSEventModifierFlags modifiers;
  NSString* __strong title;
  SEL action;
  BOOL hidden;
  // Bro set its shortcut.
  bool ours = false;
};

std::vector<MainMenuItem>& MenuItems() {
  static base::NoDestructor<std::vector<MainMenuItem>> items;
  return *items;
}

// The items of the menus Bro fills: theirs to keep, the command's id.
NSMapTable<NSMenuItem*, NSNumber*>* TrackedItems() {
  static NSMapTable<NSMenuItem*, NSNumber*>* const items =
      [NSMapTable weakToStrongObjectsMapTable];
  return items;
}

NSString* KeyEquivalentFor(const Shortcut& shortcut) {
  struct Equivalent {
    std::string_view name;
    unichar character;
  };
  static constexpr Equivalent kEquivalents[] = {
      {"left", NSLeftArrowFunctionKey},
      {"right", NSRightArrowFunctionKey},
      {"up", NSUpArrowFunctionKey},
      {"down", NSDownArrowFunctionKey},
      {"tab", NSTabCharacter},
      {"return", NSCarriageReturnCharacter},
      {"space", ' '},
      {"escape", 0x1B},
      {"backspace", NSBackspaceCharacter},
      {"delete", NSDeleteFunctionKey},
      {"home", NSHomeFunctionKey},
      {"end", NSEndFunctionKey},
      {"pageup", NSPageUpFunctionKey},
      {"pagedown", NSPageDownFunctionKey},
  };
  for (const Equivalent& equivalent : kEquivalents) {
    if (shortcut.key == equivalent.name) {
      return [NSString stringWithFormat:@"%C", equivalent.character];
    }
  }
  if (shortcut.IsFunctionKey()) {
    int number = 1;
    base::StringToInt(shortcut.key.substr(1), &number);
    return [NSString
        stringWithFormat:@"%C",
                         static_cast<unichar>(NSF1FunctionKey + number - 1)];
  }
  return base::SysUTF8ToNSString(shortcut.key);
}

void SetItemShortcut(NSMenuItem* item, const std::vector<Shortcut>& shortcuts) {
  if (shortcuts.empty()) {
    item.keyEquivalent = @"";
    item.keyEquivalentModifierMask = 0;
    return;
  }
  const Shortcut& shortcut = shortcuts.front();
  NSString* key = KeyEquivalentFor(shortcut);
  NSEventModifierFlags modifiers = 0;
  if (shortcut.modifiers & kControl) {
    modifiers |= NSEventModifierFlagControl;
  }
  if (shortcut.modifiers & kOption) {
    modifiers |= NSEventModifierFlagOption;
  }
  if (shortcut.modifiers & kCommand) {
    modifiers |= NSEventModifierFlagCommand;
  }
  if (shortcut.modifiers & kShift) {
    // For a letter, Shift is the capital (as Chromium's own items).
    NSString* upper = key.uppercaseString;
    if (!shortcut.IsNamedKey() && ![upper isEqualToString:key]) {
      key = upper;
    } else {
      modifiers |= NSEventModifierFlagShift;
    }
  }
  // The key is already the one written on the user's keyboard.
  item.allowsAutomaticKeyEquivalentLocalization = NO;
  item.allowsAutomaticKeyEquivalentMirroring = NO;
  item.keyEquivalent = key;
  item.keyEquivalentModifierMask = modifiers;
}

void AddMenuItems(NSMenu* menu) {
  for (NSMenuItem* item in menu.itemArray) {
    if (item.submenu) {
      AddMenuItems(item.submenu);
      continue;
    }
    if (item.separatorItem || item.tag <= 0 ||
        !FindCommand(static_cast<int>(item.tag))) {
      continue;
    }
    MenuItems().push_back({.item = item,
                           .command = static_cast<int>(item.tag),
                           .key = item.keyEquivalent,
                           .modifiers = item.keyEquivalentModifierMask,
                           .title = item.title,
                           .action = item.action,
                           .hidden = item.hidden});
  }
}

// AppKit looks the menus up by itself once Chromium declined the keys: the
// command's item keeps quiet for this event, its shortcut back right after.
void MuteMenuItem(int command) {
  for (const MainMenuItem& entry : MenuItems()) {
    NSMenuItem* item = entry.item;
    if (entry.command != command || item.keyEquivalent.length == 0) {
      continue;
    }
    item.keyEquivalent = @"";
    dispatch_async(dispatch_get_main_queue(), ^{
      UpdateMenus();
    });
  }
}

// Whether the cursor is in a text field: the first responder takes text (a
// page does only while one of its fields has the focus).
bool IsTyping() {
  NSResponder* responder = NSApp.keyWindow.firstResponder;
  if (![responder conformsToProtocol:@protocol(NSTextInputClient)] ||
      ![responder isKindOfClass:[NSView class]]) {
    return false;
  }
  return static_cast<NSView*>(responder).inputContext != nil;
}

}  // namespace

KeyPress KeyPressFromEvent(NSEvent* event) {
  KeyPress press;
  press.key_code = event.keyCode;
  const NSEventModifierFlags flags = event.modifierFlags;
  if (flags & NSEventModifierFlagControl) {
    press.modifiers |= kControl;
  }
  if (flags & NSEventModifierFlagOption) {
    press.modifiers |= kOption;
  }
  if (flags & NSEventModifierFlagShift) {
    press.modifiers |= kShift;
  }
  if (flags & NSEventModifierFlagCommand) {
    press.modifiers |= kCommand;
  }
  NSString* characters = event.charactersIgnoringModifiers;
  // A dead key ("^" on AZERTY) types nothing yet: the layout knows it.
  if (characters.length == 1) {
    press.typed = [characters characterAtIndex:0];
  }
  return press;
}

const KeyboardLayout& CurrentKeyboardLayout() {
  static KeyboardLayout layout;
  static bool current = false;
  static id observer = nil;
  if (!observer) {
    observer = [NSNotificationCenter.defaultCenter
        addObserverForName:
            NSTextInputContextKeyboardSelectionDidChangeNotification
                    object:nil
                     queue:nil
                usingBlock:^(NSNotification*) {
                  current = false;
                }];
  }
  if (!current) {
    current = true;
    layout = KeyboardLayout();
    // The keys that type, from kVK_ANSI_A to kVK_ANSI_Grave (Return, Tab and
    // Space are named keys).
    for (int code = 0; code <= kVK_ANSI_Grave; ++code) {
      if (code == kVK_Return || code == kVK_Tab || code == kVK_Space) {
        continue;
      }
      auto character = [code](int modifiers) -> char16_t {
        const UniChar typed = std::get<0>(ui::NsKeyCodeAndModifiersToCharacter(
            static_cast<unsigned short>(code), modifiers));
        return typed > 0x20 && typed != 0x7F && typed != 0xFFFD ? typed : 0;
      };
      layout.keys[code] = {character(0), character(NSEventModifierFlagShift)};
    }
  }
  return layout;
}

void UpdateMenus() {
  const ShortcutMap& map = ShortcutService::Get().map();
  // ⌘W and ⇧⌘W go together: their items trade places with the window, until
  // one of them has another shortcut (Chromium then leaves them alone).
  const bool close_changed =
      map.IsChanged(IDC_CLOSE_TAB) || map.IsChanged(IDC_CLOSE_WINDOW);
  auto is_close = [](const MainMenuItem& entry) {
    return entry.command == IDC_CLOSE_TAB || entry.command == IDC_CLOSE_WINDOW;
  };
  auto is_ours = [&](const MainMenuItem& entry) {
    return map.IsChanged(entry.command) || (close_changed && is_close(entry)) ||
           // A menu's shortcut Bro replaces with nothing.
           (entry.key.length > 0 && map.For(entry.command).empty());
  };
  // Freed first: AppKit doesn't give an item the keys another still has.
  for (const MainMenuItem& entry : MenuItems()) {
    if (entry.ours || is_ours(entry)) {
      entry.item.keyEquivalent = @"";
    }
  }
  for (MainMenuItem& entry : MenuItems()) {
    NSMenuItem* item = entry.item;
    const bool ours = is_ours(entry);
    if (!ours && !entry.ours) {
      // As built, a muted one (MuteMenuItem) included.
      if (item.keyEquivalent.length == 0 && entry.key.length > 0) {
        item.keyEquivalent = entry.key;
        item.keyEquivalentModifierMask = entry.modifiers;
      }
      continue;
    }
    if (is_close(entry)) {
      item.title = entry.title;
      item.action = entry.action;
      item.tag = entry.command;
      item.hidden = entry.hidden;
    }
    if (ours) {
      SetItemShortcut(item, map.For(entry.command));
    } else {
      item.allowsAutomaticKeyEquivalentLocalization = YES;
      item.allowsAutomaticKeyEquivalentMirroring = YES;
      item.keyEquivalent = entry.key;
      item.keyEquivalentModifierMask = entry.modifiers;
    }
    entry.ours = ours;
  }
  for (NSMenuItem* item in TrackedItems()) {
    SetItemShortcut(item, map.For([TrackedItems() objectForKey:item].intValue));
  }
}

std::optional<bool> ChangedAccelerator(int command_id,
                                       ui::Accelerator* accelerator) {
  const ShortcutMap& map = ShortcutService::Get().map();
  if (!map.IsChanged(command_id)) {
    return std::nullopt;
  }
  const std::vector<Shortcut>& shortcuts = map.For(command_id);
  if (shortcuts.empty()) {
    return false;
  }
  const Shortcut& shortcut = shortcuts.front();
  // ui::Accelerator names the keys of an American keyboard: by character,
  // else by place.
  ui::KeyboardCode key = ui::VKEY_UNKNOWN;
  if (const std::optional<int> us =
          KeyCodeFor(shortcut.key, KeyboardLayout::Us())) {
    key = ui::KeyboardCodeFromKeyCode(static_cast<unsigned short>(*us));
  } else if (const std::optional<int> here =
                 KeyCodeFor(shortcut.key, CurrentKeyboardLayout())) {
    key = ui::KeyboardCodeFromKeyCode(static_cast<unsigned short>(*here));
  }
  if (key == ui::VKEY_UNKNOWN) {
    return false;
  }
  int modifiers = ui::EF_NONE;
  if (shortcut.modifiers & kControl) {
    modifiers |= ui::EF_CONTROL_DOWN;
  }
  if (shortcut.modifiers & kOption) {
    modifiers |= ui::EF_ALT_DOWN;
  }
  if (shortcut.modifiers & kShift) {
    modifiers |= ui::EF_SHIFT_DOWN;
  }
  if (shortcut.modifiers & kCommand) {
    modifiers |= ui::EF_COMMAND_DOWN;
  }
  *accelerator = ui::Accelerator(key, modifiers);
  return true;
}

bool IsInCatalog(int command_id) {
  return FindCommand(command_id) != nullptr;
}

bool AllowsDelayed(int command_id) {
  for (const Shortcut& shortcut :
       ShortcutService::Get().map().For(command_id)) {
    if (IsDelayedShortcut(shortcut)) {
      return true;
    }
  }
  return false;
}

std::optional<int> CommandForEvent(NSEvent* event, int menu_command) {
  ShortcutService& service = ShortcutService::Get();
  if (service.recording()) {
    return -1;
  }
  const KeyDecision decision = DecideKey(
      service.map(),
      Candidates(KeyPressFromEvent(event), CurrentKeyboardLayout()),
      menu_command, IsTyping());
  switch (decision.kind) {
    case KeyDecision::Kind::kChromium:
      return std::nullopt;
    case KeyDecision::Kind::kNothing:
      MuteMenuItem(decision.command);
      return -1;
    case KeyDecision::Kind::kRun:
      break;
  }
  // Greyed in its menu: nothing to do now.
  for (const MainMenuItem& entry : MenuItems()) {
    if (entry.command == decision.command && !entry.item.hidden) {
      [entry.item.menu update];
      if (!entry.item.enabled) {
        return -1;
      }
      break;
    }
  }
  return decision.command;
}

void SetMainMenu(NSMenu* menu) {
  MenuItems().clear();
  AddMenuItems(menu);
  UpdateMenus();
}

void TrackMenuItem(NSMenuItem* item, int command_id) {
  [TrackedItems() setObject:@(command_id) forKey:item];
  SetItemShortcut(item, ShortcutService::Get().map().For(command_id));
}

}  // namespace bro::shortcuts
