#ifndef BRO_BROWSER_UI_SPLIT_PAGE_STRIP_H_
#define BRO_BROWSER_UI_SPLIT_PAGE_STRIP_H_

#include <memory>
#include <string>

#include "base/callback_list.h"
#include "base/memory/raw_ptr.h"
#include "bro/browser/ui/sidebar_state.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/views/view.h"

class BrowserView;

namespace tabs {
class TabInterface;
}

namespace views {
class WebView;
}

namespace bro {

class SpacesController;

// The strip on top of a split page (mockup BroWindow, "Split"): 30 px, the
// site's favicon and domain, then "Quitter le split" (shown on hover: the
// split ends on this page) and "Retirer du split" (the split ends on the
// other page). The active page's text is primary, the other's secondary.
// Shown when the user hid the pages' bars (page_bar.h), which hosts it.
class SplitPageStrip : public views::View {
  METADATA_HEADER(SplitPageStrip, views::View)

 public:
  SplitPageStrip(BrowserView* browser_view, views::WebView* contents_view);
  SplitPageStrip(const SplitPageStrip&) = delete;
  SplitPageStrip& operator=(const SplitPageStrip&) = delete;
  ~SplitPageStrip() override;

  // Refreshes it for the page under it, active or not.
  void Update(bool active);

  // views::View:
  void Layout(PassKey) override;
  void OnPaint(gfx::Canvas* canvas) override;
  void OnMouseEntered(const ui::MouseEvent& event) override;
  void OnMouseExited(const ui::MouseEvent& event) override;

 private:
  class StripButton;

  tabs::TabInterface* Tab() const;
  SpacesController* Controller() const;
  void Refresh();
  // Ends the split and shows this page (`keep_this`), or takes this page
  // out of it.
  void EndSplit(bool keep_this);

  const raw_ptr<BrowserView> browser_view_;
  const raw_ptr<views::WebView> contents_view_;
  bool active_ = false;
  bool hovered_ = false;
  ui::ImageModel favicon_;
  std::u16string domain_;
  raw_ptr<StripButton> unsplit_ = nullptr;
  raw_ptr<StripButton> remove_ = nullptr;
  base::CallbackListSubscription controller_subscription_;
};

}  // namespace bro

#endif  // BRO_BROWSER_UI_SPLIT_PAGE_STRIP_H_
