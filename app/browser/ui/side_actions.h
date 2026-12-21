#ifndef BRO_BROWSER_UI_SIDE_ACTIONS_H_
#define BRO_BROWSER_UI_SIDE_ACTIONS_H_

#include <memory>
#include <string>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/scoped_observation.h"
#include "bro/browser/ui/bro_icons.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/widget/widget_observer.h"

namespace views {
class Widget;
}

namespace bro {

class SideActionsView;

// The actions beside a page shown in a window or a card of its own (Little
// Bro, Lookout), like Arc's: close, make it a tab, open it next to the shown
// page. A small upright pill, right of `anchor`; on its left when the screen
// ends there, over its page when it fills the screen. It never takes the
// focus, and goes with `anchor`.
class SideActions : public views::WidgetObserver {
 public:
  struct Action {
    Icon icon;
    std::u16string tooltip;
    // Run after the click's own handling: it may delete this object.
    base::RepeatingClosure run;
    // Whether it can run now (null: always); dimmed otherwise.
    base::RepeatingCallback<bool()> enabled;
  };

  // The room it takes beside its anchor, gaps included.
  static constexpr int kRoom = 58;

  // `header`: the height of `anchor`'s header, left clear over the page.
  SideActions(views::Widget* anchor, int header, std::vector<Action> actions);
  SideActions(const SideActions&) = delete;
  SideActions& operator=(const SideActions&) = delete;
  ~SideActions() override;

  // Only the first `count` actions (a Little Bro without a page yet can only
  // be closed).
  void SetShownCount(size_t count);
  // While `anchor` is being enlarged, or put back: it stays against its right
  // edge, sliding over it as the screen's comes near, without changing sides.
  void SetGliding(bool gliding);
  // Asks again which actions can run.
  void Refresh();

  // views::WidgetObserver (the anchor):
  void OnWidgetActivationChanged(views::Widget* widget, bool active) override;
  void OnWidgetBoundsChanged(views::Widget* widget,
                             const gfx::Rect& new_bounds) override;
  void OnWidgetDestroying(views::Widget* widget) override;

 private:
  gfx::Rect Bounds() const;

  raw_ptr<views::Widget> anchor_;
  const int header_;
  bool gliding_ = false;
  std::unique_ptr<views::Widget> widget_;
  raw_ptr<SideActionsView> view_ = nullptr;
  base::ScopedObservation<views::Widget, views::WidgetObserver> observation_{
      this};
};

}  // namespace bro

#endif  // BRO_BROWSER_UI_SIDE_ACTIONS_H_
