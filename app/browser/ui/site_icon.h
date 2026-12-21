#ifndef BRO_BROWSER_UI_SITE_ICON_H_
#define BRO_BROWSER_UI_SITE_ICON_H_

#include "base/functional/callback_forward.h"
#include "ui/base/models/image_model.h"

class GURL;
class Profile;

namespace content {
class WebContents;
}

namespace base {
class CancelableTaskTracker;
}

namespace bro {

// The icon of a site that is not open (a pinned site, a favorite), from the
// favicon database: the page's, else one of another page of its site (an
// import puts there the icons other browsers had). `done` gets an empty
// image when there is none.
void FetchSiteIcon(Profile* profile,
                   const GURL& url,
                   base::OnceCallback<void(ui::ImageModel)> done,
                   base::CancelableTaskTracker* tracker);

// The same site, "www." or not (apple.com opens on www.apple.com).
bool IsSameSite(const GURL& a, const GURL& b);

// The site's own icon (its /favicon.ico), the same whatever its pages draw
// in their tab: Gmail's or WhatsApp's carry their unread count, which Bro
// leaves out. Empty until fetched (once per site, without cookies), or when
// the site has none: the page's icon then. `ready` runs when it arrives.
ui::ImageModel StableSiteIcon(Profile* profile,
                              const GURL& url,
                              base::OnceClosure ready);

// A large icon of the site, for the favorites' tiles (80 px on a Retina
// screen for the large one, where a favicon blurs): the largest its pages
// declare (YouTube's is 144 px, its /favicon.ico 16), downloaded through
// `contents`, a tab of the site, once it has their list. Kept on disk, so
// it is there next time without a tab. Empty until then, or when the site
// has none of 64 px or more; `ready` runs when it arrives.
ui::ImageModel LargeSiteIcon(Profile* profile,
                             const GURL& url,
                             content::WebContents* contents,
                             base::OnceClosure ready);

}  // namespace bro

#endif  // BRO_BROWSER_UI_SITE_ICON_H_
