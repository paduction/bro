#ifndef BRO_BROWSER_UI_APP_ICON_H_
#define BRO_BROWSER_UI_APP_ICON_H_

#include <string>
#include <string_view>

#include "base/containers/span.h"
#include "ui/gfx/image/image_skia.h"

class PrefService;

namespace bro {

// The icons one can choose for Bro, in the Dock and in ⌘-Tab (Réglages de
// Bro › Général). Their drawings: app/branding/icons and the Figma file,
// "Logo/Icône au choix"; their images: app/dock_tile/icons, in the bundle's
// PlugIns/BroDockTile.plugin, which shows the choice in the Dock while Bro is
// closed. The app's file keeps the classic icon: changing it would break the
// signature.
struct AppIcon {
  // Its image's name; empty: the classic icon, the app's own.
  const char* id;
  // French, for Tr().
  const char16_t* name;
  // Unlocked once someone the user invited installed Bro (invites.h).
  bool invite = false;
};

base::span<const AppIcon> AppIcons();

// The icon's picture, `size` DIP wide.
gfx::ImageSkia AppIconImage(std::string_view id, int size);

// The choice (spaces::kAppIconPref), at launch then on each change.
std::string ChosenAppIcon(const PrefService* prefs);
void SetAppIcon(PrefService* prefs, std::string_view id);
void ApplyAppIcon(const PrefService* prefs);

}  // namespace bro

#endif  // BRO_BROWSER_UI_APP_ICON_H_
