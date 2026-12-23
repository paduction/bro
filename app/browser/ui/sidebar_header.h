#ifndef BRO_BROWSER_UI_SIDEBAR_HEADER_H_
#define BRO_BROWSER_UI_SIDEBAR_HEADER_H_

#include <optional>

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/functional/callback.h"
#include "base/scoped_observation.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/views/layout/flex_layout_types.h"
#include "ui/views/view.h"
#include "ui/views/view_observer.h"

class BrowserView;
class ExtensionsToolbarDesktop;
class Profile;
class ToolbarView;

namespace tabs {
class VerticalTabStripStateController;
}

namespace views {
class ImageButton;
}

namespace bro {

// Top of Bro's sidebar, replacing Chromium's vertical tab strip top container:
//
//   [ traffic lights ][ ⧉ ]          [ ← ][ → ][ ⟳ ]
//   [ address field                              ]
//
// Back, forward, reload and the location bar are the toolbar's own views,
// moved here once the toolbar is initialized, so everything that targets them
// (commands, Cmd+L, the omnibox popup, page actions, permission chips) keeps
// working. They go back to the toolbar whenever the sidebar is hidden (tabs on
// top), and the browser layout hides the toolbar only while we hold them (see
// IsToolbarInSidebar()).
class SidebarHeader : public views::View, public views::ViewObserver {
  METADATA_HEADER(SidebarHeader, views::View)

 public:
  // `host` is the Chromium view hosting the sidebar; it gets the
  // IsToolbarInSidebar() property the browser layout reads.
  SidebarHeader(BrowserView* browser_view,
                tabs::VerticalTabStripStateController* state_controller,
                views::View* host);
  SidebarHeader(const SidebarHeader&) = delete;
  SidebarHeader& operator=(const SidebarHeader&) = delete;
  ~SidebarHeader() override;

  // Called by BrowserView right after ToolbarView::Init().
  void OnToolbarInitialized(ToolbarView* toolbar);

  // Where the toolbar's pinned actions (downloads...) and extensions go: the
  // ends of the sidebar's bottom bar. Set before OnToolbarInitialized().
  void SetBottomHosts(views::View* left, views::View* right);

  // Run with the field on a click in the address field (not on its site
  // icon, and not while it is being edited): Bro opens its command bar over
  // it instead.
  void SetAddressClickCallback(
      base::RepeatingCallback<void(views::View* field)> callback);

  // A view drawn at the right end of the address field (the ad blocker's
  // shield), only while the pointer is over the field, which then leaves it
  // room: otherwise the field shows the address alone.
  void SetAddressTrailingView(std::unique_ptr<views::View> view);
  // The sidebar button (top): hides or brings back the sidebar.
  void SetSidebarButtonCallback(base::RepeatingClosure callback) {
    sidebar_button_callback_ = std::move(callback);
  }

  // A page's bar (page_bar.h), which borrows from here in turn: the address
  // field, over the address it draws itself, and the extensions.
  class Borrower {
   public:
    virtual views::View* address_host() = 0;
    virtual views::View* extensions_host() = 0;
    // They came or went.
    virtual void OnLoanChanged() = 0;

   protected:
    virtual ~Borrower() = default;
  };
  // They go to `borrower`, from here or from another one. Back, forward and
  // reload, which each bar has, then hide, unless `with_navigation` (the
  // developer mode's bar has none).
  void LendTo(Borrower* borrower, bool with_navigation);
  // Back here, if `borrower` has them.
  void TakeBack(Borrower* borrower);
  bool lends() const { return borrower_ != nullptr; }
  // The middle of the first row: the window buttons'.
  static constexpr int kFirstRowCenter = 23;
  // Chromium's extensions, wherever they are (null without a toolbar).
  ExtensionsToolbarDesktop* extensions() const;
  // Those of `profile` instead (the shown Space's).
  void ShowExtensionsOf(Profile* profile);
  // Runs when the toolbar's views come to Bro or leave it.
  void SetAdoptedCallback(base::RepeatingClosure callback) {
    adopted_callback_ = std::move(callback);
  }
  // Runs when they are lent or taken back.
  void SetLoanCallback(base::RepeatingClosure callback) {
    loan_callback_ = std::move(callback);
  }
  base::WeakPtr<SidebarHeader> GetWeakPtr() {
    return weak_factory_.GetWeakPtr();
  }

  // Width reserved on the left of the first row for the window controls.
  void SetCaptionButtonWidth(int width);

  // `point` is in this view's coordinates. Empty space drags the window.
  bool IsPositionInWindowCaption(const gfx::Point& point) const;

  // views::View:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override;
  void Layout(PassKey) override;
  void VisibilityChanged(views::View* starting_from, bool is_visible) override;

  // views::ViewObserver:
  void OnViewIsDeleting(views::View* observed_view) override;

 private:
  // One toolbar view on loan, with what is needed to give it back.
  struct Adopted {
    raw_ptr<views::View> view = nullptr;
    raw_ptr<views::View> host = nullptr;
    size_t toolbar_index = 0;
    std::optional<gfx::Insets> margins;
    std::optional<views::FlexSpecification> flex;
  };

  void AdoptToolbarViews();
  void ReturnToolbarViews();
  void UpdateToolbarInSidebarState();
  // Puts the address field and the extensions at the borrower's, or here.
  void PlaceLoans();
  bool HasAddress() const;
  // The docked sidebar slides out, and the page's bar has its button.
  bool IsButtonInPageBar() const;
  bool IsCompact() const;

  const raw_ptr<BrowserView> browser_view_;
  const raw_ptr<tabs::VerticalTabStripStateController> state_controller_;
  const raw_ptr<views::View> host_;
  raw_ptr<ToolbarView> toolbar_ = nullptr;
  base::ScopedObservation<views::View, views::ViewObserver> toolbar_observation_{
      this};

  raw_ptr<views::ImageButton> collapse_button_ = nullptr;
  base::RepeatingClosure sidebar_button_callback_;
  // Back, forward, reload, location bar (each may be absent).
  std::vector<Adopted> adopted_;
  raw_ptr<views::View> back_ = nullptr;
  raw_ptr<views::View> forward_ = nullptr;
  raw_ptr<views::View> reload_ = nullptr;
  raw_ptr<views::View> location_bar_ = nullptr;
  raw_ptr<views::View> address_trailing_ = nullptr;
  class AddressClickHandler;
  std::unique_ptr<AddressClickHandler> address_click_handler_;
  base::RepeatingCallback<void(views::View*)> address_click_callback_;
  // Follows the pointer over the address field (the trailing view's hover).
  class AddressHoverHandler;
  std::unique_ptr<AddressHoverHandler> address_hover_handler_;
  bool address_hovered_ = false;
  raw_ptr<views::View> bottom_left_host_ = nullptr;
  raw_ptr<views::View> bottom_right_host_ = nullptr;

  int caption_button_width_ = 0;
  // The same, for the docked sidebar at rest.
  int docked_caption_button_width_ = 0;
  raw_ptr<Borrower> borrower_ = nullptr;
  bool with_navigation_ = true;
  base::RepeatingClosure adopted_callback_;
  base::RepeatingClosure loan_callback_;
  base::WeakPtrFactory<SidebarHeader> weak_factory_{this};
};

}  // namespace bro

#endif  // BRO_BROWSER_UI_SIDEBAR_HEADER_H_
