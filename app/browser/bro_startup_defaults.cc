#include "bro/browser/bro_startup_defaults.h"

#include "base/base_switches.h"
#include "base/command_line.h"
#include "base/strings/strcat.h"
#include "build/build_config.h"
#include "chrome/common/chrome_switches.h"
#include "components/network_time/network_time_tracker.h"
#include "content/public/common/content_features.h"
#include "extensions/common/extension_features.h"
#include "ui/base/ui_base_features.h"

namespace bro {

void ApplyStartupDefaults(
    base::CommandLine& command_line,
    std::vector<base::FeatureList::FeatureOverrideInfo>& feature_overrides) {
  // Component updates come from update.googleapis.com / edgedl.me.gvt1.com.
  // TODO(bro): serve CRLSet and Widevine from our own update server (phase 5).
  if (!command_line.HasSwitch(kEnableComponentUpdate)) {
    command_line.AppendSwitch(switches::kDisableComponentUpdate);
  }

  for (const base::Feature* feature : {
           // Contacts Google: clock sync with clients2.google.com/time.
           &network_time::kNetworkTimeServiceQuerying,
           // Lightness: native toolbar buttons and location bar instead of
           // WebUI ones (one renderer process less per window). Bro's sidebar
           // also needs the native views to host them.
           &features::kInitialWebUI,
           // Lightness (docs/PHASE4.md, 4.5): measured on one blank tab,
           // 342 Mo and 9 processes before, 183 Mo and 5 after.
           // A renderer kept ready for the next site, at all times (≈ 40 Mo,
           // two processes). Bro warms one up only when the command bar,
           // where new tabs start, opens.
           &features::kSpareRendererForSitePerProcess,
           // The "Contextual Tasks" component extension (AI side panel),
           // a service worker running from start-up.
           &extensions_features::kApiContextualTasksPrivate,
#if BUILDFLAG(IS_MAC)
           // A new window stays at opacity 0 until a compositor frame of its
           // exact size arrives. Bro's window never got one: macOS then sees
           // it as occluded, pages are "hidden" and start-up only ends on the
           // 3 min failsafe (delaying the ad blocker's rules). The older
           // CATransaction sync shows the window at once.
           &features::kAlphaInsteadOfCATransaction,
#endif
       }) {
    feature_overrides.emplace_back(
        *feature, base::FeatureList::OVERRIDE_DISABLE_FEATURE);
  }

  // Features of targets above this one in Chromium's graph: by name (a
  // renamed feature would be ignored: check them when moving to a new
  // Chromium, see docs/PHASE4.md).
  std::string disabled =
      command_line.GetSwitchValueASCII(switches::kDisableFeatures);
  for (const char* name : {
           // The omnibox popup as a WebUI page, and its AI Mode variant: two
           // renderers preloaded per window (≈ 80 Mo). Bro searches from its
           // command bar; the location bar falls back to the native popup.
           "WebUIOmniboxPopup",
           "WebUIOmniboxAimPopup",
           // Prerenders the search engine's page ahead of a search: a hidden
           // page, and a request to the search engine nobody asked for.
           "Prewarm",
           // Two fingers sideways over the vertical tab strip cycle the
           // focused tab group (Chromium 157, on with the field trial
           // testing config): it takes the swipe that switches Spaces.
           "TabGroupsFocusing",
       }) {
    disabled = disabled.empty() ? name : base::StrCat({disabled, ",", name});
  }
  command_line.AppendSwitchASCII(switches::kDisableFeatures, disabled);

  for (const base::Feature* feature : {
           // Native translucent material for the sidebar (macOS 26+), as the
           // design system asks; without it the web zone sits on flat gray.
           &features::kGlassFrame,
       }) {
    feature_overrides.emplace_back(*feature,
                                   base::FeatureList::OVERRIDE_ENABLE_FEATURE);
  }
}

}  // namespace bro
