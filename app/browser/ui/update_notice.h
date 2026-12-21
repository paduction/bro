#ifndef BRO_BROWSER_UI_UPDATE_NOTICE_H_
#define BRO_BROWSER_UI_UPDATE_NOTICE_H_

#include <memory>

#include "base/callback_list.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/timer/timer.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/widget/widget_observer.h"

class BrowserView;

namespace views {
class Widget;
}

namespace bro {

// Above the sidebar's bottom bar, when a newer Bro exists (UpdateChecker),
// as the prototype's update card (docs/design/etape-2): a 34 px card, the
// update icon in blue, "Nouvelle version prête", a blue dot. A click opens
// its window: the version, its notes and size, "Redémarrer maintenant"
// (Sparkle installs it, Bro relaunches with its windows) and "Plus tard"
// (it installs on quit: "Installation au prochain lancement", for a few
// seconds). Without Sparkle (development build, or it failed): "Nouvelle
// version disponible", "Télécharger" (the download) and "Plus tard" (until
// the next start or a still newer version). After a check asked for by hand
// that found nothing: "Bro est à jour", for a few seconds. Collapsed
// sidebar: the icon and the dot.
class UpdateNotice : public views::Button, public views::WidgetObserver {
  METADATA_HEADER(UpdateNotice, views::Button)

 public:
  // The card, 8 px from the sidebar's edges (the prototype's padding
  // 4px 8px 0 around it).
  static constexpr int kHeight = 34;
  static constexpr int kInset = 8;
  // Collapsed sidebar.
  static constexpr int kCompactWidth = 32;
  static constexpr int kCompactHeight = 28;

  explicit UpdateNotice(BrowserView* browser_view);
  UpdateNotice(const UpdateNotice&) = delete;
  UpdateNotice& operator=(const UpdateNotice&) = delete;
  ~UpdateNotice() override;

  // "Bro est à jour" for a few seconds.
  void ShowUpToDate();
  void SetCompact(bool compact);

  // views::Button:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override;
  void PaintButtonContents(gfx::Canvas* canvas) override;

  // views::WidgetObserver (the window):
  void OnWidgetActivationChanged(views::Widget* widget, bool active) override;
  void OnWidgetDestroying(views::Widget* widget) override;

 private:
  void Refresh();
  void OnPressed();
  void ShowPopover();
  void Download();
  void Restart();
  void Later();
  // "Bro est à jour" or "Installation au prochain lancement", for a few
  // seconds.
  void ShowMessage(bool up_to_date);
  void ClosePopoverSoon();

  const raw_ptr<BrowserView> browser_view_;
  bool up_to_date_ = false;
  bool installs_later_ = false;
  bool compact_ = false;
  base::OneShotTimer message_timer_;
  base::CallbackListSubscription checker_subscription_;
  base::CallbackListSubscription manual_check_subscription_;
  std::unique_ptr<views::Widget> popover_widget_;
  // When the window last closed: the click on the card that closed it does
  // not open it again.
  base::TimeTicks popover_closed_;
  base::WeakPtrFactory<UpdateNotice> weak_factory_{this};
};

}  // namespace bro

#endif  // BRO_BROWSER_UI_UPDATE_NOTICE_H_
