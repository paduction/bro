#include "bro/browser/shortcuts/shortcuts_prefs.h"

#include "components/pref_registry/pref_registry_syncable.h"

namespace bro::shortcuts {

void RegisterShortcutsPrefs(user_prefs::PrefRegistrySyncable* registry) {
  registry->RegisterDictionaryPref(kShortcutsPref);
}

}  // namespace bro::shortcuts
