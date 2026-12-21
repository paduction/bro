#ifndef BRO_BROWSER_UI_FOCUS_UI_H_
#define BRO_BROWSER_UI_FOCUS_UI_H_

#include <memory>

#include "base/callback_list.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/timer/timer.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"

class BrowserView;

namespace bro {

class PopoverFrame;
class SidebarHide;
class SpacesController;

// A window in the focus mode (bro/browser/focus/focus_session.h), owned by
// its sidebar:
// - while it works, the window shows only its page: the sidebar goes (and
//   the window buttons), and floats back over the page from the window's
//   left edge (sidebar_hide.h);
// - a pill at the top of the window says where it stands ("Focus · 18:32",
//   "Pause · 4:12", "Pause terminée"); a click on it: add 5 minutes, go on,
//   end;
// - at the end of a work period or a break: a chime, the Dock icon bounces.
class FocusWindow : public views::WidgetObserver {
 public:
  FocusWindow(BrowserView* browser_view,
              SidebarHide* sidebar_hide,
              SpacesController* controller);
  FocusWindow(const FocusWindow&) = delete;
  FocusWindow& operator=(const FocusWindow&) = delete;
  ~FocusWindow() override;

  // ⌃⇧F: starts a work period of the chosen length, or ends the focus.
  void Toggle();
  // The pill's menu (tests).
  void ShowMenu();

  // views::WidgetObserver (the browser window):
  void OnWidgetBoundsChanged(views::Widget* widget,
                             const gfx::Rect& new_bounds) override;
  void OnWidgetDestroying(views::Widget* widget) override;

 private:
  class Pill;

  void StartTest();
  void Update();
  void OnPeriodEnd();
  void SetHidden(bool hidden);
  void UpdatePill();
  gfx::Rect PillBounds() const;

  const raw_ptr<BrowserView> browser_view_;
  const raw_ptr<SidebarHide> sidebar_hide_;
  const raw_ptr<SpacesController> controller_;
  std::unique_ptr<views::Widget> pill_widget_;
  raw_ptr<PopoverFrame> pill_frame_ = nullptr;
  raw_ptr<Pill> pill_ = nullptr;
  base::RepeatingTimer tick_;
  base::CallbackListSubscription session_subscription_;
  base::CallbackListSubscription period_end_subscription_;
  base::ScopedObservation<views::Widget, views::WidgetObserver>
      window_observation_{this};
  base::WeakPtrFactory<FocusWindow> weak_factory_{this};
};

// Mac: hides (or shows again) `widget`'s window buttons, and plays the end
// chime (focus_ui_mac.mm).
void SetWindowButtonsHidden(views::Widget* widget, bool hidden);
void PlayFocusChime();

}  // namespace bro

#endif  // BRO_BROWSER_UI_FOCUS_UI_H_
