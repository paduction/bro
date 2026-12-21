#ifndef BRO_BROWSER_BRO_STARTUP_DEFAULTS_H_
#define BRO_BROWSER_BRO_STARTUP_DEFAULTS_H_

#include <vector>

#include "base/feature_list.h"

namespace base {
class CommandLine;
}

namespace bro {

// Switch that restores Chromium's component updater, which Bro disables by
// default (it phones home to Google every few hours).
inline constexpr char kEnableComponentUpdate[] = "bro-enable-component-update";

// Applies Bro's privacy and lightness defaults in the browser process, before
// field trials are set up: appends default switches to `command_line` and
// adds to `feature_overrides`. Explicit command-line flags still win.
void ApplyStartupDefaults(
    base::CommandLine& command_line,
    std::vector<base::FeatureList::FeatureOverrideInfo>& feature_overrides);

}  // namespace bro

#endif  // BRO_BROWSER_BRO_STARTUP_DEFAULTS_H_
