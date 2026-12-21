#ifndef BRO_BROWSER_UI_LINK_PREVIEW_H_
#define BRO_BROWSER_UI_LINK_PREVIEW_H_

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "base/callback_list.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/timer/timer.h"
#include "bro/browser/ui/page_fetcher.h"
#include "components/prefs/pref_change_registrar.h"
#include "ui/events/event_observer.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"
#include "url/gurl.h"

class BrowserView;
class Profile;

namespace base {
class Value;
}

namespace views {
class EventMonitor;
}

namespace bro {

class LinkPreviewView;
class PopoverFrame;

// A link's page before opening it (like Arc's "5-Second Previews",
// spaces::kAiLinkPreviewPref): ⇧ held over a link, the pointer still for a
// moment, shows near it the page's title, its image and 2 or 3 sentences by
// Apple's model on this Mac (without it, the page's own description). Gone as
// soon as the pointer leaves the link.
//
// The page is read without cookies and without running it (page_fetcher.h);
// a link that may act (sign out, unsubscribe…) is not read, and says so.
// Nothing in private windows; links inside another site's frame are not seen.
class LinkPreview : public ui::EventObserver, public views::WidgetObserver {
 public:
  LinkPreview(BrowserView* browser_view, Profile* profile);
  LinkPreview(const LinkPreview&) = delete;
  LinkPreview& operator=(const LinkPreview&) = delete;
  ~LinkPreview() override;

  // ui::EventObserver:
  void OnEvent(const ui::Event& event) override;

  // views::WidgetObserver:
  void OnWidgetActivationChanged(views::Widget* widget, bool active) override;
  void OnWidgetDestroying(views::Widget* widget) override;

 private:
  // What was read of a page, for a second look.
  struct Known {
    Known();
    Known(const Known&);
    Known& operator=(const Known&);
    ~Known();
    std::u16string title;
    std::u16string text;
    bool by_model = false;
    gfx::ImageSkia image;
  };

  // Listens to the window only while the setting is on.
  void UpdateMonitor();
  // The pointer stayed: which link is under it, if any.
  void Look();
  // `view`: the bounds of the page on the screen.
  void OnLinkFound(gfx::Rect view, base::Value found);
  void OnPage(GURL url, PageFetcher::Page page);
  void Show(const std::u16string& host);
  // The card at its new height, near where the pointer was.
  void Place();
  void Close();

  const raw_ptr<BrowserView> browser_view_;
  const raw_ptr<Profile> profile_;
  PrefChangeRegistrar registrar_;
  base::CallbackListSubscription availability_;
  std::unique_ptr<views::EventMonitor> monitor_;
  base::ScopedObservation<views::Widget, views::WidgetObserver>
      window_observation_{this};
  base::OneShotTimer timer_;
  // The window is not there yet when the sidebar is made.
  base::OneShotTimer start_timer_;
  bool window_gone_ = false;

  // The link shown: where it is on the screen, and where the pointer was.
  std::vector<gfx::Rect> link_;
  gfx::Point anchor_;
  std::unique_ptr<views::Widget> widget_;
  raw_ptr<PopoverFrame> frame_ = nullptr;
  raw_ptr<LinkPreviewView> view_ = nullptr;
  std::unique_ptr<PageFetcher> fetcher_;
  std::unique_ptr<network::SimpleURLLoader> image_loader_;
  std::map<GURL, Known> known_;
  // Answers for the link shown only: invalidated by Close().
  base::WeakPtrFactory<LinkPreview> weak_factory_{this};
};

}  // namespace bro

#endif  // BRO_BROWSER_UI_LINK_PREVIEW_H_
