#include "bro/browser/ui/color/bro_color_mixer.h"

#include "bro/browser/ui/bro_design_tokens.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "ui/color/color_mixer.h"
#include "ui/color/color_provider.h"
#include "ui/color/color_provider_key.h"
#include "ui/color/color_recipe.h"

namespace bro {

void AddBroColorMixer(ui::ColorProvider* provider,
                      const ui::ColorProviderKey& key) {
  const bool dark = key.color_mode == ui::ColorProviderKey::ColorMode::kDark;
  ui::ColorMixer& mixer = provider->AddMixer();

  // Address field: a translucent fill on the sidebar material, a step darker
  // on hover. Focused, it turns into the omnibox popup color (unchanged).
  mixer[kColorLocationBarBackground] = {dark ? tokens::kHoverDark
                                             : tokens::kHoverLight};
  mixer[kColorLocationBarBackgroundHovered] = {
      dark ? tokens::kHoverStrongDark : tokens::kHoverStrongLight};
  // No round chip behind the site icon (the design shows the text alone);
  // the red "Dangerous" chip keeps its own color.
  mixer[kColorOmniboxIconBackground] = {SK_ColorTRANSPARENT};
  // The page's domain in the secondary text color (design: --fg2).
  mixer[kColorOmniboxText] = {dark ? tokens::kTextSecondaryDark
                                   : tokens::kTextSecondaryLight};
}

}  // namespace bro
