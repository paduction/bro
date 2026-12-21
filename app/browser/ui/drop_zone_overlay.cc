#include "bro/browser/ui/drop_zone_overlay.h"

#include <utility>

#include "bro/browser/ui/bro_design_tokens.h"
#include "bro/browser/ui/bro_icons.h"
#include "cc/paint/paint_flags.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/text_utils.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"

namespace bro {

namespace {

constexpr int kChipHeight = 36;
constexpr int kChipPadding = 14;
constexpr float kRing = 1.5f;

}  // namespace

class DropZoneOverlay::ContentsView : public views::View {
 public:
  void Set(const gfx::Rect& highlight,
           std::u16string label,
           SkColor accent,
           bool dark) {
    highlight_ = highlight;
    label_ = std::move(label);
    accent_ = accent;
    dark_ = dark;
    SchedulePaint();
  }

  // views::View:
  void OnPaint(gfx::Canvas* canvas) override {
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    if (!highlight_.IsEmpty()) {
      // Accent at 14 % and a 1.5 px ring, the web zone's radius.
      gfx::RectF zone(highlight_);
      zone.Inset(kRing / 2);
      flags.setColor(SkColorSetA(accent_, 0x24));
      canvas->DrawRoundRect(zone, tokens::WebZoneRadius(), flags);
      flags.setStyle(cc::PaintFlags::kStroke_Style);
      flags.setStrokeWidth(kRing);
      flags.setColor(accent_);
      canvas->DrawRoundRect(zone, tokens::WebZoneRadius(), flags);
      flags.setStyle(cc::PaintFlags::kFill_Style);
    }
    if (label_.empty()) {
      return;
    }
    const gfx::FontList font =
        gfx::FontList().DeriveWithWeight(gfx::Font::Weight::MEDIUM);
    // Design: the split icon (15 px) 8 px before the label, for a split.
    const bool icon = !highlight_.IsEmpty();
    const int icon_space = icon ? 15 + 8 : 0;
    const int width =
        gfx::GetStringWidth(label_, font) + icon_space + 2 * kChipPadding;
    const gfx::Rect around = highlight_.IsEmpty() ? GetLocalBounds() : highlight_;
    const gfx::Rect chip(around.CenterPoint().x() - width / 2,
                         around.CenterPoint().y() - kChipHeight / 2, width,
                         kChipHeight);
    // A soft shadow under a popover-like chip.
    flags.setColor(SkColorSetARGB(0x22, 0, 0, 0));
    canvas->DrawRoundRect(gfx::RectF(chip) + gfx::Vector2dF(0, 2), 10, flags);
    flags.setColor(dark_ ? SkColorSetRGB(0x2C, 0x2D, 0x31) : SK_ColorWHITE);
    canvas->DrawRoundRect(gfx::RectF(chip), 10, flags);
    const SkColor text = dark_ ? tokens::kTextDark : tokens::kTextLight;
    if (icon) {
      PaintIcon(canvas, Icon::kSplit,
                gfx::RectF(chip.x() + kChipPadding,
                           chip.y() + (kChipHeight - 15) / 2.0f, 15, 15),
                text);
    }
    canvas->DrawStringRectWithFlags(
        label_, font, text,
        gfx::Rect(chip.x() + kChipPadding + icon_space, chip.y(),
                  chip.width() - 2 * kChipPadding - icon_space, chip.height()),
        gfx::Canvas::TEXT_ALIGN_LEFT);
  }

 private:
  gfx::Rect highlight_;
  std::u16string label_;
  SkColor accent_ = SK_ColorBLUE;
  bool dark_ = false;
};

DropZoneOverlay::DropZoneOverlay(views::View* anchor) : anchor_(anchor) {}

DropZoneOverlay::~DropZoneOverlay() = default;

void DropZoneOverlay::Show(const gfx::Rect& area,
                           const gfx::Rect& highlight,
                           const std::u16string& label,
                           SkColor accent,
                           bool dark) {
  if (!widget_) {
    if (!anchor_->GetWidget()) {
      return;
    }
    widget_ = std::make_unique<views::Widget>();
    views::Widget::InitParams params(
        views::Widget::InitParams::CLIENT_OWNS_WIDGET,
        views::Widget::InitParams::TYPE_POPUP);
    params.parent = anchor_->GetWidget()->GetNativeView();
    params.opacity = views::Widget::InitParams::WindowOpacity::kTranslucent;
    params.shadow_type = views::Widget::InitParams::ShadowType::kNone;
    params.activatable = views::Widget::InitParams::Activatable::kNo;
    params.accept_events = false;
    params.bounds = area;
    params.name = "BroDropZoneOverlay";
    widget_->Init(std::move(params));
    contents_ = widget_->SetContentsView(std::make_unique<ContentsView>());
  }
  widget_->SetBounds(area);
  contents_->Set(highlight - area.OffsetFromOrigin(), label, accent, dark);
  if (!widget_->IsVisible()) {
    widget_->ShowInactive();
  }
}

void DropZoneOverlay::Hide() {
  if (widget_) {
    widget_->Hide();
  }
}

}  // namespace bro
