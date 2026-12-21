#ifndef BRO_BROWSER_WEBKIT_WEBKIT_HOOK_H_
#define BRO_BROWSER_WEBKIT_WEBKIT_HOOK_H_

namespace content {
class NavigationThrottleRegistry;
class WebContents;
}

namespace bro::webkit {

// A tab going to a site of webkit_sites.h, or one the user chose
// (webkit_choices.h), by a link, a redirect, its address or a restored
// session, opens it with macOS's engine (webkit_page.h): its own page stays
// empty, at the site's address.
void MaybeAddWebKitThrottle(content::NavigationThrottleRegistry& registry);

// Opens `contents`' page again, in the engine its site has now (after the
// user chose one).
void OpenAgain(content::WebContents* contents);

}  // namespace bro::webkit

#endif  // BRO_BROWSER_WEBKIT_WEBKIT_HOOK_H_
