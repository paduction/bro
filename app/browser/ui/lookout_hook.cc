#include "bro/browser/ui/lookout_hook.h"

#include "base/containers/flat_map.h"
#include "base/no_destructor.h"
#include "content/public/browser/page_navigator.h"
#include "ui/base/window_open_disposition.h"
#include "url/gurl.h"

namespace bro {

namespace {

base::flat_map<BrowserWindowInterface*, LookoutHandler>& Handlers() {
  static base::NoDestructor<
      base::flat_map<BrowserWindowInterface*, LookoutHandler>>
      handlers;
  return *handlers;
}

}  // namespace

void SetLookoutHandler(BrowserWindowInterface* window,
                       LookoutHandler handler) {
  if (handler) {
    Handlers()[window] = std::move(handler);
  } else {
    Handlers().erase(window);
  }
}

bool MaybeOpenInLookout(BrowserWindowInterface* window,
                        content::WebContents* source,
                        const content::OpenURLParams& params) {
  // ⇧-click (a new window), or a link opening a new tab: Lookout decides
  // for the latter (from a favorite or a pinned site, to another site).
  if (!source ||
      (params.disposition != WindowOpenDisposition::kNewWindow &&
       params.disposition != WindowOpenDisposition::kNewForegroundTab) ||
      !params.user_gesture || !params.is_renderer_initiated ||
      !params.url.SchemeIsHTTPOrHTTPS()) {
    return false;
  }
  auto it = Handlers().find(window);
  return it != Handlers().end() && it->second.Run(source, params);
}

}  // namespace bro
