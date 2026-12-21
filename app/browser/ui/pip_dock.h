#ifndef BRO_BROWSER_UI_PIP_DOCK_H_
#define BRO_BROWSER_UI_PIP_DOCK_H_

#include <memory>

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "bro/browser/ui/pip_hook.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget_observer.h"

class PrefService;

namespace bro {

// The card of the PiP player docked in the sidebar (pip_hook.h): the
// selection's material (white at 92 %, its soft shadow), radius 10, under
// the PiP window, which draws the player over it. The sidebar shows it at
// its bottom, above the extensions, while a player is docked and the
// sidebar is open (SetAvailable).
class PipDockCard : public views::View, public views::WidgetObserver {
  METADATA_HEADER(PipDockCard, views::View)

 public:
  // margin: 4px 8px 6px.
  static constexpr int kMarginX = 8;
  static constexpr int kMarginTop = 4;
  static constexpr int kMarginBottom = 6;

  // `accent`: the active Space's (the progress).
  PipDockCard(PrefService* prefs,
              base::RepeatingCallback<SkColor()> accent);
  PipDockCard(const PipDockCard&) = delete;
  PipDockCard& operator=(const PipDockCard&) = delete;
  ~PipDockCard() override;

  // The place for `client`, the PiP window (one at a time: a new one takes
  // it from the previous).
  std::unique_ptr<PipDock> Attach(PipDockClient* client);

  // Whether a player wants the card, and its height for `width`.
  bool HasPlayer() const { return client_ && shown_; }
  int GetHeightForCardWidth(int width) const;
  // The sidebar can show it (open, not collapsed nor hidden); the sidebar
  // lays it out.
  void SetAvailable(bool available);
  // The Space's color changed: the progress follows.
  void OnAccentChanged();

  // views::View:
  void OnPaint(gfx::Canvas* canvas) override;
  void OnBoundsChanged(const gfx::Rect& previous_bounds) override;
  void OnThemeChanged() override;
  void VisibilityChanged(views::View* starting_from, bool is_visible) override;
  void AddedToWidget() override;
  void RemovedFromWidget() override;

  // views::WidgetObserver:
  void OnWidgetBoundsChanged(views::Widget* widget,
                             const gfx::Rect& new_bounds) override;

 private:
  class Dock;

  // From Dock.
  void Show(PipDockClient* client, bool audio);
  void Hide(PipDockClient* client);
  void Detach(PipDockClient* client);
  gfx::Rect GetCardBounds() const;
  bool IsDark() const;

  // Tells the client, once for a burst of changes.
  void Changed();
  void NotifyClient();

  const raw_ptr<PrefService> prefs_;
  base::RepeatingCallback<SkColor()> accent_;
  raw_ptr<PipDockClient> client_ = nullptr;
  bool shown_ = false;
  bool audio_ = true;
  bool available_ = false;
  bool notify_pending_ = false;
  base::ScopedObservation<views::Widget, views::WidgetObserver>
      widget_observation_{this};
  base::WeakPtrFactory<PipDockCard> weak_factory_{this};
};

}  // namespace bro

#endif  // BRO_BROWSER_UI_PIP_DOCK_H_
