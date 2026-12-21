#include "bro/browser/shortcuts/shortcut_map.h"

#include <algorithm>
#include <string>
#include <utility>

#include "base/no_destructor.h"
#include "bro/browser/shortcuts/shortcut_commands.h"

namespace bro::shortcuts {

namespace {

constexpr int kVersion = 1;
// A command has few shortcuts: a longer list is a damaged one.
constexpr size_t kMostPerCommand = 4;

bool HasAny(base::span<const Shortcut> in, base::span<const Shortcut> of) {
  return std::ranges::any_of(of, [&in](const Shortcut& shortcut) {
    return std::ranges::find(in, shortcut) != in.end();
  });
}

}  // namespace

ShortcutMap::ShortcutMap() = default;
ShortcutMap::ShortcutMap(const ShortcutMap&) = default;
ShortcutMap& ShortcutMap::operator=(const ShortcutMap&) = default;
ShortcutMap::~ShortcutMap() = default;

const std::vector<Shortcut>& ShortcutMap::For(int command) const {
  if (const auto it = changed_.find(command); it != changed_.end()) {
    return it->second;
  }
  if (const Command* found = FindCommand(command)) {
    return found->defaults;
  }
  static const base::NoDestructor<std::vector<Shortcut>> none;
  return *none;
}

bool ShortcutMap::IsChanged(int command) const {
  return changed_.contains(command);
}

std::optional<ShortcutMap::Found> ShortcutMap::Find(
    base::span<const Shortcut> candidates,
    int except) const {
  // The best candidate first, whatever the command.
  for (const Shortcut& candidate : candidates) {
    for (const Command& command : Commands()) {
      if (command.id == except) {
        continue;
      }
      const std::vector<Shortcut>& shortcuts = For(command.id);
      if (std::ranges::find(shortcuts, candidate) != shortcuts.end()) {
        return Found{command.id, candidate};
      }
    }
  }
  return std::nullopt;
}

std::optional<int> ShortcutMap::ResetConflict(int command) const {
  const Command* own = FindCommand(command);
  const std::optional<Found> found =
      own ? Find(own->defaults, command) : std::nullopt;
  return found ? std::optional<int>(found->command) : std::nullopt;
}

void ShortcutMap::Set(int command,
                      const Shortcut& shortcut,
                      base::span<const Shortcut> candidates) {
  if (!FindCommand(command)) {
    return;
  }
  TakeFromOthers(command, base::span_from_ref(shortcut));
  TakeFromOthers(command, candidates);
  Change(command, {shortcut});
}

void ShortcutMap::Remove(int command) {
  if (FindCommand(command)) {
    Change(command, {});
  }
}

void ShortcutMap::Reset(int command) {
  if (const Command* found = FindCommand(command)) {
    TakeFromOthers(command, found->defaults);
    changed_.erase(command);
  }
}

void ShortcutMap::Change(int command, std::vector<Shortcut> shortcuts) {
  if (shortcuts == FindCommand(command)->defaults) {
    changed_.erase(command);
  } else {
    changed_[command] = std::move(shortcuts);
  }
}

void ShortcutMap::TakeFromOthers(int command,
                                 base::span<const Shortcut> shortcuts) {
  for (const Command& other : Commands()) {
    if (other.id == command || !HasAny(For(other.id), shortcuts)) {
      continue;
    }
    std::vector<Shortcut> left = For(other.id);
    std::erase_if(left, [&shortcuts](const Shortcut& shortcut) {
      return std::ranges::find(shortcuts, shortcut) != shortcuts.end();
    });
    Change(other.id, std::move(left));
  }
}

base::DictValue ShortcutMap::ToValue() const {
  base::DictValue commands;
  for (const auto& [id, shortcuts] : changed_) {
    base::ListValue list;
    for (const Shortcut& shortcut : shortcuts) {
      list.Append(SerializeShortcut(shortcut));
    }
    commands.Set(FindCommand(id)->name, std::move(list));
  }
  if (commands.empty()) {
    return {};
  }
  return base::DictValue()
      .Set("version", kVersion)
      .Set("commands", std::move(commands));
}

// static
ShortcutMap ShortcutMap::FromValue(const base::DictValue& value) {
  ShortcutMap map;
  const base::DictValue* commands = value.FindDict("commands");
  if (value.FindInt("version") != kVersion || !commands) {
    return map;
  }
  // The user's choices: read whole before the others lose them, so that the
  // order of the commands doesn't matter.
  std::map<int, std::vector<Shortcut>> read;
  std::vector<Shortcut> taken;
  for (const auto [name, entry] : *commands) {
    const Command* command = FindCommandByName(name);
    const base::ListValue* list = entry.GetIfList();
    if (!command || !list || list->size() > kMostPerCommand) {
      continue;
    }
    std::vector<Shortcut> shortcuts;
    for (const base::Value& item : *list) {
      const std::optional<Shortcut> shortcut =
          item.is_string() ? ParseShortcut(item.GetString()) : std::nullopt;
      // A command keeps its own whatever the rules say (⌘← goes back).
      if (!shortcut ||
          (CheckShortcut(*shortcut).problem != Problem::kNone &&
           std::ranges::find(command->defaults, *shortcut) ==
               command->defaults.end()) ||
          std::ranges::find(taken, *shortcut) != taken.end()) {
        continue;
      }
      taken.push_back(*shortcut);
      shortcuts.push_back(*shortcut);
    }
    // Empty on purpose (removed), not because nothing in it was right.
    if (shortcuts.empty() && !list->empty()) {
      continue;
    }
    read[command->id] = std::move(shortcuts);
  }
  for (auto& [id, shortcuts] : read) {
    map.Change(id, std::move(shortcuts));
  }
  // Taken from the commands that still have them by default: the user's
  // choice wins, also over a shortcut a new version of Bro brings.
  for (const Command& command : Commands()) {
    if (map.changed_.contains(command.id) ||
        !HasAny(command.defaults, taken)) {
      continue;
    }
    std::vector<Shortcut> left = command.defaults;
    std::erase_if(left, [&](const Shortcut& shortcut) {
      return map.Find(base::span_from_ref(shortcut), command.id).has_value();
    });
    map.Change(command.id, std::move(left));
  }
  return map;
}

KeyDecision DecideKey(const ShortcutMap& map,
                      base::span<const Shortcut> candidates,
                      int menu_command,
                      bool typing) {
  using Kind = KeyDecision::Kind;
  const std::optional<ShortcutMap::Found> found = map.Find(candidates);
  if (!found || IsDelayedShortcut(found->shortcut)) {
    return {Kind::kChromium};
  }
  const Command& command = *FindCommand(found->command);
  const bool changed = map.IsChanged(command.id);
  // Bro's own shortcuts are chosen (⌃⇧F works in a field); the user's may be
  // any key, one that edits text included.
  if (typing && (command.not_while_typing ||
                 (changed && EditsText(found->shortcut)))) {
    return {Kind::kNothing, command.id};
  }
  if (menu_command == command.id) {
    return {Kind::kChromium};
  }
  if (!changed &&
      (menu_command > 0 ||
       (command.in_menu && found->shortcut == command.defaults.front()))) {
    return {Kind::kChromium};
  }
  return {Kind::kRun, command.id};
}

}  // namespace bro::shortcuts
