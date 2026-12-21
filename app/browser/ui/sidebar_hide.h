#ifndef BRO_BROWSER_UI_SIDEBAR_HIDE_H_
#define BRO_BROWSER_UI_SIDEBAR_HIDE_H_

#include <memory>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/timer/timer.h"
#include "ui/events/event_observer.h"
#include "ui/gfx/animation/animation_delegate.h"
#include "ui/gfx/animation/slide_animation.h"
#include "ui/views/focus/focus_manager.h"

class BrowserView;
class PrefService;

namespace views {
class EventMonitor;
class View;
class ViewDecoration;
}  // namespace views

namespace bro {

// The hidden sidebar (Arc's): the page takes the whole window and the window
// buttons go; the pointer at the window's left edge brings the sidebar back,
// floating over the page (and the window buttons with it), until the pointer
// leaves it. Hidden by the user (the header's sidebar button, ⌘S;
// remembered for the next windows) or by the focus mode (focus_ui.h).
//
// The browser layout reads it on the sidebar's region: kSidebarHiddenKey and
// kSidebarFloatKey (sidebar_state.h).
class SidebarHide : public ui::EventObserver,
                    public gfx::AnimationDelegate,
                    public views::FocusChangeListener {
 public:
  // `region`: Chromium's vertical tab strip region, which hosts `sidebar`.
  SidebarHide(BrowserView* browser_view,
              views::View* region,
              views::View* sidebar,
              PrefService* prefs);
  SidebarHide(const SidebarHide&) = delete;
  SidebarHide& operator=(const SidebarHide&) = delete;
  ~SidebarHide() override;

  bool IsHidden() const { return by_user_ || by_focus_; }
  bool IsHiddenByUser() const { return by_user_; }
  // Floating over the page, or on its way in or out.
  bool IsFloating() const;

  // The header's button and ⌘S: hides the sidebar, or brings it back for
  // good (from where it floats, too).
  void Toggle();
  void SetHiddenForFocus(bool hidden);

  // While this answers true, the floating sidebar stays (a drag from it, its
  // menus, typing in its address field).
  void SetKeepOpenCallback(base::RepeatingCallback<bool()> keep_open);

  // Runs when the sidebar is hidden or back, and once it is done sliding (not
  // when it floats).
  void SetChangedCallback(base::RepeatingClosure changed) {
    changed_ = std::move(changed);
  }

  // The sidebar comes in (or goes) now, without waiting for the pointer. In,
  // it is laid out at once (something in it is about to take the focus: ⌘L).
  void Float(bool in);

  // Applies the state to the window (once it is shown, and on each change).
  void Update();

  // ui::EventObserver (the window's pointer moves):
  void OnEvent(const ui::Event& event) override;

  // gfx::AnimationDelegate:
  void AnimationProgressed(const gfx::Animation* animation) override;
  void AnimationEnded(const gfx::Animation* animation) override;

  // views::FocusChangeListener: the focus going into the hidden sidebar
  // brings it in; while it is there, the sidebar stays.
  void OnWillChangeFocus(views::View* focused_before,
                         views::View* focused_now) override {}
  void OnDidChangeFocus(views::View* focused_before,
                        views::View* focused_now) override;

 private:
  // Slides the docked sidebar out of the window (`hidden`) or back in,
  // when the change came from the docked sidebar (or brings it back to it).
  void SlideDock(bool was_docked, bool was_floating);
  void ApplySlideOut();
  void ApplyFloat();
  bool KeepsOpen() const;
  // Goes after kLeaveDelay, unless kept open or the pointer is back on it.
  void LeaveSoon();
  bool HasFocus() const;

  const raw_ptr<BrowserView> browser_view_;
  const raw_ptr<views::View> region_;
  const raw_ptr<views::View> sidebar_;
  const raw_ptr<PrefService> prefs_;
  bool by_user_ = false;
  bool by_focus_ = false;
  // The floating sidebar's way in (1) or out (0).
  gfx::SlideAnimation slide_{this};
  // The docked sidebar's way back in (1) or out (0), when hidden or shown
  // for good; at rest otherwise.
  gfx::SlideAnimation dock_{this};
  base::OneShotTimer leave_timer_;
  base::RepeatingCallback<bool()> keep_open_;
  base::RepeatingClosure changed_;
  std::unique_ptr<views::EventMonitor> monitor_;
  std::unique_ptr<views::ViewDecoration> shadow_;
  raw_ptr<views::FocusManager> focus_manager_ = nullptr;
};

}  // namespace bro

#endif  // BRO_BROWSER_UI_SIDEBAR_HIDE_H_
