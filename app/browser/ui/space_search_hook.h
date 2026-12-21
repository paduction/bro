#ifndef BRO_BROWSER_UI_SPACE_SEARCH_HOOK_H_
#define BRO_BROWSER_UI_SPACE_SEARCH_HOOK_H_

#include <optional>

#include "base/functional/callback.h"
#include "url/gurl.h"

namespace content {
class NavigationThrottleRegistry;
class WebContents;
}  // namespace content

// A Space's own search engine (its menu › Moteur de recherche) for the
// searches made outside the command bar: the address field (⌘L) and a page's
// menu (« Rechercher … »), which Chromium sends to the default engine.
// Dependency-light: Chromium's navigation throttles call it.
namespace bro {

// The search `url` (made with the default engine) made with the engine of
// the Space of the tab `contents` is in: an empty URL when it stays as it is,
// nullopt when `contents` is in no tab yet (a tab being opened).
using SpaceSearchRewriter = base::RepeatingCallback<std::optional<GURL>(
    content::WebContents* contents,
    const GURL& url)>;

// Set once, by the first Bro window.
void SetSpaceSearchRewriter(SpaceSearchRewriter rewriter);

// For a search the browser starts in a tab's page (not one of its links, nor
// a page brought back).
void MaybeAddSpaceSearchThrottle(content::NavigationThrottleRegistry& registry);

}  // namespace bro

#endif  // BRO_BROWSER_UI_SPACE_SEARCH_HOOK_H_
