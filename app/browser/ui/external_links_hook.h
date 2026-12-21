#ifndef BRO_BROWSER_UI_EXTERNAL_LINKS_HOOK_H_
#define BRO_BROWSER_UI_EXTERNAL_LINKS_HOOK_H_

#include <string>
#include <vector>

#include "base/functional/callback.h"

class GURL;

namespace bro {

// The app a link comes from, when macOS says.
struct ExternalLinkSource {
  std::string bundle_id;
  std::string app_name;
};

// Bro's router of links opened from other apps (little_bro.h): true when it
// took them.
using ExternalLinksHandler =
    base::RepeatingCallback<bool(const std::vector<GURL>& urls,
                                 const ExternalLinkSource& source)>;
void SetExternalLinksHandler(ExternalLinksHandler handler);

// Chromium's app controller, for the links macOS asks it to open (another
// app's, the Dock's...): true when Bro took them, else Chromium opens them
// as usual. Dependency-light on purpose.
bool MaybeHandleExternalLinks(const std::vector<GURL>& urls);

// The app that sent the Apple event being handled (macOS), or empty.
ExternalLinkSource CurrentExternalLinkSource();

}  // namespace bro

#endif  // BRO_BROWSER_UI_EXTERNAL_LINKS_HOOK_H_
