#include "bro/browser/ui/prompt_parts.h"

#include <utility>
#include <vector>

#include "base/no_destructor.h"
#include "bro/browser/ui/bro_design_tokens.h"
#include "cc/paint/paint_flags.h"
#include "cc/paint/paint_shader.h"
#include "third_party/skia/include/core/SkPath.h"
#include "third_party/skia/include/utils/SkParsePath.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/views/accessibility/view_accessibility.h"

namespace bro {

namespace {

bool IsDark(const views::View* view) {
  return view->GetColorProvider() &&
         color_utils::IsDark(view->GetColorProvider()->GetColor(
             ui::kColorWindowBackground));
}

}  // namespace

namespace {

// app/branding/glyph.svg (524 × 564): Bro's "B" without its shadow, the
// prototype's bro-glyph.svg.
constexpr char kGlyphBottom[] =
    "M0 405.11C0 317.357 70.4885 246.219 157.44 246.219H367.761C454.05 "
    "246.219 524 317.418 524 404.501C524 492.254 453.512 564 366.56 "
    "564H48.0734C21.5232 564 0 542.279 0 515.484V405.11Z";
constexpr char kGlyphTop[] =
    "M0.0436703 157.679C0.042887 70.5954 69.9935 0 156.282 0H339.816C402.4 "
    "0 453.134 51.2016 453.134 114.362C453.134 172.56 416.356 224.106 "
    "361.909 243.28C264.095 277.727 222.552 296.289 162.248 "
    "343.252C85.9312 402.684 41.073 474.852 5.46694 537.316C4.9006 538.31 "
    "1.19714 528.826 0.0469215 519.123L0.0436703 157.679Z";

struct Stop {
  float offset;
  SkColor color;
};

// A fill of the SVG: a solid color or a linear gradient (in its units), at
// `alpha`.
void FillGlyphPath(gfx::Canvas* canvas,
                   const SkPath& path,
                   SkPoint from,
                   SkPoint to,
                   std::initializer_list<Stop> stops,
                   float alpha) {
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  if (stops.size() == 1) {
    flags.setColor(stops.begin()->color);
  } else {
    std::vector<SkColor4f> colors;
    std::vector<SkScalar> offsets;
    for (const Stop& stop : stops) {
      colors.push_back(SkColor4f::FromColor(stop.color));
      offsets.push_back(stop.offset);
    }
    const SkPoint points[] = {from, to};
    flags.setShader(cc::PaintShader::MakeLinearGradient(
        points, colors.data(), offsets.data(), colors.size(),
        SkTileMode::kClamp));
  }
  flags.setAlphaf(alpha);
  canvas->DrawPath(path, flags);
}

}  // namespace

void PaintBroGlyph(gfx::Canvas* canvas, const gfx::RectF& bounds) {
  static const base::NoDestructor<std::pair<SkPath, SkPath>> paths([] {
    return std::pair(SkParsePath::FromSVGString(kGlyphBottom).value_or(SkPath()),
                     SkParsePath::FromSVGString(kGlyphTop).value_or(SkPath()));
  }());
  const auto& [bottom, top] = *paths;
  const float scale = std::min(bounds.width() / 524, bounds.height() / 564);
  gfx::ScopedCanvas scoped(canvas);
  canvas->sk_canvas()->translate(
      bounds.x() + (bounds.width() - 524 * scale) / 2,
      bounds.y() + (bounds.height() - 564 * scale) / 2);
  canvas->sk_canvas()->scale(scale, scale);

  const SkColor kPink = SkColorSetRGB(0xEB, 0xC7, 0xF9);
  const SkColor kBlue = SkColorSetRGB(0x11, 0x51, 0xF4);
  const SkColor kWhite = SK_ColorWHITE;
  const SkColor kGreyClear = SkColorSetARGB(0, 0x99, 0x99, 0x99);
  const SkPoint kBottomFrom = SkPoint::Make(566.064f, 277.755f);
  const SkPoint kBottomTo = SkPoint::Make(211.069f, 136.343f);
  const SkPoint kTopFrom = SkPoint::Make(401.413f, 231.058f);
  const SkPoint kTopTo = SkPoint::Make(19.5168f, 83.6329f);
  // The bottom lobe: grey, two pink to blue gradients and a white sheen.
  FillGlyphPath(canvas, bottom, {}, {}, {{0, SkColorSetRGB(0xD9, 0xD9, 0xD9)}},
                0.47f);
  FillGlyphPath(canvas, bottom, kBottomFrom, kBottomTo,
                {{0, SkColorSetARGB(0x38, 0xF3, 0xE0, 0xF2)},
                 {0.254808f, kPink},
                 {1, kBlue}},
                1);
  FillGlyphPath(canvas, bottom, SkPoint::Make(524, 413.6f),
                SkPoint::Make(163.449f, 417.173f),
                {{0, kWhite}, {1, kGreyClear}}, 0.4f);
  FillGlyphPath(canvas, bottom, kBottomFrom, kBottomTo,
                {{0, SkColorSetRGB(0xF8, 0xE9, 0xFF)},
                 {0.240385f, kPink},
                 {1, kBlue}},
                1);
  // The top lobe: pink to blue, then a white sheen.
  FillGlyphPath(canvas, top, kTopFrom, kTopTo, {{0, kPink}, {1, kBlue}}, 1);
  FillGlyphPath(canvas, top, kTopFrom, kTopTo, {{0, kPink}, {1, kBlue}}, 1);
  FillGlyphPath(canvas, top, SkPoint::Make(453.092f, 110.374f),
                SkPoint::Make(134.679f, 105.222f),
                {{0, kWhite}, {1, kGreyClear}}, 0.4f);
}

PromptGlyph::PromptGlyph() {
  SetPreferredSize(gfx::Size(36, 36));
}

void PromptGlyph::OnPaint(gfx::Canvas* canvas) {
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  // linear-gradient(135deg, oklch(0.93 0.04 265), oklch(0.94 0.04 320)).
  const SkPoint points[] = {SkPoint::Make(0, 0), SkPoint::Make(36, 36)};
  const SkColor4f colors[] = {
      SkColor4f::FromColor(SkColorSetRGB(0xDB, 0xE8, 0xFF)),
      SkColor4f::FromColor(SkColorSetRGB(0xF8, 0xE3, 0xFC))};
  flags.setShader(cc::PaintShader::MakeLinearGradient(points, colors, nullptr,
                                                      2, SkTileMode::kClamp));
  canvas->DrawRoundRect(gfx::RectF(0, 0, 36, 36), 10, flags);
  // The glyph, 18 × 19 in the prototype, centered.
  PaintBroGlyph(canvas, gfx::RectF(9, 8.5f, 18, 19));
}

BEGIN_METADATA(PromptGlyph)
END_METADATA

PromptButton::PromptButton(std::u16string text,
                           bool primary,
                           PressedCallback callback)
    : views::Button(std::move(callback)),
      text_(std::move(text)),
      primary_(primary) {
  GetViewAccessibility().SetName(text_);
  // padding 0 14px (primary), 0 12px.
  SetPreferredSize(gfx::Size(
      gfx::Canvas::GetStringWidth(text_, Font()) + (primary ? 28 : 24), 30));
}

void PromptButton::PaintButtonContents(gfx::Canvas* canvas) {
  const bool dark = IsDark(this);
  const bool hovered =
      GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  if (primary_ || hovered) {
    flags.setColor(primary_ ? (hovered ? kBroBlueHover : kBroBlue)
                            : (dark ? tokens::kHoverDark : tokens::kHoverLight));
    canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), 8, flags);
  }
  canvas->DrawStringRectWithFlags(
      text_, Font(),
      primary_ ? SK_ColorWHITE
               : (dark ? tokens::kTextSecondaryDark
                       : tokens::kTextSecondaryLight),
      GetLocalBounds(),
      gfx::Canvas::TEXT_ALIGN_CENTER | gfx::Canvas::NO_SUBPIXEL_RENDERING);
}

gfx::FontList PromptButton::Font() const {
  return gfx::FontList().DeriveWithSizeDelta(-1).DeriveWithWeight(
      primary_ ? gfx::Font::Weight::SEMIBOLD : gfx::Font::Weight::MEDIUM);
}

BEGIN_METADATA(PromptButton)
END_METADATA

}  // namespace bro
