#include "bro/browser/ui/drag_ghost.h"

#include <algorithm>
#include <utility>

#include "bro/browser/ui/bro_design_tokens.h"
#include "bro/browser/ui/bro_icons.h"
#include "cc/paint/paint_flags.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/gfx/text_utils.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"

namespace bro {

namespace {

constexpr int kChipHeight = 32;
constexpr int kMaxTextWidth = 220;
// Room around the chip for its tilt and shadow.
constexpr int kMargin = 16;
// The chip's left edge sits just right of the pointer, its middle on it.
constexpr gfx::Vector2d kPointerOffset(14, -kChipHeight / 2);
// Or under the row the pointer is on.
constexpr gfx::Vector2d kPointerOffsetBelow(14, 24);
// Popover background (BroMenu's).
constexpr SkColor kPopLight = SkColorSetRGB(0xF9, 0xFA, 0xFB);
constexpr SkColor kPopDark = SkColorSetRGB(0x26, 0x27, 0x2A);

// Dropped there, a new window: after the title, its icon (14 px) on a 22 px
// square of the accent at 16 %, 10 px from the title.
constexpr int kBadgeSize = 22;

int BadgeWidth(bool new_window) {
  return new_window ? 10 + kBadgeSize : 0;
}

int ChipWidth(const std::u16string& title, bool new_window) {
  // padding 0 12px 0 8px; 16 px icon; 8 px gap.
  return 8 + 16 + 8 +
         std::min(kMaxTextWidth, gfx::GetStringWidth(title, gfx::FontList())) +
         BadgeWidth(new_window) + 12;
}

}  // namespace

class DragGhost::ContentsView : public views::View {
 public:
  void Set(ui::ImageModel favicon,
           std::u16string title,
           SkColor accent,
           bool dark,
           bool new_window) {
    favicon_ = std::move(favicon);
    title_ = std::move(title);
    accent_ = accent;
    dark_ = dark;
    new_window_ = new_window;
    SchedulePaint();
  }

  void OnPaint(gfx::Canvas* canvas) override {
    const gfx::RectF chip(kMargin, kMargin, ChipWidth(title_, new_window_),
                          kChipHeight);
    gfx::ScopedCanvas scoped(canvas);
    // transform: rotate(-1.5deg), around the chip's center.
    const gfx::PointF center = chip.CenterPoint();
    canvas->Translate(gfx::Vector2d(center.x(), center.y()));
    canvas->sk_canvas()->rotate(-1.5f);
    canvas->Translate(gfx::Vector2d(-center.x(), -center.y()));

    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    // --popsh: a 0.5 px ring and a soft drop shadow, approximated.
    for (int i = 3; i >= 1; --i) {
      flags.setColor(SkColorSetA(SK_ColorBLACK, dark_ ? 0x22 : 0x10));
      gfx::RectF shadow = chip + gfx::Vector2dF(0, 2.0f * i);
      shadow.Outset(i);
      canvas->DrawRoundRect(shadow, 8 + i, flags);
    }
    // With the badge, the ring in the accent.
    flags.setColor(new_window_ ? accent_
                   : dark_     ? SkColorSetARGB(0x1F, 0xFF, 0xFF, 0xFF)
                               : SkColorSetARGB(0x24, 0, 0, 0));
    gfx::RectF ring = chip;
    ring.Outset(0.5f);
    canvas->DrawRoundRect(ring, 8.5f, flags);
    // opacity: 0.96
    flags.setColor(SkColorSetA(dark_ ? kPopDark : kPopLight, 0xF5));
    canvas->DrawRoundRect(chip, 8, flags);

    const gfx::Rect icon(chip.x() + 8, chip.y() + (kChipHeight - 16) / 2, 16,
                         16);
    if (!favicon_.IsEmpty()) {
      canvas->DrawImageInt(favicon_.Rasterize(GetColorProvider()), icon.x(),
                           icon.y());
    } else {
      flags.setColor(accent_);
      canvas->DrawRoundRect(gfx::RectF(icon), tokens::kRadiusFavicon, flags);
      canvas->DrawStringRectWithFlags(
          title_.empty() ? u"·" : title_.substr(0, 1),
          gfx::FontList().DeriveWithSizeDelta(-3).DeriveWithWeight(
              gfx::Font::Weight::SEMIBOLD),
          SK_ColorWHITE, icon,
          gfx::Canvas::TEXT_ALIGN_CENTER | gfx::Canvas::NO_SUBPIXEL_RENDERING);
    }
    const int title_width =
        std::min(kMaxTextWidth, gfx::GetStringWidth(title_, gfx::FontList()));
    canvas->DrawStringRectWithFlags(
        title_, gfx::FontList(), dark_ ? tokens::kTextDark : tokens::kTextLight,
        gfx::Rect(icon.right() + 8, chip.y(), title_width, kChipHeight),
        gfx::Canvas::TEXT_ALIGN_LEFT | gfx::Canvas::NO_SUBPIXEL_RENDERING);
    if (!new_window_) {
      return;
    }
    const gfx::RectF badge(icon.right() + 8 + title_width + 10,
                           chip.y() + (kChipHeight - kBadgeSize) / 2.0f,
                           kBadgeSize, kBadgeSize);
    flags.setColor(SkColorSetA(accent_, 0x29));
    canvas->DrawRoundRect(badge, 6, flags);
    PaintIcon(canvas, Icon::kNewWindow,
              gfx::RectF(badge.x() + 4, badge.y() + 4, 14, 14), accent_);
  }

 private:
  ui::ImageModel favicon_;
  std::u16string title_;
  SkColor accent_ = SK_ColorGRAY;
  bool dark_ = false;
  bool new_window_ = false;
};

DragGhost::DragGhost(views::View* anchor) : anchor_(anchor) {}

DragGhost::~DragGhost() = default;

void DragGhost::Show(const gfx::Point& point,
                     const ui::ImageModel& favicon,
                     const std::u16string& title,
                     SkColor accent,
                     bool dark,
                     bool new_window,
                     bool below) {
  if (!widget_) {
    if (!anchor_->GetWidget()) {
      return;
    }
    widget_ = std::make_unique<views::Widget>();
    views::Widget::InitParams params(
        views::Widget::InitParams::CLIENT_OWNS_WIDGET,
        views::Widget::InitParams::TYPE_POPUP);
    // Not a child of the window: macOS keeps a child window on its
    // parent's screen, and the tab is dragged onto another.
    params.context = anchor_->GetWidget()->GetNativeWindow();
    params.z_order = ui::ZOrderLevel::kFloatingUIElement;
    params.opacity = views::Widget::InitParams::WindowOpacity::kTranslucent;
    params.shadow_type = views::Widget::InitParams::ShadowType::kNone;
    params.activatable = views::Widget::InitParams::Activatable::kNo;
    params.accept_events = false;
    params.name = "BroDragGhost";
    widget_->Init(std::move(params));
    contents_ = widget_->SetContentsView(std::make_unique<ContentsView>());
  }
  const gfx::Size size(ChipWidth(title, new_window) + 2 * kMargin,
                       kChipHeight + 2 * kMargin);
  contents_->Set(favicon, title, accent, dark, new_window);
  widget_->SetBounds(gfx::Rect(
      point + (below ? kPointerOffsetBelow : kPointerOffset) -
          gfx::Vector2d(kMargin, kMargin),
      size));
  if (!widget_->IsVisible()) {
    widget_->ShowInactive();
  }
}

void DragGhost::Hide() {
  if (widget_) {
    widget_->Hide();
  }
}

}  // namespace bro
