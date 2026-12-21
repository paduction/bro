#include "bro/browser/shortcuts/shortcut_service.h"

#include <utility>

#include "base/strings/strcat.h"
#include "bro/browser/shortcuts/shortcut_hook.h"
#include "bro/browser/shortcuts/shortcuts_prefs.h"
#include "build/build_config.h"
#include "components/prefs/pref_service.h"

namespace bro::shortcuts {

// static
ShortcutService& ShortcutService::Get() {
  static base::NoDestructor<ShortcutService> service;
  return *service;
}

ShortcutService::ShortcutService() = default;
ShortcutService::~ShortcutService() = default;

void ShortcutService::Load(PrefService* prefs) {
  ShortcutMap map = ShortcutMap::FromValue(prefs->GetDict(kShortcutsPref));
  if (map == map_) {
    return;
  }
  map_ = std::move(map);
  UpdateMenus();
  on_changed_.Notify();
}

void ShortcutService::Change(PrefService* prefs, ShortcutMap map) {
  if (map == map_) {
    return;
  }
  map_ = std::move(map);
  if (map_.HasChanges()) {
    prefs->SetDict(kShortcutsPref, map_.ToValue());
  } else {
    prefs->ClearPref(kShortcutsPref);
  }
  UpdateMenus();
  on_changed_.Notify();
}

base::CallbackListSubscription ShortcutService::RegisterOnChanged(
    base::RepeatingClosure run) {
  return on_changed_.Add(std::move(run));
}

void ShortcutService::SetRecording(bool recording) {
  if (recording == recording_) {
    return;
  }
  recording_ = recording;
  on_changed_.Notify();
}

std::u16string ShortcutLabel(int command) {
  return base::StrCat(ShortcutKeyCaps(command));
}

std::vector<std::u16string> ShortcutKeyCaps(int command) {
  const std::vector<Shortcut>& shortcuts =
      ShortcutService::Get().map().For(command);
  if (shortcuts.empty()) {
    return {};
  }
  return ShortcutCaps(shortcuts.front(), CurrentKeyboardLayout());
}

std::u16string WithShortcut(const std::u16string& text, int command) {
  const std::u16string label = ShortcutLabel(command);
  return label.empty() ? text : base::StrCat({text, u" (", label, u")"});
}

#if !BUILDFLAG(IS_MAC)
void UpdateMenus() {}
const KeyboardLayout& CurrentKeyboardLayout() {
  return KeyboardLayout::Us();
}
#endif

}  // namespace bro::shortcuts
