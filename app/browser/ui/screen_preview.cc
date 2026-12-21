#include "bro/browser/ui/screen_preview.h"

#include <array>
#include <memory>

#include "base/no_destructor.h"
#include "bro/browser/ui/ai_spinner.h"
#include "cc/paint/paint_flags.h"
#include "cc/paint/paint_shader.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/compositor/layer.h"
#include "ui/display/display.h"
#include "ui/display/screen.h"
#include "ui/gfx/canvas.h"
#include "ui/views/animation/animation_builder.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"

namespace bro {

namespace {

// How far the glow reaches into the screen, and its bright edge.
constexpr int kGlow = 90;
constexpr float kEdge = 4;

// The glow: along each edge, the spectrum fading inwards; a brighter line
// on the edge itself.
class PreviewView : public views::View {
  METADATA_HEADER(PreviewView, views::View)

 public:
  PreviewView() { SetCanProcessEventsWithinSubtree(false); }

  void OnPaint(gfx::Canvas* canvas) override {
    const gfx::RectF bounds(GetLocalBounds());
    // The colors run around the screen: violet at the top left, pink at the
    // bottom right.
    const SkColor4f top = AiSpinner::Spectrum(0.0f);
    const SkColor4f right = AiSpinner::Spectrum(0.3f);
    const SkColor4f bottom = AiSpinner::Spectrum(0.55f);
    const SkColor4f left = AiSpinner::Spectrum(0.8f);
    PaintEdge(canvas, top, {bounds.x(), bounds.y()},
              {bounds.x(), bounds.y() + kGlow},
              gfx::RectF(bounds.x(), bounds.y(), bounds.width(), kGlow));
    PaintEdge(canvas, bottom, {bounds.x(), bounds.bottom()},
              {bounds.x(), bounds.bottom() - kGlow},
              gfx::RectF(bounds.x(), bounds.bottom() - kGlow, bounds.width(),
                         kGlow));
    PaintEdge(canvas, left, {bounds.x(), bounds.y()},
              {bounds.x() + kGlow, bounds.y()},
              gfx::RectF(bounds.x(), bounds.y(), kGlow, bounds.height()));
    PaintEdge(canvas, right, {bounds.right(), bounds.y()},
              {bounds.right() - kGlow, bounds.y()},
              gfx::RectF(bounds.right() - kGlow, bounds.y(), kGlow,
                         bounds.height()));

    // The edge: the spectrum around the screen, as a line.
    const std::array<SkColor4f, 5> line = {top, right, bottom, left, top};
    const std::array<SkScalar, 5> stops = {0, 0.25f, 0.5f, 0.75f, 1};
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setStyle(cc::PaintFlags::kStroke_Style);
    flags.setStrokeWidth(kEdge);
    flags.setShader(cc::PaintShader::MakeSweepGradient(
        bounds.CenterPoint().x(), bounds.CenterPoint().y(), line.data(),
        stops.data(), line.size(), SkTileMode::kClamp, 0, 360));
    gfx::RectF edge = bounds;
    edge.Inset(kEdge / 2);
    // macOS's screen corners.
    canvas->DrawRoundRect(edge, 10, flags);
  }

 private:
  static void PaintEdge(gfx::Canvas* canvas,
                        const SkColor4f& color,
                        const SkPoint& from,
                        const SkPoint& to,
                        const gfx::RectF& rect) {
    const std::array<SkPoint, 2> points = {from, to};
    const std::array<SkColor4f, 3> colors = {
        SkColor4f{color.fR, color.fG, color.fB, 0.55f},
        SkColor4f{color.fR, color.fG, color.fB, 0.16f},
        SkColor4f{color.fR, color.fG, color.fB, 0}};
    const std::array<SkScalar, 3> stops = {0, 0.35f, 1};
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setShader(cc::PaintShader::MakeLinearGradient(
        points.data(), colors.data(), stops.data(), colors.size(),
        SkTileMode::kClamp));
    canvas->DrawRect(rect, flags);
  }
};

BEGIN_METADATA(PreviewView)
END_METADATA

std::unique_ptr<views::Widget>& Preview() {
  static base::NoDestructor<std::unique_ptr<views::Widget>> preview;
  return *preview;
}

int64_t& PreviewDisplay() {
  static int64_t display = display::kInvalidDisplayId;
  return display;
}

}  // namespace

void ShowScreenPreview(views::Widget* context, int64_t display_id) {
  if (!context) {
    return;
  }
  std::unique_ptr<views::Widget>& widget = Preview();
  if (widget && widget->IsVisible() && PreviewDisplay() == display_id) {
    return;
  }
  display::Display target;
  if (!display::Screen::Get()->GetDisplayWithDisplayId(display_id, &target)) {
    return;
  }
  HideScreenPreview();
  widget = std::make_unique<views::Widget>();
  views::Widget::InitParams params(
      views::Widget::InitParams::CLIENT_OWNS_WIDGET,
      views::Widget::InitParams::TYPE_POPUP);
  // Not a child of the window: macOS keeps a child window on its parent's
  // screen.
  params.context = context->GetNativeWindow();
  params.z_order = ui::ZOrderLevel::kFloatingUIElement;
  params.opacity = views::Widget::InitParams::WindowOpacity::kTranslucent;
  params.shadow_type = views::Widget::InitParams::ShadowType::kNone;
  params.activatable = views::Widget::InitParams::Activatable::kNo;
  params.accept_events = false;
  params.bounds = target.bounds();
  params.name = "BroScreenPreview";
  widget->Init(std::move(params));
  views::View* view = widget->SetContentsView(std::make_unique<PreviewView>());
  PreviewDisplay() = display_id;
  widget->ShowInactive();
  // Fades in (150 ms).
  view->SetPaintToLayer();
  view->layer()->SetFillsBoundsOpaquely(false);
  view->layer()->SetOpacity(0);
  views::AnimationBuilder()
      .Once()
      .SetDuration(base::Milliseconds(150))
      .SetOpacity(view->layer(), 1, gfx::Tween::EASE_OUT);
}

void HideScreenPreview() {
  if (Preview()) {
    Preview()->CloseNow();
    Preview().reset();
  }
  PreviewDisplay() = display::kInvalidDisplayId;
}

}  // namespace bro
