#include "bro/browser/ui/sidebar_view.h"

#include <memory>

#include "base/functional/bind.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "cc/paint/paint_flags.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/layer.h"
#include "ui/compositor/scoped_layer_animation_settings.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/scrollbar/base_scroll_bar_thumb.h"
#include "ui/views/controls/scrollbar/scroll_bar.h"
#include "ui/views/layout/fill_layout.h"

namespace bro {

namespace {

// The sidebar's scroll bar, as Arc's: a thin thumb over the list's right
// margin, whatever the system's setting (a mouse plugged in gives legacy
// scrollers, which take room and cut the rows' right ends). It shows while
// the list scrolls or under the pointer, then fades, as macOS's overlay one.
constexpr int kThickness = 10;    // The bar, over the list's 10 px margin.
constexpr int kThumbWidth = 6;    // The thumb, 2 px from the edge.
constexpr int kThumbHovered = 8;  // Under the pointer, a bit wider.
constexpr int kEdge = 2;
constexpr base::TimeDelta kFadeDelay = base::Milliseconds(900);
constexpr base::TimeDelta kFade = base::Milliseconds(250);

class ThinScrollBar;

class ThinThumb : public views::BaseScrollBarThumb {
  METADATA_HEADER(ThinThumb, views::BaseScrollBarThumb)

 public:
  explicit ThinThumb(views::ScrollBar* bar) : BaseScrollBarThumb(bar) {}

  // views::BaseScrollBarThumb:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(kThickness, 2 * kThickness);
  }
  void OnPaint(gfx::Canvas* canvas) override {
    const bool hovered = GetState() != views::Button::STATE_NORMAL;
    const int width = hovered ? kThumbHovered : kThumbWidth;
    const bool dark =
        GetColorProvider() &&
        color_utils::IsDark(
            GetColorProvider()->GetColor(ui::kColorWindowBackground));
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(SkColorSetA(dark ? SK_ColorWHITE : SK_ColorBLACK,
                               hovered ? 0x80 : 0x59));
    const gfx::RectF thumb(this->width() - kEdge - width, 2, width,
                           std::max(0, height() - 4));
    canvas->DrawRoundRect(thumb, width / 2.0f, flags);
  }
  void OnStateChanged() override;
};

BEGIN_METADATA(ThinThumb)
END_METADATA

class ThinScrollBar : public views::ScrollBar {
  METADATA_HEADER(ThinScrollBar, views::ScrollBar)

 public:
  ThinScrollBar() : views::ScrollBar(Orientation::kVertical) {
    SetNotifyEnterExitOnChild(true);
    SetPaintToLayer();
    layer()->SetFillsBoundsOpaquely(false);
    layer()->SetOpacity(0.0f);
    SetLayoutManager(std::make_unique<views::FillLayout>());
    SetThumb(new ThinThumb(this));
  }

  void Show() {
    hide_timer_.Stop();
    layer()->GetAnimator()->StopAnimating();
    layer()->SetOpacity(1.0f);
  }
  void StartHideCountdown() {
    if (IsMouseHovered()) {
      return;
    }
    hide_timer_.Start(FROM_HERE, kFadeDelay,
                      base::BindOnce(&ThinScrollBar::Hide,
                                     base::Unretained(this)));
  }

  // views::ScrollBar:
  bool OverlapsContent() const override { return true; }
  gfx::Rect GetTrackBounds() const override { return GetContentsBounds(); }
  int GetThickness() const override { return kThickness; }
  void Update(int viewport_size,
              int content_size,
              int contents_scroll_offset) override {
    const int previous = GetPosition();
    views::ScrollBar::Update(viewport_size, content_size,
                             contents_scroll_offset);
    // Scrolled (not a list just rebuilt at the same place): shown a while.
    if (GetPosition() != previous && content_size > viewport_size) {
      Show();
      StartHideCountdown();
    }
  }
  void OnMouseEntered(const ui::MouseEvent& event) override {
    if (GetVisible()) {
      Show();
    }
  }
  void OnMouseExited(const ui::MouseEvent& event) override {
    StartHideCountdown();
  }
 private:
  void Hide() {
    ui::ScopedLayerAnimationSettings settings(layer()->GetAnimator());
    settings.SetTransitionDuration(kFade);
    layer()->SetOpacity(0.0f);
  }

  base::OneShotTimer hide_timer_;
};

BEGIN_METADATA(ThinScrollBar)
END_METADATA

void ThinThumb::OnStateChanged() {
  SchedulePaint();
  auto* bar = static_cast<ThinScrollBar*>(parent());
  if (!bar) {
    return;
  }
  if (GetState() == views::Button::STATE_NORMAL) {
    bar->StartHideCountdown();
  } else {
    bar->Show();
  }
}

}  // namespace

std::unique_ptr<views::ScrollBar> CreateSidebarScrollBar() {
  return std::make_unique<ThinScrollBar>();
}

}  // namespace bro
