#include "bro/browser/ui/sidebar_hide.h"

#include <cmath>
#include <utility>

#include "base/functional/bind.h"
#include "bro/browser/spaces/spaces_prefs.h"
#include "bro/browser/ui/bro_design_tokens.h"
#include "bro/browser/ui/focus_ui.h"
#include "bro/browser/ui/sidebar_state.h"
#include "cc/paint/paint_flags.h"
#include "cc/paint/paint_shader.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/web_contents.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/layer.h"
#include "ui/display/screen.h"
#include "ui/events/event.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/views/background.h"
#include "ui/views/event_monitor.h"
#include "ui/views/view.h"
#include "ui/views/view_decoration.h"
#include "ui/views/widget/widget.h"

namespace bro {

namespace {

// The pointer this close to the window's left edge brings the sidebar in;
// this far past its right edge, the sidebar goes (after kLeaveDelay).
constexpr int kEdge = 6;
constexpr int kLeaveMargin = 12;
constexpr base::TimeDelta kLeaveDelay = base::Milliseconds(300);
constexpr base::TimeDelta kSlide = base::Milliseconds(180);
constexpr base::TimeDelta kDockSlide = base::Milliseconds(240);
constexpr int kShadowElevation = 16;

// The floating sidebar's material: the window's, with the active Space's
// tint (top to bottom, as the window paints it), opaque over the page, and a
// hairline.
class FloatBackground : public views::Background {
 public:
  explicit FloatBackground(const views::View* browser_view)
      : browser_view_(browser_view) {}

  void Paint(gfx::Canvas* canvas, views::View* view) const override {
    const ui::ColorProvider* colors = view->GetColorProvider();
    if (!colors) {
      return;
    }
    const SkColor frame = colors->GetColor(ui::kColorFrameActive);
    const bool dark = color_utils::IsDark(frame);
    // Docked, the tint is a veil over the window's glass: the same mix of
    // tint and neutral (measured on the docked sidebar).
    const SkColor neutral = dark ? SkColorSetRGB(0x24, 0x25, 0x28)
                                 : SkColorSetRGB(0xDB, 0xDB, 0xDD);
    const FrameGradient gradient = FrameGradientForSpace(browser_view_, frame);
    auto veil = [&](SkColor tint) {
      return SkColor4f::FromColor(
          color_utils::AlphaBlend(neutral, SkColorSetA(tint, SK_AlphaOPAQUE),
                                  0.65f - 0.4f * gradient.cover));
    };
    const SkColor4f stops[] = {veil(gradient.top), veil(gradient.bottom)};
    const SkPoint points[] = {SkPoint::Make(0, 0),
                              SkPoint::Make(0, view->height())};
    const gfx::RectF bounds(view->GetLocalBounds());
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setShader(cc::PaintShader::MakeLinearGradient(
        points, stops, nullptr, 2, SkTileMode::kClamp));
    canvas->DrawRoundRect(bounds, tokens::FloatingSidebarRadius(), flags);

    cc::PaintFlags line;
    line.setAntiAlias(true);
    line.setStyle(cc::PaintFlags::kStroke_Style);
    line.setStrokeWidth(1);
    line.setColor(dark ? SkColorSetA(SK_ColorWHITE, 0x1F)
                       : SkColorSetA(SK_ColorBLACK, 0x14));
    gfx::RectF edge = bounds;
    edge.Inset(0.5f);
    canvas->DrawRoundRect(edge, tokens::FloatingSidebarRadius() - 0.5f, line);
  }

 private:
  const raw_ptr<const views::View> browser_view_;
};

}  // namespace

SidebarHide::SidebarHide(BrowserView* browser_view,
                         views::View* region,
                         views::View* sidebar,
                         PrefService* prefs)
    : browser_view_(browser_view),
      region_(region),
      sidebar_(sidebar),
      prefs_(prefs) {
  slide_.SetSlideDuration(kSlide);
  slide_.SetTweenType(gfx::Tween::EASE_OUT);
  dock_.SetSlideDuration(kDockSlide);
  dock_.SetTweenType(gfx::Tween::FAST_OUT_SLOW_IN);
  dock_.Reset(1);
  by_user_ = prefs_->GetBoolean(spaces::kSidebarHiddenPref);
}

SidebarHide::~SidebarHide() {
  if (focus_manager_) {
    focus_manager_->RemoveFocusChangeListener(this);
  }
  monitor_.reset();
  shadow_.reset();
}

bool SidebarHide::IsFloating() const {
  // As the layout sees it: from the first step of its way in, where the slide
  // is still at 0 and the sidebar's header is placed.
  return IsHidden() && region_->GetProperty(kSidebarFloatKey) > 0;
}

void SidebarHide::Toggle() {
  const bool was_docked = !IsHidden();
  const bool was_floating = IsFloating();
  const bool hide = !IsHidden();
  by_user_ = hide;
  if (!hide) {
    // Back for good, for this focus too.
    by_focus_ = false;
  }
  prefs_->SetBoolean(spaces::kSidebarHiddenPref, by_user_);
  // Brought back from where it floats, it stays where it is, docked.
  slide_.Reset(0);
  leave_timer_.Stop();
  SlideDock(was_docked, was_floating);
  Update();
}

void SidebarHide::SetHiddenForFocus(bool hidden) {
  if (by_focus_ == hidden) {
    return;
  }
  const bool was_docked = !IsHidden();
  const bool was_floating = IsFloating();
  by_focus_ = hidden;
  if (!IsHidden()) {
    slide_.Reset(0);
    leave_timer_.Stop();
  }
  SlideDock(was_docked, was_floating);
  Update();
}

void SidebarHide::SlideDock(bool was_docked, bool was_floating) {
  const bool docked = !IsHidden();
  if (was_docked == docked) {
    return;
  }
  if (!docked) {
    // Out from where it is (halfway back in, too).
    if (!dock_.is_animating()) {
      dock_.Reset(1);
    }
    dock_.Hide();
  } else if (was_floating) {
    // Already over the page: it stays where it is.
    dock_.Reset(1);
  } else {
    if (!dock_.is_animating()) {
      dock_.Reset(0);
    }
    dock_.Show();
  }
}

void SidebarHide::SetKeepOpenCallback(base::RepeatingCallback<bool()> keep) {
  keep_open_ = std::move(keep);
}

void SidebarHide::Float(bool in) {
  leave_timer_.Stop();
  if (dock_.is_animating()) {
    // Done sliding out first.
    dock_.End();
  }
  if (!IsHidden()) {
    return;
  }
  if (in) {
    if (!slide_.IsShowing()) {
      slide_.Show();
      // Laid out now, so that it can take the focus.
      ApplyFloat();
      if (views::Widget* widget = browser_view_->GetWidget()) {
        widget->LayoutRootViewIfNecessary();
      }
    }
  } else {
    slide_.Hide();
  }
}

void SidebarHide::Update() {
  const bool hidden = IsHidden();
  // For the layout, once it has slid out.
  region_->SetProperty(kSidebarHiddenKey, hidden && !dock_.is_animating());
  // Also on the window, for its View menu ("Afficher la barre latérale") and
  // its pages' bars (the sidebar's button).
  browser_view_->SetProperty(kSidebarHiddenKey, hidden);
  if (changed_) {
    changed_.Run();
  }
  if (!focus_manager_ && browser_view_->GetFocusManager()) {
    focus_manager_ = browser_view_->GetFocusManager();
    focus_manager_->AddFocusChangeListener(this);
  }
  if (hidden && !monitor_ && browser_view_->GetWidget()) {
    monitor_ = views::EventMonitor::CreateWindowMonitor(
        this, browser_view_->GetWidget()->GetNativeWindow(),
        {ui::EventType::kMouseMoved});
  } else if (!hidden) {
    monitor_.reset();
  }
  ApplySlideOut();
  ApplyFloat();
  browser_view_->InvalidateLayout();
  browser_view_->SchedulePaint();
}

void SidebarHide::ApplySlideOut() {
  region_->SetProperty(
      kSidebarSlideOutKey,
      dock_.is_animating()
          ? static_cast<int>(std::lround((1 - dock_.GetCurrentValue()) * 1000))
          : 0);
  browser_view_->InvalidateLayout();
}

void SidebarHide::ApplyFloat() {
  int amount =
      IsHidden() ? static_cast<int>(std::lround(slide_.GetCurrentValue() * 1000))
                 : 0;
  if (amount == 0 && IsHidden() && slide_.IsShowing()) {
    amount = 1;  // On its way in.
  }
  const bool was_floating = region_->GetProperty(kSidebarFloatKey) > 0;
  region_->SetProperty(kSidebarFloatKey, amount);
  // The window buttons come with the sidebar, once it is all in.
  // Not while the docked sidebar slides: they would stay over the page.
  SetWindowButtonsHidden(
      browser_view_->GetWidget(),
      dock_.is_animating() ||
          (IsHidden() && (amount < 1000 || !slide_.IsShowing())));

  if ((amount > 0) != was_floating) {
    // Over the page: a card of the window's material, rounded, with a shadow.
    if (amount > 0) {
      sidebar_->SetPaintToLayer();
      sidebar_->layer()->SetFillsBoundsOpaquely(false);
      sidebar_->layer()->SetRoundedCornerRadius(
          gfx::RoundedCornersF(tokens::FloatingSidebarRadius()));
      sidebar_->layer()->SetIsFastRoundedCorner(true);
      sidebar_->SetBackground(std::make_unique<FloatBackground>(browser_view_));
      shadow_ = std::make_unique<views::ViewDecoration>(sidebar_);
      shadow_->SetShadow(kShadowElevation);
      shadow_->SetRoundedCornerRadius(tokens::FloatingSidebarRadius());
    } else {
      shadow_.reset();
      sidebar_->SetBackground(nullptr);
      sidebar_->DestroyLayer();
    }
    sidebar_->InvalidateLayout();
    sidebar_->SchedulePaint();
  }
  browser_view_->InvalidateLayout();
}

bool SidebarHide::HasFocus() const {
  const views::View* focused =
      focus_manager_ ? focus_manager_->GetFocusedView() : nullptr;
  return focused && sidebar_->Contains(focused);
}

bool SidebarHide::KeepsOpen() const {
  return HasFocus() || (keep_open_ && keep_open_.Run());
}

void SidebarHide::LeaveSoon() {
  if (leave_timer_.IsRunning()) {
    return;
  }
  leave_timer_.Start(
      FROM_HERE, kLeaveDelay,
      base::BindOnce(
          [](SidebarHide* self) {
            if (self->KeepsOpen() || !self->slide_.IsShowing()) {
              return;
            }
            gfx::Rect panel = self->region_->GetBoundsInScreen();
            panel.Inset(gfx::Insets::TLBR(0, -kEdge, 0, -kLeaveMargin));
            const gfx::Point cursor =
                display::Screen::Get()->GetCursorScreenPoint();
            if (panel.Contains(cursor)) {
              return;
            }
            self->Float(false);
          },
          base::Unretained(this)));
}

void SidebarHide::OnDidChangeFocus(views::View* focused_before,
                                   views::View* focused_now) {
  if (!IsHidden()) {
    return;
  }
  if (focused_now && sidebar_->Contains(focused_now)) {
    Float(true);
  } else if (focused_before && sidebar_->Contains(focused_before) &&
             slide_.IsShowing()) {
    LeaveSoon();
  }
}

void SidebarHide::OnEvent(const ui::Event& event) {
  if (!IsHidden() || !event.IsLocatedEvent() || dock_.is_animating()) {
    return;
  }
  const gfx::Point point = event.AsLocatedEvent()->root_location();
  if (!slide_.IsShowing()) {
    content::WebContents* page = browser_view_->GetActiveWebContents();
    if (point.x() <= kEdge && point.y() >= 0 &&
        point.y() < browser_view_->height() &&
        !(page && page->IsFullscreen())) {
      Float(true);
    }
    return;
  }
  // The sidebar's right edge, in the window.
  gfx::Point right(region_->width(), 0);
  views::View::ConvertPointToWidget(region_, &right);
  if (point.x() <= right.x() + kLeaveMargin) {
    leave_timer_.Stop();
    return;
  }
  LeaveSoon();
}

void SidebarHide::AnimationProgressed(const gfx::Animation* animation) {
  if (animation == &dock_) {
    ApplySlideOut();
    return;
  }
  ApplyFloat();
}

void SidebarHide::AnimationEnded(const gfx::Animation* animation) {
  if (animation == &dock_) {
    Update();
    return;
  }
  ApplyFloat();
}

}  // namespace bro
