#ifndef BRO_BROWSER_UI_ADBLOCK_SHIELD_H_
#define BRO_BROWSER_UI_ADBLOCK_SHIELD_H_

#include <memory>
#include <string>

#include "base/callback_list.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/views/controls/button/button.h"

namespace content {
class WebContents;
}

namespace views {
class BubbleDialogDelegate;
class Widget;
}  // namespace views

namespace bro {

class SpacesController;

// The ad blocker's shield in the address field (design: "Écrans clés",
// section 6): a shield and the number of requests blocked on the page, in
// the Space's color; greyed out where the user allowed the site. A click
// opens a popover with the counts and a switch for the site.
class AdblockShield : public views::Button {
  METADATA_HEADER(AdblockShield, views::Button)

 public:
  static constexpr int kHeight = 24;

  explicit AdblockShield(SpacesController* controller);
  AdblockShield(const AdblockShield&) = delete;
  AdblockShield& operator=(const AdblockShield&) = delete;
  ~AdblockShield() override;

  // Reads the active page again (count, allowed or not).
  void Update();

  // views::Button:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override;
  void OnPaintBackground(gfx::Canvas* canvas) override;
  void PaintButtonContents(gfx::Canvas* canvas) override;
  void OnThemeChanged() override;

 private:
  content::WebContents* ActiveContents() const;
  void ShowPopover();
  SkColor Foreground() const;

  const raw_ptr<SpacesController> controller_;
  int count_ = 0;
  bool allowed_ = false;  // The user turned blocking off on this site.
  std::u16string text_;
  base::CallbackListSubscription blocked_subscription_;
  base::CallbackListSubscription controller_subscription_;
  std::unique_ptr<views::BubbleDialogDelegate> popover_delegate_;
  std::unique_ptr<views::Widget> popover_widget_;
  base::WeakPtrFactory<AdblockShield> weak_factory_{this};
};

// Blocking on `contents`' site: off when `allowed` (Chromium's "Ads" site
// setting), then the page reloads.
void SetAdsAllowedOnSite(content::WebContents* contents, bool allowed);
bool AreAdsAllowedOnSite(content::WebContents* contents);

}  // namespace bro

#endif  // BRO_BROWSER_UI_ADBLOCK_SHIELD_H_
