#ifndef BRO_BROWSER_UI_LOOKOUT_HOOK_H_
#define BRO_BROWSER_UI_LOOKOUT_HOOK_H_

#include "base/functional/callback.h"

class BrowserWindowInterface;

namespace content {
struct OpenURLParams;
class WebContents;
}  // namespace content

// Lookout (like Firn's): a link glanced at before keeping it. In a Bro
// window, ⇧-clicking a link (Chromium: a new window) shows it in a preview
// over the page instead (lookout.h). Dependency-light: Chromium's browser
// web contents delegate calls it.
namespace bro {

// Shows `params` in the window's preview; returns whether it did.
using LookoutHandler =
    base::RepeatingCallback<bool(content::WebContents* source,
                                 const content::OpenURLParams& params)>;

// One handler per window; a null callback removes it.
void SetLookoutHandler(BrowserWindowInterface* window, LookoutHandler handler);

// Whether the window's preview took the navigation: a link the user
// ⇧-clicked in a page (a new window, with a gesture, from the renderer), to
// a web page; or one opening a new tab from a favorite's or a pinned site's
// tab to another site (kPinnedLinksLookoutPref).
bool MaybeOpenInLookout(BrowserWindowInterface* window,
                        content::WebContents* source,
                        const content::OpenURLParams& params);

}  // namespace bro

#endif  // BRO_BROWSER_UI_LOOKOUT_HOOK_H_
