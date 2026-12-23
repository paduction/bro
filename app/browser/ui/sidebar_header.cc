#include "bro/browser/ui/sidebar_header.h"

#include <algorithm>

#include "bro/browser/ui/bro_strings.h"
#include "bro/browser/ui/sidebar_state.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "chrome/browser/ui/tabs/vertical_tab_strip_state_controller.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_window/public/browser_window_features.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/location_bar/location_bar_view.h"
#include "chrome/browser/ui/views/omnibox/omnibox_view_views.h"
#include "bro/browser/ui/vector_icons/vector_icons.h"
#include "chrome/browser/ui/views/extensions/extensions_toolbar_desktop.h"
#include "chrome/browser/ui/views/toolbar/pinned_toolbar_actions_container.h"
#include "chrome/browser/ui/views/toolbar/reload_button.h"
#include "chrome/browser/ui/views/toolbar/toolbar_button.h"
#include "chrome/browser/ui/views/toolbar/toolbar_ink_drop_util.h"
#include "chrome/browser/ui/views/frame/toolbar_button_provider.h"
#include "chrome/browser/ui/views/toolbar/toolbar_view.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/views/controls/button/image_button.h"
#include "ui/views/controls/button/image_button_factory.h"
#include "ui/events/event.h"
#include "ui/events/event_handler.h"
#include "ui/views/controls/focus_ring.h"
#include "ui/views/controls/highlight_path_generator.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/view_utils.h"

namespace bro {

// Turns a click in the address field into the command bar.
class SidebarHeader::AddressClickHandler : public ui::EventHandler {
 public:
  explicit AddressClickHandler(SidebarHeader* header) : header_(header) {}

  void OnMouseEvent(ui::MouseEvent* event) override {
    // The rest of a click taken here is ours too: on a page without an
    // address, Chromium's field would open its own suggestions on release.
    if (taken_ && (event->type() == ui::EventType::kMouseDragged ||
                   event->type() == ui::EventType::kMouseReleased)) {
      taken_ = event->type() == ui::EventType::kMouseDragged;
      event->SetHandled();
      return;
    }
    if (event->type() != ui::EventType::kMousePressed) {
      return;
    }
    taken_ = false;
    if (!event->IsOnlyLeftMouseButton() || !header_->address_click_callback_) {
      return;
    }
    auto* target = static_cast<views::View*>(event->target());
    views::View* location_bar = header_->location_bar_;
    views::FocusManager* focus = location_bar->GetFocusManager();
    const bool overlay = IsAddressOverlay(location_bar);
    const bool editing =
        !overlay && focus && location_bar->Contains(focus->GetFocusedView());
    // The site icon keeps opening page info; Cmd+L editing keeps working.
    // Over a page's bar, the field has no text of its own: its empty room is
    // the address.
    if (editing || !(views::IsViewClass<views::Textfield>(target) ||
                     (overlay && target == location_bar))) {
      return;
    }
    event->SetHandled();
    taken_ = true;
    header_->address_click_callback_.Run(location_bar);
  }

 private:
  const raw_ptr<SidebarHeader> header_;
  // The button went down here, for the command bar.
  bool taken_ = false;
};

// Shows the address field's trailing view while the pointer is over the
// field (on the header: it sees the moves over all of its children).
class SidebarHeader::AddressHoverHandler : public ui::EventHandler {
 public:
  explicit AddressHoverHandler(SidebarHeader* header) : header_(header) {}

  void OnMouseEvent(ui::MouseEvent* event) override {
    const ui::EventType type = event->type();
    if (type != ui::EventType::kMouseMoved &&
        type != ui::EventType::kMouseEntered &&
        type != ui::EventType::kMouseExited) {
      return;
    }
    bool hovered = false;
    if (header_->HasAddress() &&
        !(type == ui::EventType::kMouseExited && event->target() == header_)) {
      gfx::Point point = event->location();
      views::View::ConvertPointToTarget(
          static_cast<views::View*>(event->target()), header_, &point);
      hovered = header_->location_bar_->bounds().Contains(point);
    }
    if (hovered != header_->address_hovered_) {
      header_->address_hovered_ = hovered;
      header_->InvalidateLayout();
    }
  }

 private:
  const raw_ptr<SidebarHeader> header_;
};

namespace {

// Design system: 10 px sidebar padding, 28 px icon buttons, 32 px address
// field. The first row matches the 46 px title band macOS centers the traffic
// lights in (measured: their center is 23 px from the top of the window).
constexpr int kPadding = 10;
constexpr int kFirstRowHeight = 44;
constexpr int kIconButtonSize = 28;
// As the toolbar's back, forward and reload.
constexpr int kIconSize = 20;
constexpr int kButtonGap = 2;
constexpr int kAddressHeight = 32;
// The address field's trailing view, from the field's right edge.
constexpr int kTrailingInset = 4;
constexpr int kBottomPadding = 12;
// Without the address field, which is in the page's bar.
constexpr int kBottomPaddingAlone = 4;
// Below this width only the window controls and the collapse button remain.
constexpr int kCompactWidth = 150;

}  // namespace

SidebarHeader::SidebarHeader(
    BrowserView* browser_view,
    tabs::VerticalTabStripStateController* state_controller,
    views::View* host)
    : browser_view_(browser_view),
      state_controller_(state_controller),
      host_(host) {
  collapse_button_ =
      AddChildView(views::CreateVectorImageButtonWithNativeTheme(
          base::BindRepeating(
              [](SidebarHeader* self) {
                if (self->sidebar_button_callback_) {
                  self->sidebar_button_callback_.Run();
                }
              },
              base::Unretained(this)),
          kSidebarIcon, kIconSize));
  collapse_button_->SetTooltipText(Tr(u"Afficher ou masquer la barre latérale"));
  // Design system: an icon button's hover is a 7 px rounded square, of the
  // same tint as its neighbors' (back, forward, reload).
  ConfigureInkDrop(collapse_button_,
                   std::make_unique<views::RoundRectHighlightPathGenerator>(
                       gfx::Insets(), tokens::kRadiusRow));
  address_hover_handler_ = std::make_unique<AddressHoverHandler>(this);
  AddPreTargetHandler(address_hover_handler_.get());
}

SidebarHeader::~SidebarHeader() {
  adopted_callback_.Reset();
  loan_callback_.Reset();
  // Normally the toolbar goes first (see OnViewIsDeleting); if we go first,
  // hand its views back while it is still alive.
  ReturnToolbarViews();
  RemovePreTargetHandler(address_hover_handler_.get());
}

void SidebarHeader::OnToolbarInitialized(ToolbarView* toolbar) {
  toolbar_ = toolbar;
  toolbar_observation_.Observe(toolbar);
  if (IsDrawn()) {
    AdoptToolbarViews();
  }
}

void SidebarHeader::SetAddressClickCallback(
    base::RepeatingCallback<void(views::View*)> callback) {
  address_click_callback_ = std::move(callback);
}

void SidebarHeader::SetBottomHosts(views::View* left, views::View* right) {
  bottom_left_host_ = left;
  bottom_right_host_ = right;
}

void SidebarHeader::SetCaptionButtonWidth(int width) {
  // The layout measures it from the sidebar to the window buttons' place:
  // while the sidebar slides in or out, its own button goes with it instead of
  // staying there, over the page.
  const int float_amount = SidebarFloatAmount(host_);
  if (docked_caption_button_width_ > 0 && SidebarSlideOut(host_) > 0) {
    width = docked_caption_button_width_;
  } else if (docked_caption_button_width_ > 0 && float_amount > 0 &&
             float_amount < 1000) {
    width = std::max(0, docked_caption_button_width_ - kSidebarFloatMargin);
  } else if (float_amount == 1000) {
    docked_caption_button_width_ = width + kSidebarFloatMargin;
  } else if (!IsSidebarHidden(host_) && SidebarSlideOut(host_) == 0) {
    docked_caption_button_width_ = width;
  }
  if (caption_button_width_ == width) {
    return;
  }
  caption_button_width_ = width;
  InvalidateLayout();
}

bool SidebarHeader::IsPositionInWindowCaption(const gfx::Point& point) const {
  for (const views::View* child : children()) {
    if (child->GetVisible() && child->bounds().Contains(point)) {
      return false;
    }
  }
  return true;
}

gfx::Size SidebarHeader::CalculatePreferredSize(
    const views::SizeBounds& available_size) const {
  const int width = available_size.width().value_or(0);
  // Compact: window controls row, then the collapse button on its own row.
  if (IsCompact() || (width > 0 && width < kCompactWidth)) {
    return gfx::Size(width, kFirstRowHeight + kIconButtonSize + kBottomPadding);
  }
  return gfx::Size(width, kFirstRowHeight +
                              (HasAddress() ? kAddressHeight + kBottomPadding
                                            : kBottomPaddingAlone));
}

void SidebarHeader::Layout(PassKey) {
  const int width = this->width();
  const bool compact = IsCompact();
  const int row_y = kFirstRowCenter - kIconButtonSize / 2;

  collapse_button_->SetVisible(!IsButtonInPageBar());
  const bool has_address = HasAddress();
  for (views::View* nav : {back_.get(), forward_.get(), reload_.get()}) {
    if (nav) {
      nav->SetVisible(!compact && with_navigation_);
    }
  }
  if (has_address) {
    location_bar_->SetVisible(!compact);
  }
  if (address_trailing_) {
    address_trailing_->SetVisible(!compact && has_address);
  }

  if (compact) {
    collapse_button_->SetBounds((width - kIconButtonSize) / 2, kFirstRowHeight,
                                kIconButtonSize, kIconButtonSize);
    return;
  }

  // First row: window controls, collapse button, then navigation on the right.
  collapse_button_->SetBounds(std::max(kPadding, caption_button_width_ + 4),
                              row_y, kIconButtonSize, kIconButtonSize);
  // The mockup: 8 px from the edge (the field below, 10).
  int x = width - 8;
  for (views::View* nav : {reload_.get(), forward_.get(), back_.get()}) {
    if (!nav) {
      continue;
    }
    x -= kIconButtonSize;
    nav->SetBounds(x, row_y, kIconButtonSize, kIconButtonSize);
    x -= kButtonGap;
  }

  // Second row: the address field across the sidebar.
  if (has_address) {
    location_bar_->SetBounds(kPadding, kFirstRowHeight,
                             std::max(0, width - 2 * kPadding), kAddressHeight);
  }

  // The trailing view sits over the field's right end, which the field
  // leaves free, while the pointer is over the field.
  if (address_trailing_) {
    const bool shown = has_address && address_hovered_;
    address_trailing_->SetVisible(shown);
    if (has_address) {
      const gfx::Size size = address_trailing_->GetPreferredSize();
      const gfx::Rect field = location_bar_->bounds();
      address_trailing_->SetBounds(
          field.right() - kTrailingInset - size.width(),
          field.y() + (field.height() - size.height()) / 2, size.width(),
          size.height());
      const int space = shown ? size.width() + 2 * kTrailingInset : 0;
      if (AddressFieldTrailingSpace(location_bar_) != space) {
        location_bar_->SetProperty(kAddressTrailingSpaceKey, space);
        location_bar_->InvalidateLayout();
      }
      // Above the field, which is adopted after it.
      if (children().back() != address_trailing_) {
        ReorderChildView(address_trailing_, children().size());
      }
    }
  }
}

void SidebarHeader::SetAddressTrailingView(std::unique_ptr<views::View> view) {
  address_trailing_ = AddChildView(std::move(view));
  InvalidateLayout();
}

void SidebarHeader::VisibilityChanged(views::View* starting_from,
                                      bool is_visible) {
  // The sidebar disappears when the user puts tabs back on top: the toolbar
  // needs its views again. And they come back here when the sidebar returns.
  // Not in the focus mode: only the page shows, no toolbar either.
  if (IsDrawn()) {
    AdoptToolbarViews();
  } else if (!IsSidebarHidden(host_)) {
    ReturnToolbarViews();
  }
}

void SidebarHeader::OnViewIsDeleting(views::View* observed_view) {
  // BrowserView deletes the toolbar before the sidebar. The location bar
  // points back at the toolbar, so it must not outlive it: delete our loans.
  toolbar_observation_.Reset();
  toolbar_ = nullptr;
  if (location_bar_ && address_click_handler_) {
    location_bar_->RemovePreTargetHandler(address_click_handler_.get());
  }
  address_click_handler_.reset();
  back_ = forward_ = reload_ = location_bar_ = nullptr;
  std::vector<Adopted> adopted = std::move(adopted_);
  adopted_.clear();
  for (Adopted& loan : adopted) {
    views::View* view = loan.view;
    loan.view = nullptr;
    loan.host = nullptr;
    view->parent()->RemoveChildViewT(view);  // Deletes it.
  }
  browser_view_->ClearProperty(kToolbarInSidebarKey);
  host_->ClearProperty(kToolbarInSidebarKey);
  if (borrower_) {
    borrower_.ExtractAsDangling()->OnLoanChanged();
  }
}

void SidebarHeader::AdoptToolbarViews() {
  if (!toolbar_ || !adopted_.empty()) {
    return;
  }
  ToolbarButtonProvider* provider = toolbar_;
  // A WebUI location bar has no LocationBarView to move: keep the toolbar.
  LocationBarView* location_bar = toolbar_->location_bar_view();
  if (!location_bar) {
    return;
  }
  // Design: arrows.
  if (ToolbarButton* back = provider->GetBackButton()) {
    back->SetVectorIcons(kBackIcon, kBackIcon);
    // Round like the others: no room toward the window's edge (Fitts's law)
    // in the sidebar (ToolbarView no longer adds it there either).
    back->SetLeadingMargin(0);
  }
  if (ToolbarButton* forward = toolbar_->forward_button()) {
    forward->SetVectorIcons(kForwardIcon, kForwardIcon);
  }
  // Design: the domain at the base text size (13 px), not the omnibox's.
  if (OmniboxViewViews* omnibox = location_bar->omnibox_view()) {
    omnibox->SetFontList(gfx::FontList());
  }

  // Pinned actions (downloads, side panels...) and extensions would have no
  // visible place in the hidden toolbar: they go to the bottom bar.
  views::View* pinned_actions = nullptr;
  views::View* extensions = nullptr;
  for (views::View* child : toolbar_->children()) {
    if (views::IsViewClass<PinnedToolbarActionsContainer>(child)) {
      pinned_actions = child;
    } else if (views::IsViewClass<ExtensionsToolbarDesktop>(child)) {
      extensions = child;
    }
  }
  auto host_for = [&](views::View* view) -> views::View* {
    if (view && view == pinned_actions && bottom_left_host_) {
      return bottom_left_host_;
    }
    if (view && view == extensions && bottom_right_host_) {
      return bottom_right_host_;
    }
    return this;
  };

  std::vector<views::View*> views = {provider->GetBackButton(),
                                     toolbar_->forward_button(),
                                     toolbar_->reload_button(), location_bar};
  if (bottom_left_host_) {
    views.push_back(pinned_actions);
  }
  if (bottom_right_host_) {
    views.push_back(extensions);
  }
  // Remember indices in increasing order so ReturnToolbarViews() can reinsert
  // each view at its original place.
  std::ranges::sort(views, [&](views::View* a, views::View* b) {
    return (a ? toolbar_->GetIndexOf(a).value_or(0) : 0) <
           (b ? toolbar_->GetIndexOf(b).value_or(0) : 0);
  });
  for (views::View* view : views) {
    if (!view || view->parent() != toolbar_) {
      continue;
    }
    Adopted adopted{.view = view,
                    .host = host_for(view),
                    .toolbar_index = toolbar_->GetIndexOf(view).value()};
    if (const gfx::Insets* margins = view->GetProperty(views::kMarginsKey)) {
      adopted.margins = *margins;
    }
    if (const views::FlexSpecification* flex =
            view->GetProperty(views::kFlexBehaviorKey)) {
      adopted.flex = *flex;
    }
    adopted_.push_back(std::move(adopted));
  }
  // Remove from the highest index down so the recorded indices stay valid.
  for (auto it = adopted_.rbegin(); it != adopted_.rend(); ++it) {
    std::unique_ptr<views::View> view = toolbar_->RemoveChildViewT(it->view);
    view->ClearProperty(views::kMarginsKey);
    view->ClearProperty(views::kFlexBehaviorKey);
    it->host->AddChildView(std::move(view));
    it->host->InvalidateLayout();
  }

  back_ = provider->GetBackButton();
  forward_ = toolbar_->forward_button();
  reload_ = toolbar_->reload_button();
  location_bar_ = location_bar;
  // In the sidebar the address field is a quiet row: translucent while typing
  // too (see LocationBarView), with a faint focus ring instead of the blue one.
  location_bar_->SetProperty(kToolbarInSidebarKey, true);
  address_click_handler_ = std::make_unique<AddressClickHandler>(this);
  location_bar_->AddPreTargetHandler(address_click_handler_.get());
  if (views::FocusRing* ring = views::FocusRing::Get(location_bar_)) {
    ring->SetColorId(kColorLocationBarBackgroundHovered);
  }
  if (borrower_) {
    PlaceLoans();
    borrower_->OnLoanChanged();
  }
  UpdateToolbarInSidebarState();
}

void SidebarHeader::ReturnToolbarViews() {
  if (!toolbar_ || adopted_.empty()) {
    return;
  }
  location_bar_->ClearProperty(kToolbarInSidebarKey);
  location_bar_->ClearProperty(kAddressTrailingSpaceKey);
  location_bar_->ClearProperty(kAddressOverlayKey);
  location_bar_->RemovePreTargetHandler(address_click_handler_.get());
  address_click_handler_.reset();
  if (views::FocusRing* ring = views::FocusRing::Get(location_bar_)) {
    ring->SetColorId(std::nullopt);
  }
  // Increasing index order restores the toolbar's original child order.
  for (Adopted& adopted : adopted_) {
    std::unique_ptr<views::View> view =
        adopted.view->parent()->RemoveChildViewT(adopted.view.get());
    if (adopted.margins) {
      view->SetProperty(views::kMarginsKey, *adopted.margins);
    }
    if (adopted.flex) {
      view->SetProperty(views::kFlexBehaviorKey, *adopted.flex);
    }
    view->SetVisible(true);
    toolbar_->AddChildViewAt(
        std::move(view),
        std::min(adopted.toolbar_index, toolbar_->children().size()));
  }
  adopted_.clear();
  back_ = forward_ = reload_ = location_bar_ = nullptr;
  if (borrower_) {
    borrower_->OnLoanChanged();
  }
  UpdateToolbarInSidebarState();
}

void SidebarHeader::LendTo(Borrower* borrower, bool with_navigation) {
  if (with_navigation_ != with_navigation) {
    with_navigation_ = with_navigation;
    InvalidateLayout();
  }
  if (borrower_ == borrower) {
    return;
  }
  Borrower* before = borrower_;
  borrower_ = borrower;
  PlaceLoans();
  if (before) {
    before->OnLoanChanged();
  }
  borrower_->OnLoanChanged();
}

void SidebarHeader::TakeBack(Borrower* borrower) {
  if (!borrower || borrower_ != borrower) {
    return;
  }
  borrower_ = nullptr;
  with_navigation_ = true;
  PlaceLoans();
  borrower->OnLoanChanged();
}

void SidebarHeader::PlaceLoans() {
  for (Adopted& adopted : adopted_) {
    views::View* host = nullptr;
    if (adopted.view == location_bar_) {
      host = borrower_ ? borrower_->address_host() : this;
      if (borrower_) {
        location_bar_->SetProperty(kAddressOverlayKey, true);
        location_bar_->ClearProperty(kAddressTrailingSpaceKey);
      } else {
        location_bar_->ClearProperty(kAddressOverlayKey);
      }
    } else if (views::IsViewClass<ExtensionsToolbarDesktop>(
                   adopted.view.get()) &&
               bottom_right_host_) {
      host = borrower_ ? borrower_->extensions_host()
                       : bottom_right_host_.get();
    }
    if (!host || adopted.view->parent() == host) {
      continue;
    }
    std::unique_ptr<views::View> view =
        adopted.view->parent()->RemoveChildViewT(adopted.view.get());
    view->SetVisible(true);
    adopted.host = host;
    host->AddChildView(std::move(view))->InvalidateLayout();
    host->InvalidateLayout();
  }
  // The field's colors depend on where it lies.
  if (location_bar_) {
    location_bar_->SchedulePaint();
  }
  PreferredSizeChanged();
  InvalidateLayout();
  if (loan_callback_) {
    loan_callback_.Run();
  }
}

bool SidebarHeader::IsButtonInPageBar() const {
  // The window's sidebar is hidden, but still on its way out.
  return borrower_ && IsSidebarHidden(browser_view_) && !IsSidebarHidden(host_);
}

bool SidebarHeader::HasAddress() const {
  return location_bar_ && location_bar_->parent() == this;
}

ExtensionsToolbarDesktop* SidebarHeader::extensions() const {
  for (const Adopted& adopted : adopted_) {
    if (auto* extensions =
            views::AsViewClass<ExtensionsToolbarDesktop>(adopted.view.get())) {
      return extensions;
    }
  }
  return nullptr;
}

void SidebarHeader::ShowExtensionsOf(Profile* profile) {
  auto adopted = std::ranges::find_if(adopted_, [](const Adopted& each) {
    return views::IsViewClass<ExtensionsToolbarDesktop>(each.view.get());
  });
  // Gone and made again by the window, in the same place.
  if (adopted != adopted_.end()) {
    adopted->view = nullptr;
  }
  browser_view_->browser()->GetFeatures().SetExtensionsProfile(browser_view_,
                                                               profile);
  if (adopted == adopted_.end() || !toolbar_) {
    return;
  }
  adopted->view = toolbar_->extensions_container();
  adopted->view->SetVisible(true);
  adopted->view->ClearProperty(views::kFlexBehaviorKey);
  if (views::View* host = adopted->view->parent()) {
    host->InvalidateLayout();
  }
}

void SidebarHeader::UpdateToolbarInSidebarState() {
  const bool in_sidebar = !adopted_.empty();
  browser_view_->SetProperty(kToolbarInSidebarKey, in_sidebar);
  host_->SetProperty(kToolbarInSidebarKey, in_sidebar);
  if (toolbar_) {
    toolbar_->InvalidateLayout();
  }
  PreferredSizeChanged();
  browser_view_->InvalidateLayout();
  if (adopted_callback_) {
    adopted_callback_.Run();
  }
}

bool SidebarHeader::IsCompact() const {
  return state_controller_->IsCollapsed() ||
         (width() > 0 && width() < kCompactWidth);
}

BEGIN_METADATA(SidebarHeader)
END_METADATA

}  // namespace bro
