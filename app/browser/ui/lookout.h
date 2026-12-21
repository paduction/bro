#ifndef BRO_BROWSER_UI_LOOKOUT_H_
#define BRO_BROWSER_UI_LOOKOUT_H_

#include <memory>

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "content/public/browser/web_contents_delegate.h"
#include "content/public/browser/web_contents_observer.h"
#include "ui/views/widget/widget_observer.h"

class BrowserView;

namespace content {
struct OpenURLParams;
class WebContents;
}  // namespace content

namespace views {
class Widget;
}

namespace bro {

class LinkPreview;
class LookoutView;
class PageDialogs;
class SideActions;
class SpacesController;

// Lookout (like Firn's): a link glanced at before keeping it. ⇧-clicking a
// link shows its page in a card over the window's page, with its title and,
// beside it (side_actions.h), three actions: keep it (a tab of the Space, ⌘↵), open it next to the page
// (a split), close (Esc, or a click outside). Links followed in the card
// stay in it; one opened as a new tab leaves for the window.
class Lookout : public content::WebContentsDelegate,
                public content::WebContentsObserver,
                public views::WidgetObserver {
 public:
  Lookout(BrowserView* browser_view, SpacesController* controller);
  Lookout(const Lookout&) = delete;
  Lookout& operator=(const Lookout&) = delete;
  ~Lookout() override;

  // Shows `params.url` (in place of a page already shown). Always true.
  bool Open(content::WebContents* source, const content::OpenURLParams& params);
  void Close();
  // The page becomes a tab of the active Space, shown; with `split`, next to
  // the page the window showed.
  void Keep(bool split);
  bool IsOpen() const { return !!widget_; }

  // content::WebContentsDelegate:
  content::WebContents* OpenURLFromTab(
      content::WebContents* source,
      const content::OpenURLParams& params,
      base::OnceCallback<void(content::NavigationHandle&)>
          navigation_handle_callback) override;
  content::WebContents* AddNewContents(
      content::WebContents* source,
      std::unique_ptr<content::WebContents> new_contents,
      const GURL& target_url,
      WindowOpenDisposition disposition,
      const blink::mojom::WindowFeatures& window_features,
      bool user_gesture,
      bool* was_blocked) override;
  bool HandleKeyboardEvent(content::WebContents* source,
                           const input::NativeWebKeyboardEvent& event) override;

  // content::WebContentsObserver:
  void TitleWasSet(content::NavigationEntry* entry) override;
  void DidFinishNavigation(content::NavigationHandle* handle) override;

  // views::WidgetObserver:
  void OnWidgetActivationChanged(views::Widget* widget, bool active) override;
  void OnWidgetBoundsChanged(views::Widget* widget,
                             const gfx::Rect& new_bounds) override;
  void OnWidgetDestroying(views::Widget* widget) override;

 private:
  // The card's bounds: the window's web zone, inset.
  gfx::Rect CardBounds() const;
  void UpdateHeader();

  const raw_ptr<BrowserView> browser_view_;
  const raw_ptr<SpacesController> controller_;
  // ⇧ held over a link, before the click that opens it here.
  std::unique_ptr<LinkPreview> preview_;
  std::unique_ptr<content::WebContents> contents_;
  std::unique_ptr<views::Widget> widget_;
  raw_ptr<LookoutView> view_ = nullptr;
  std::unique_ptr<PageDialogs> dialogs_;
  std::unique_ptr<SideActions> actions_;
  base::ScopedObservation<views::Widget, views::WidgetObserver>
      card_observation_{this};
  base::ScopedObservation<views::Widget, views::WidgetObserver>
      window_observation_{this};
  base::WeakPtrFactory<Lookout> weak_factory_{this};
};

}  // namespace bro

#endif  // BRO_BROWSER_UI_LOOKOUT_H_
