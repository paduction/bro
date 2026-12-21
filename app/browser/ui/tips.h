#ifndef BRO_BROWSER_UI_TIPS_H_
#define BRO_BROWSER_UI_TIPS_H_

#include <memory>
#include <optional>
#include <string>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/time/time.h"
#include "base/timer/timer.h"

class PrefService;

namespace views {
class View;
class Widget;
}  // namespace views

namespace bro {

// Tips at the right moment: the first time a situation comes up, a small
// bubble beside the sidebar points at what helps there (a favorite's tile,
// "Ranger"'s line, a tab's row...). Each tip shows once, ever; one a day at
// most; never while the onboarding has not been seen, nor when turned off in
// the settings. A tip whose feature the user found alone is never shown.
enum class TipId {
  // Several of today's tabs of a favorite's site: drag them onto it.
  kFavoriteGroup,
  // A favorite with several pages shown: click again for the next one.
  kFavoritePages,
  // Back and forth between two tabs: side by side.
  kSplit,
  // Many of today's tabs: "Ranger".
  kTidy,
  // "Nouvel onglet" clicked several times: ⌘T.
  kCommandBar,
};

struct TipContent {
  std::u16string title;
  std::u16string text;
  // A button doing it for the user (empty: "Compris" only).
  std::u16string action;
  base::OnceClosure run;
};

// The tips of one window's sidebar.
class Tips {
 public:
  // `sidebar`: the bubble shows to its right, over the page.
  Tips(views::View* sidebar, PrefService* prefs);
  Tips(const Tips&) = delete;
  Tips& operator=(const Tips&) = delete;
  ~Tips();

  // Whether `id` may show now (in any window: one bubble at a time).
  bool CanShow(TipId id) const;
  // Shows `id` beside the view `anchor` returns (asked again as the sidebar
  // changes; the bubble closes when it returns null), and remembers it.
  void Show(TipId id,
            base::RepeatingCallback<views::View*()> anchor,
            TipContent content);
  // Says something once, beside the sidebar's bottom, whatever the tips'
  // settings; false when a bubble already shows.
  bool ShowNotice(TipContent content);
  // The user did it: the tip is closed if shown, and never shows.
  void Done(TipId id);
  void Close();
  bool IsShowing() const { return widget_ != nullptr; }

  // Development aid: --bro-tips-test shows a tip whenever its situation
  // comes up (seen ones, several a day, without the onboarding).
  static bool IsTest();

 private:
  void Open(base::RepeatingCallback<views::View*()> anchor, TipContent content);
  void MarkSeen(TipId id);
  bool Seen(TipId id) const;
  // Follows the anchor (the sidebar's rows move, scroll, are rebuilt).
  void Follow();
  void OnAction();

  const raw_ptr<views::View> sidebar_;
  const raw_ptr<PrefService> prefs_;
  std::unique_ptr<views::Widget> widget_;
  // None for a notice.
  std::optional<TipId> shown_;
  base::RepeatingCallback<views::View*()> anchor_;
  base::OnceClosure run_;
  base::RepeatingTimer follow_timer_;
  base::TimeTicks shown_at_;
  base::WeakPtrFactory<Tips> weak_factory_{this};
};

}  // namespace bro

#endif  // BRO_BROWSER_UI_TIPS_H_
