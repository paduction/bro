#include "bro/browser/ui/appearance.h"

#import <AppKit/AppKit.h>

#include "bro/browser/spaces/spaces_prefs.h"
#include "components/prefs/pref_service.h"

namespace bro {

Appearance ChosenAppearance(const PrefService* prefs) {
  switch (prefs->GetInteger(spaces::kAppearancePref)) {
    case 1:
      return Appearance::kLight;
    case 2:
      return Appearance::kDark;
    default:
      return Appearance::kSystem;
  }
}

void SetAppearance(PrefService* prefs, Appearance appearance) {
  prefs->SetInteger(spaces::kAppearancePref, static_cast<int>(appearance));
  ApplyAppearance(prefs);
}

void ApplyAppearance(const PrefService* prefs) {
  const Appearance appearance = ChosenAppearance(prefs);
  NSAppearance* chosen = nil;
  if (appearance != Appearance::kSystem) {
    chosen = [NSAppearance appearanceNamed:appearance == Appearance::kDark
                                               ? NSAppearanceNameDarkAqua
                                               : NSAppearanceNameAqua];
  }
  // Chromium watches NSApp.effectiveAppearance (os_settings_provider_mac.mm).
  if (NSApp.appearance != chosen) {
    NSApp.appearance = chosen;
  }
}

}  // namespace bro
