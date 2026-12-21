#include "bro/browser/ui/side_actions.h"

#include <algorithm>
#include <utility>

#include "base/functional/bind.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "bro/browser/ui/bro_design_tokens.h"
#include "bro/browser/ui/sidebar_rows.h"
#include "cc/paint/paint_flags.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/compositor/layer.h"
#include "ui/display/screen.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/rounded_corners_f.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/animation/animation_builder.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/widget/widget.h"

namespace bro {

namespace {

constexpr int kButtonSize = 32;
constexpr int kPadding = 4;
constexpr int kSpacing = 2;
constexpr int kWidth = kButtonSize + 2 * kPadding;
// Between the pill and its anchor (and the edge of the screen).
constexpr int kGap = 9;
static_assert(SideActions::kRoom == kWidth + 2 * kGap);

// A round button with one of Bro's line icons.
class ActionButton : public views::Button {
  METADATA_HEADER(ActionButton, views::Button)

 public:
  explicit ActionButton(SideActions::Action action)
      : views::Button(base::BindRepeating(
            [](const base::RepeatingClosure& run) {
              base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
                  FROM_HERE, run);
            },
            action.run)),
        icon_(action.icon),
        can_run_(action.enabled) {
    SetTooltipText(action.tooltip);
    GetViewAccessibility().SetName(action.tooltip);
    SetPreferredSize(gfx::Size(kButtonSize, kButtonSize));
    Refresh();
  }

  void Refresh() { SetEnabled(!can_run_ || can_run_.Run()); }

  // views::Button:
  void PaintButtonContents(gfx::Canvas* canvas) override {
    const bool dark = IsDarkTheme(this);
    const bool hovered =
        GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
    if (hovered) {
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setColor(dark ? tokens::kHoverStrongDark
                          : tokens::kHoverStrongLight);
      canvas->DrawCircle(gfx::RectF(GetLocalBounds()).CenterPoint(),
                         width() / 2.0f, flags);
    }
    SkColor color = dark ? tokens::kTextSecondaryDark
                         : tokens::kTextSecondaryLight;
    if (hovered) {
      color = dark ? tokens::kTextDark : tokens::kTextLight;
    } else if (!GetEnabled()) {
      color = SkColorSetA(color, SkColorGetA(color) * 2 / 5);
    }
    PaintIcon(canvas, icon_,
              gfx::RectF((width() - 16) / 2.0f, (height() - 16) / 2.0f, 16, 16),
              color);
  }

 private:
  const Icon icon_;
  const base::RepeatingCallback<bool()> can_run_;
};

BEGIN_METADATA(ActionButton)
END_METADATA

}  // namespace

// The pill: its buttons, one above the other.
class SideActionsView : public views::View {
  METADATA_HEADER(SideActionsView, views::View)

 public:
  explicit SideActionsView(std::vector<SideActions::Action> actions) {
    for (SideActions::Action& action : actions) {
      buttons_.push_back(
          AddChildView(std::make_unique<ActionButton>(std::move(action))));
    }
    SetNotifyEnterExitOnChild(true);
  }

  void SetShownCount(size_t count) {
    for (size_t i = 0; i < buttons_.size(); ++i) {
      buttons_[i]->SetVisible(i < count);
    }
    PreferredSizeChanged();
  }

  void Refresh() {
    for (ActionButton* button : buttons_) {
      button->Refresh();
    }
  }

  // views::View:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    int height = 2 * kPadding - kSpacing;
    for (const ActionButton* button : buttons_) {
      height += button->GetVisible() ? kButtonSize + kSpacing : 0;
    }
    return gfx::Size(kWidth, height);
  }
  void Layout(PassKey) override {
    int y = kPadding;
    for (ActionButton* button : buttons_) {
      if (button->GetVisible()) {
        button->SetBounds(kPadding, y, kButtonSize, kButtonSize);
        y += kButtonSize + kSpacing;
      }
    }
  }
  void OnMouseEntered(const ui::MouseEvent& event) override { Refresh(); }
  void OnPaint(gfx::Canvas* canvas) override {
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(IsDarkTheme(this) ? SkColorSetRGB(0x2C, 0x2D, 0x31)
                                     : SK_ColorWHITE);
    canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), kWidth / 2.0f, flags);
  }

 private:
  std::vector<raw_ptr<ActionButton>> buttons_;
};

BEGIN_METADATA(SideActionsView)
END_METADATA

SideActions::SideActions(views::Widget* anchor,
                         int header,
                         std::vector<Action> actions)
    : anchor_(anchor), header_(header) {
  observation_.Observe(anchor);
  auto view = std::make_unique<SideActionsView>(std::move(actions));
  view_ = view.get();
  widget_ = std::make_unique<views::Widget>();
  views::Widget::InitParams params(
      views::Widget::InitParams::CLIENT_OWNS_WIDGET,
      views::Widget::InitParams::TYPE_POPUP);
  params.parent = anchor->GetNativeView();
  params.opacity = views::Widget::InitParams::WindowOpacity::kTranslucent;
  params.shadow_type = views::Widget::InitParams::ShadowType::kDrop;
  params.rounded_corners = gfx::RoundedCornersF(kWidth / 2.0f);
  params.activatable = views::Widget::InitParams::Activatable::kNo;
  params.z_order = anchor->GetZOrderLevel();
  params.name = "BroSideActions";
  params.bounds = Bounds();
  widget_->Init(std::move(params));
  widget_->SetContentsView(std::move(view));
  if (ui::Layer* layer = widget_->GetLayer()) {
    layer->SetFillsBoundsOpaquely(false);
    layer->SetRoundedCornerRadius(gfx::RoundedCornersF(kWidth / 2.0f));
  }
  // With its anchor, which fades in too.
  view_->SetPaintToLayer();
  view_->layer()->SetFillsBoundsOpaquely(false);
  view_->layer()->SetOpacity(0);
  widget_->ShowInactive();
  views::AnimationBuilder()
      .Once()
      .SetDuration(base::Milliseconds(200))
      .SetOpacity(view_->layer(), 1, gfx::Tween::FAST_OUT_SLOW_IN_3);
}

SideActions::~SideActions() {
  view_ = nullptr;
  if (widget_) {
    widget_->CloseNow();
  }
}

void SideActions::SetShownCount(size_t count) {
  if (view_) {
    view_->SetShownCount(count);
    widget_->SetBounds(Bounds());
  }
}

void SideActions::SetGliding(bool gliding) {
  gliding_ = gliding;
  if (widget_) {
    widget_->SetBounds(Bounds());
  }
}

void SideActions::Refresh() {
  if (view_) {
    view_->Refresh();
  }
}

void SideActions::OnWidgetActivationChanged(views::Widget* widget,
                                            bool active) {
  Refresh();
}

void SideActions::OnWidgetBoundsChanged(views::Widget* widget,
                                        const gfx::Rect& new_bounds) {
  if (widget_) {
    widget_->SetBounds(Bounds());
  }
}

void SideActions::OnWidgetDestroying(views::Widget* widget) {
  observation_.Reset();
  view_ = nullptr;
  if (widget_) {
    widget_->CloseNow();
    widget_.reset();
  }
  anchor_ = nullptr;
}

gfx::Rect SideActions::Bounds() const {
  const gfx::Rect anchor = anchor_->GetWindowBoundsInScreen();
  const gfx::Rect screen = display::Screen::Get()
                               ->GetDisplayNearestWindow(
                                   anchor_->GetNativeWindow())
                               .bounds();
  gfx::Rect pill(gfx::Point(anchor.right() + kGap, anchor.y()),
                 view_->GetPreferredSize());
  if (gliding_) {
    const int over =
        std::clamp(anchor.right() + kRoom - screen.right(), 0, kRoom);
    pill.Offset(-over, (header_ + kGap) * over / kRoom);
    return pill;
  }
  if (pill.right() > screen.right()) {
    pill.set_x(anchor.x() - kGap - pill.width());
    if (pill.x() < screen.x()) {
      pill.set_x(anchor.right() - kGap - pill.width());
      pill.set_y(anchor.y() + header_ + kGap);
    }
  }
  return pill;
}

}  // namespace bro
