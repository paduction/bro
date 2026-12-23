#ifndef BRO_BROWSER_UI_WEBKIT_HOSTS_H_
#define BRO_BROWSER_UI_WEBKIT_HOSTS_H_

#include <vector>

#include "base/callback_list.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"

class BrowserView;

namespace views {
class View;
}

namespace bro {

namespace webkit {
class WebKitPage;
}

class SpacesController;

// Puts the pages shown by macOS's engine (webkit/webkit_page.h) over their
// tab's page in a window, alone or in a split, and follows it: its size, its
// corners, the sidebar floating over it, its focus.
class WebKitHosts {
 public:
  // `region`: the sidebar's, as SidebarHide's.
  WebKitHosts(BrowserView* browser_view,
              SpacesController* controller,
              views::View* region);
  WebKitHosts(const WebKitHosts&) = delete;
  WebKitHosts& operator=(const WebKitHosts&) = delete;
  ~WebKitHosts();

 private:
  class Host;
  class Away;

  void Update();
  void UpdateSoon();
  // `page`'s video, if a window's card shows its tab.
  void TakeBack(base::WeakPtr<webkit::WebKitPage> page);

  const raw_ptr<BrowserView> browser_view_;
  const raw_ptr<views::View> region_;
  std::vector<base::WeakPtr<Host>> hosts_;
  // In the place of the pages whose video is in the mini player.
  std::vector<base::WeakPtr<Away>> aways_;
  bool soon_ = false;
  std::vector<base::CallbackListSubscription> subscriptions_;
  base::WeakPtrFactory<WebKitHosts> weak_factory_{this};
};

}  // namespace bro

#endif  // BRO_BROWSER_UI_WEBKIT_HOSTS_H_
