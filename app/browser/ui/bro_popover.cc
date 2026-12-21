#include "bro/browser/ui/bro_popover.h"

#include <algorithm>
#include <utility>

#include "bro/browser/ui/motion.h"
#include "cc/paint/paint_flags.h"
#include "third_party/skia/include/core/SkPath.h"
#include "third_party/skia/include/core/SkPathBuilder.h"
#include "third_party/skia/include/core/SkRRect.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/display/screen.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/gfx/shadow_value.h"
#include "ui/gfx/skia_paint_util.h"

namespace bro {

namespace {

bool IsDark(const views::View* view) {
  return view->GetColorProvider() &&
         color_utils::IsDark(view->GetColorProvider()->GetColor(
             ui::kColorWindowBackground));
}

}  // namespace

PopoverFrame::PopoverFrame(std::unique_ptr<views::View> contents,
                           int radius,
                           const gfx::Insets& padding)
    : radius_(radius), padding_(padding) {
  contents_ = AddChildView(std::move(contents));
}

PopoverFrame::PopoverFrame(std::unique_ptr<views::View> contents,
                           int radius,
                           const gfx::Insets& padding,
                           Pill pill)
    : PopoverFrame(std::move(contents), radius, padding) {
  pill_ = pill.fill;
}

PopoverFrame::~PopoverFrame() = default;

void PopoverFrame::SetLeftArrow(std::optional<int> y) {
  if (arrow_y_ != y) {
    arrow_y_ = y;
    SchedulePaint();
  }
}

gfx::Size PopoverFrame::CardSize(int width) const {
  if (width <= 0) {
    width = contents_->GetPreferredSize().width() + padding_.width();
  }
  const int inner = width - padding_.width();
  return gfx::Size(width,
                   contents_->GetHeightForWidth(inner) + padding_.height());
}

gfx::Size PopoverFrame::CalculatePreferredSize(
    const views::SizeBounds& available_size) const {
  gfx::Size size = CardSize();
  size.Enlarge(kShadowMargins.width(), kShadowMargins.height());
  return size;
}

void PopoverFrame::Layout(PassKey) {
  gfx::Rect card = GetLocalBounds();
  card.Inset(kShadowMargins);
  card.Inset(padding_);
  contents_->SetBoundsRect(card);
}

void PopoverFrame::OnPaint(gfx::Canvas* canvas) {
  const bool dark = IsDark(this);
  gfx::RectF card(GetLocalBounds());
  card.Inset(gfx::InsetsF(kShadowMargins));
  // box-shadow: 0 12px 36px oklch(0 0 0 / .18) (.55 on dark); the pill's
  // 0 8px 24px oklch(0 0 0 / .22).
  cc::PaintFlags shadow;
  shadow.setAntiAlias(true);
  shadow.setColor(SK_ColorBLACK);
  shadow.setLooper(gfx::CreateShadowDrawLooper({
      pill_ ? gfx::ShadowValue(gfx::Vector2d(0, 8), 24,
                               SkColorSetARGB(0x38, 0, 0, 0))
            : gfx::ShadowValue(gfx::Vector2d(0, 12), 36,
                               dark ? SkColorSetARGB(0x8C, 0, 0, 0)
                                    : SkColorSetARGB(0x2E, 0, 0, 0))}));
  // The arrow: 7 px out of the card's left edge, 16 px tall, its tip
  // rounded a little; inside the card's straight part.
  std::optional<SkPath> arrow;
  if (arrow_y_ && !pill_) {
    const float y = std::clamp(card.y() + *arrow_y_, card.y() + radius_ + 8,
                               card.bottom() - radius_ - 8);
    const float x = card.x();
    SkPathBuilder builder;
    builder.moveTo(x + 1, y - 8);
    builder.lineTo(x - 6, y - 1);
    builder.quadTo(x - 7, y, x - 6, y + 1);
    builder.lineTo(x + 1, y + 8);
    builder.close();
    arrow = builder.detach();
  }
  const SkPath shape = [&] {
    SkPathBuilder builder;
    builder.addRRect(
        SkRRect::MakeRectXY(gfx::RectFToSkRect(card), radius_, radius_));
    if (arrow) {
      builder.addPath(*arrow);
    }
    return builder.detach();
  }();
  {
    // The shadow alone: the card is translucent, the looper's own copy of
    // the shape is cleared below it.
    canvas->SaveLayerAlpha(0xFF);
    canvas->DrawPath(shape, shadow);
    cc::PaintFlags clear;
    clear.setAntiAlias(true);
    clear.setBlendMode(SkBlendMode::kClear);
    canvas->DrawPath(shape, clear);
    canvas->Restore();
  }
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  if (pill_) {
    flags.setColor(*pill_);
    canvas->DrawRoundRect(card, radius_, flags);
    return;
  }
  // The material: oklch(0.985 0.003 260 / .97), oklch(0.27 0.006 260 / .97)
  // on dark.
  flags.setColor(dark ? SkColorSetARGB(0xF7, 0x25, 0x27, 0x29)
                      : SkColorSetARGB(0xF7, 0xF9, 0xFA, 0xFC));
  canvas->DrawRoundRect(card, radius_, flags);
  // 0 0 0 0.5px oklch(0 0 0 / .14) (white / .12 on dark).
  flags.setStyle(cc::PaintFlags::kStroke_Style);
  flags.setStrokeWidth(0.5f);
  flags.setColor(dark ? SkColorSetARGB(0x1F, 0xFF, 0xFF, 0xFF)
                      : SkColorSetARGB(0x24, 0, 0, 0));
  gfx::RectF ring = card;
  ring.Outset(0.25f);
  canvas->DrawRoundRect(ring, radius_ + 0.25f, flags);
  if (arrow) {
    // Over the ring where it joins the card, then its two edges ringed.
    flags.setStyle(cc::PaintFlags::kFill_Style);
    flags.setColor(dark ? SkColorSetARGB(0xFF, 0x25, 0x27, 0x29)
                        : SkColorSetARGB(0xFF, 0xF9, 0xFA, 0xFC));
    canvas->DrawPath(*arrow, flags);
    const float y = std::clamp(card.y() + *arrow_y_, card.y() + radius_ + 8,
                               card.bottom() - radius_ - 8);
    const float x = card.x() - 0.25f;
    SkPathBuilder edges;
    edges.moveTo(x + 0.25f, y - 8.25f);
    edges.lineTo(x - 6, y - 1);
    edges.quadTo(x - 7, y, x - 6, y + 1);
    edges.lineTo(x + 0.25f, y + 8.25f);
    flags.setStyle(cc::PaintFlags::kStroke_Style);
    flags.setColor(dark ? SkColorSetARGB(0x1F, 0xFF, 0xFF, 0xFF)
                        : SkColorSetARGB(0x24, 0, 0, 0));
    canvas->DrawPath(edges.detach(), flags);
  }
}

BEGIN_METADATA(PopoverFrame)
END_METADATA

gfx::Rect PopoverWindowBounds(const gfx::Rect& card) {
  gfx::Rect bounds = card;
  bounds.Inset(-PopoverFrame::kShadowMargins);
  return bounds;
}

std::unique_ptr<views::Widget> ShowPopover(views::Widget* parent,
                                           std::unique_ptr<PopoverFrame> frame,
                                           const gfx::Rect& card,
                                           bool activatable,
                                           const char* name) {
  views::Widget::InitParams params(
      views::Widget::InitParams::CLIENT_OWNS_WIDGET,
      views::Widget::InitParams::TYPE_POPUP);
  params.parent = parent->GetNativeView();
  params.opacity = views::Widget::InitParams::WindowOpacity::kTranslucent;
  params.shadow_type = views::Widget::InitParams::ShadowType::kNone;
  params.activatable = activatable
                           ? views::Widget::InitParams::Activatable::kYes
                           : views::Widget::InitParams::Activatable::kNo;
  params.z_order = parent->GetZOrderLevel();
  params.name = name;
  auto widget = std::make_unique<views::Widget>();
  widget->Init(std::move(params));
  views::View* view = widget->SetContentsView(std::move(frame));
  widget->SetBounds(PopoverWindowBounds(card));
  if (activatable) {
    widget->Show();
  } else {
    widget->ShowInactive();
  }
  // From where it was asked for: the pointer, or the card's edge nearest it.
  const gfx::Point pointer = display::Screen::Get()->GetCursorScreenPoint() -
                             PopoverWindowBounds(card).OffsetFromOrigin();
  const gfx::Insets& margins = PopoverFrame::kShadowMargins;
  motion::Grow(view, gfx::PointF(std::clamp(pointer.x(), margins.left(),
                                            margins.left() + card.width()),
                                 std::clamp(pointer.y(), margins.top(),
                                            margins.top() + card.height())));
  return widget;
}

}  // namespace bro
