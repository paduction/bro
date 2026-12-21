#include "bro/browser/ui/motion.h"

#import <AppKit/AppKit.h>
#import <QuartzCore/QuartzCore.h>

#include <set>
#include <utility>

#include "base/containers/unique_ptr_adapters.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/scoped_multi_source_observation.h"
#include "base/task/sequenced_task_runner.h"
#include "ui/compositor/compositor.h"
#include "ui/compositor/compositor_lock.h"
#include "ui/gfx/animation/animation.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"

namespace bro::motion {

namespace {

// A window on its way out.
class Leaving : public views::WidgetObserver {
 public:
  static void Start(std::unique_ptr<views::Widget> widget,
                    base::OnceClosure after) {
    auto leaving =
        std::make_unique<Leaving>(std::move(widget), std::move(after));
    Leaving* self = leaving.get();
    All().insert(std::move(leaving));
    self->Play();
  }

  Leaving(std::unique_ptr<views::Widget> widget, base::OnceClosure after)
      : widget_(std::move(widget)), after_(std::move(after)) {
    observations_.AddObservation(widget_.get());
    if (widget_->parent()) {
      observations_.AddObservation(widget_->parent());
    }
    // Its last image stays: no view paints from now on.
    if (ui::Compositor* compositor = widget_->GetCompositor()) {
      frozen_ = compositor->GetCompositorLock(nullptr, base::TimeDelta());
    }
  }

  ~Leaving() override {
    weak_factory_.InvalidateWeakPtrs();
    observations_.RemoveAllObservations();
    frozen_.reset();
    widget_.reset();
    if (after_) {
      std::move(after_).Run();
    }
  }

  // views::WidgetObserver: its own, or its parent's (its window goes too).
  void OnWidgetDestroying(views::Widget* widget) override {
    frozen_.reset();
    observations_.RemoveObservation(widget);
    if (widget != widget_.get()) {
      End();
    }
  }

 private:
  using Set = std::set<std::unique_ptr<Leaving>, base::UniquePtrComparator>;
  static Set& All() {
    static base::NoDestructor<Set> all;
    return *all;
  }

  void Play() {
    NSWindow* window = widget_->GetNativeWindow().GetNativeNSWindow();
    window.ignoresMouseEvents = YES;
    if (window.keyWindow && widget_->parent()) {
      [widget_->parent()->GetNativeWindow().GetNativeNSWindow() makeKeyWindow];
    }
    base::WeakPtr<Leaving> self = weak_factory_.GetWeakPtr();
    [NSAnimationContext
        runAnimationGroup:^(NSAnimationContext* context) {
          context.duration = kOut.InSecondsF();
          context.timingFunction = [CAMediaTimingFunction
              functionWithName:kCAMediaTimingFunctionEaseOut];
          window.animator.alphaValue = 0;
        }
        completionHandler:^{
          if (self) {
            self->End();
          }
        }];
  }

  void End() {
    auto it = All().find(this);
    if (it != All().end()) {
      // Out of the set first: `after` may start another.
      std::unique_ptr<Leaving> done = std::move(All().extract(it).value());
    }
  }

  std::unique_ptr<views::Widget> widget_;
  base::OnceClosure after_;
  std::unique_ptr<ui::CompositorLock> frozen_;
  base::ScopedMultiSourceObservation<views::Widget, views::WidgetObserver>
      observations_{this};
  base::WeakPtrFactory<Leaving> weak_factory_{this};
};

}  // namespace

void FadeIn(views::Widget* widget) {
  if (gfx::Animation::PrefersReducedMotion()) {
    return;
  }
  NSWindow* window = widget->GetNativeWindow().GetNativeNSWindow();
  window.alphaValue = 0;
  [NSAnimationContext runAnimationGroup:^(NSAnimationContext* context) {
    context.duration = kIn.InSecondsF();
    context.timingFunction =
        [CAMediaTimingFunction functionWithName:kCAMediaTimingFunctionEaseOut];
    window.animator.alphaValue = 1;
  }];
}

void FadeOut(std::unique_ptr<views::Widget> widget, base::OnceClosure after) {
  if (!widget) {
    if (after) {
      std::move(after).Run();
    }
    return;
  }
  const bool closing =
      widget->IsClosed() || (widget->parent() && widget->parent()->IsClosed());
  if (closing || !widget->IsVisible() ||
      gfx::Animation::PrefersReducedMotion()) {
    if (!closing) {
      widget->Hide();
    }
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(
            [](std::unique_ptr<views::Widget> widget, base::OnceClosure after) {
              widget.reset();
              if (after) {
                std::move(after).Run();
              }
            },
            std::move(widget), std::move(after)));
    return;
  }
  Leaving::Start(std::move(widget), std::move(after));
}

void FadeOut(std::unique_ptr<views::Widget> widget,
             std::unique_ptr<views::BubbleDialogDelegate> delegate) {
  if (delegate) {
    // Already closed as far as it knows.
    delegate->set_close_on_deactivate(false);
  }
  FadeOut(std::move(widget), base::DoNothingWithBoundArgs(std::move(delegate)));
}

}  // namespace bro::motion
