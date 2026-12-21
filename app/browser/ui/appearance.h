#ifndef BRO_BROWSER_UI_APPEARANCE_H_
#define BRO_BROWSER_UI_APPEARANCE_H_

class PrefService;

namespace bro {

// Light or dark (Réglages de Bro › Apparence): as macOS unless chosen. The
// whole app follows, its windows and menus as the pages that have both.
enum class Appearance {
  kSystem = 0,
  kLight = 1,
  kDark = 2,
};

Appearance ChosenAppearance(const PrefService* prefs);
// The choice, kept (spaces::kAppearancePref) and applied.
void SetAppearance(PrefService* prefs, Appearance appearance);
// At launch.
void ApplyAppearance(const PrefService* prefs);

}  // namespace bro

#endif  // BRO_BROWSER_UI_APPEARANCE_H_
