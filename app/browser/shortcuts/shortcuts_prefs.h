#ifndef BRO_BROWSER_SHORTCUTS_SHORTCUTS_PREFS_H_
#define BRO_BROWSER_SHORTCUTS_SHORTCUTS_PREFS_H_

namespace user_prefs {
class PrefRegistrySyncable;
}

namespace bro::shortcuts {

// The user's shortcuts (ShortcutMap::ToValue), in the profile, on this Mac
// only: not synced.
inline constexpr char kShortcutsPref[] = "bro.shortcuts";

void RegisterShortcutsPrefs(user_prefs::PrefRegistrySyncable* registry);

}  // namespace bro::shortcuts

#endif  // BRO_BROWSER_SHORTCUTS_SHORTCUTS_PREFS_H_
