#ifndef BRO_BROWSER_UI_PAGE_FETCHER_H_
#define BRO_BROWSER_UI_PAGE_FETCHER_H_

#include <memory>
#include <optional>
#include <string>

#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"
#include "bro/browser/ai/page_text.h"
#include "ui/gfx/image/image_skia.h"
#include "url/gurl.h"

namespace network {
class SimpleURLLoader;
}

namespace bro {

// Reads a page of the public web the user has not opened (link_preview.h,
// page_watcher.h), as a visitor who knows nothing of them: one GET, without
// cookies nor referrer, outside of the profile's network; none of its scripts
// run. HTML only, 1 MB and a few seconds at most. Addresses that act or carry
// a code are refused (ai/link_safety.h), redirects included; those of the
// local network too, once resolved. Deleted: canceled.
class PageFetcher {
 public:
  struct Page {
    // Whether a page came, whatever its status.
    bool ok = false;
    int status = 0;
    GURL final_url;
    ai::PageText content;
  };
  using Done = base::OnceCallback<void(Page page)>;

  // `done` is never run from here, and may delete this.
  PageFetcher(const GURL& url, Done done);
  PageFetcher(const PageFetcher&) = delete;
  PageFetcher& operator=(const PageFetcher&) = delete;
  ~PageFetcher();

 private:
  void Finish(Page page);
  void OnLoaded(std::optional<std::string> body);

  Done done_;
  std::unique_ptr<network::SimpleURLLoader> loader_;
  base::WeakPtrFactory<PageFetcher> weak_factory_{this};
};

// An image a page names, the same way: 3 MB at most, decoded in a process of
// its own. Empty when there is none. Deleting the loader cancels.
std::unique_ptr<network::SimpleURLLoader> FetchPageImage(
    const GURL& url,
    base::OnceCallback<void(gfx::ImageSkia image)> done);

}  // namespace bro

#endif  // BRO_BROWSER_UI_PAGE_FETCHER_H_
