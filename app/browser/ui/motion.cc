#include "bro/browser/ui/motion.h"

#include <algorithm>
#include <utility>

#include "base/functional/bind.h"
#include "ui/compositor/layer.h"
#include "ui/compositor/layer_animator.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/tween.h"
#include "ui/gfx/geometry/transform.h"
#include "ui/views/animation/animation_builder.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/view.h"
#include "ui/views/view_tracker.h"

namespace bro::motion {

namespace {

// From `start` and transparent, to its place.
void Play(const std::vector<views::View*>& views,
          const gfx::Transform& start,
          base::TimeDelta duration) {
  if (gfx::Animation::PrefersReducedMotion()) {
    return;
  }
  // Those given a layer for the movement: without one at rest.
  using Trackers = std::vector<std::unique_ptr<views::ViewTracker>>;
  auto lent = std::make_unique<Trackers>();
  std::vector<views::View*> moving;
  for (views::View* view : views) {
    if (!view->GetVisible()) {
      continue;
    }
    if (view->layer()) {
      // Already moving: from the beginning again (its layer goes, if lent).
      view->layer()->GetAnimator()->AbortAllAnimations();
    }
    if (!view->layer()) {
      view->SetPaintToLayer();
      view->layer()->SetFillsBoundsOpaquely(false);
      lent->push_back(std::make_unique<views::ViewTracker>(view));
    }
    view->layer()->SetOpacity(0);
    view->layer()->SetTransform(start);
    moving.push_back(view);
  }
  if (moving.empty()) {
    return;
  }
  auto give_back = base::BindRepeating(
      [](const Trackers* lent) {
        for (const auto& tracker : *lent) {
          if (views::View* view = tracker->view(); view && view->layer()) {
            view->DestroyLayer();
          }
        }
      },
      base::Owned(std::move(lent)));
  views::AnimationBuilder builder;
  views::AnimationSequenceBlock& block =
      builder.OnEnded(base::BindOnce(give_back))
          .OnAborted(base::BindOnce(give_back))
          .Once()
          .SetDuration(duration);
  for (views::View* view : moving) {
    block.SetOpacity(view, 1, gfx::Tween::EASE_OUT)
        .SetTransform(view, gfx::Transform(), gfx::Tween::FAST_OUT_SLOW_IN_3);
  }
}

}  // namespace

void Enter(views::View* view,
           const gfx::Vector2d& from,
           base::TimeDelta duration) {
  EnterTogether({view}, from, duration);
}

void EnterTogether(const std::vector<views::View*>& views,
                   const gfx::Vector2d& from,
                   base::TimeDelta duration) {
  gfx::Transform start;
  start.Translate(from.x(), from.y());
  Play(views, start, duration);
}

void Grow(views::View* view,
          const gfx::PointF& pivot,
          base::TimeDelta duration) {
  gfx::Transform start;
  start.Translate(pivot.x(), pivot.y());
  start.Scale(0.96f, 0.96f);
  start.Translate(-pivot.x(), -pivot.y());
  Play({view}, start, duration);
}

void FadeHover(views::Button* button) {
  button->SetAnimateOnStateChange(true);
  button->SetAnimationDuration(base::Milliseconds(120));
}

SkColor Part(SkColor color, double part) {
  return SkColorSetA(color, static_cast<U8CPU>(SkColorGetA(color) *
                                               std::clamp(part, 0.0, 1.0)));
}

}  // namespace bro::motion
