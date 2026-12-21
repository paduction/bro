#include "bro/browser/ui/external_links_hook.h"

#include <utility>

#include "base/no_destructor.h"
#include "build/build_config.h"
#include "url/gurl.h"

namespace bro {

namespace {

ExternalLinksHandler& Handler() {
  static base::NoDestructor<ExternalLinksHandler> handler;
  return *handler;
}

}  // namespace

void SetExternalLinksHandler(ExternalLinksHandler handler) {
  Handler() = std::move(handler);
}

bool MaybeHandleExternalLinks(const std::vector<GURL>& urls) {
  if (!Handler() || urls.empty()) {
    return false;
  }
  for (const GURL& url : urls) {
    if (!url.SchemeIsHTTPOrHTTPS()) {
      return false;
    }
  }
  return Handler().Run(urls, CurrentExternalLinkSource());
}

#if !BUILDFLAG(IS_MAC)
ExternalLinkSource CurrentExternalLinkSource() {
  return {};
}
#endif

}  // namespace bro
