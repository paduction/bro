#ifndef BRO_BROWSER_PRIVACY_LINK_CLEANER_H_
#define BRO_BROWSER_PRIVACY_LINK_CLEANER_H_

#include <memory>

#include "third_party/blink/public/common/loader/url_loader_throttle.h"
#include "url/gurl.h"

namespace network {
struct ResourceRequest;
}

namespace bro::privacy {

// `url` without its tracking parameters: the campaign tags (utm_…, Matomo's
// pk_… and mtm_…) and the click identifiers of ad networks and mailing tools
// (fbclid, gclid, msclkid, mc_eid, _hsenc…), which follow a person from a
// link to the site. Other parameters stay, in their order; `url` itself when
// there is nothing to take out.
GURL CleanUrl(const GURL& url);

// Takes them out of the pages opened (the window's documents, not their
// frames or resources), and of the redirects that lead there: the address
// field shows the clean address. Chromium makes it an internal redirect.
class LinkCleanerThrottle : public blink::URLLoaderThrottle {
 public:
  // For a top-level document's request, else null.
  static std::unique_ptr<blink::URLLoaderThrottle> MaybeCreate(
      const network::ResourceRequest& request);

  LinkCleanerThrottle();
  ~LinkCleanerThrottle() override;

  // blink::URLLoaderThrottle:
  void DetachFromCurrentSequence() override;
  void WillStartRequest(network::ResourceRequest* request,
                        bool* defer) override;
  void WillRedirectRequest(
      net::RedirectInfo* redirect_info,
      const network::mojom::URLResponseHead& response_head,
      bool* defer,
      network::HttpRequestHeadersUpdateParams* headers_update_params) override;
};

}  // namespace bro::privacy

#endif  // BRO_BROWSER_PRIVACY_LINK_CLEANER_H_
