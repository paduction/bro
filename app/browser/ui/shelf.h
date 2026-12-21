#ifndef BRO_BROWSER_UI_SHELF_H_
#define BRO_BROWSER_UI_SHELF_H_

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/callback_list.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "components/tabs/public/tab_interface.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/views/view.h"

class BrowserView;

namespace bro::webkit {
class WebKitPage;
}

namespace bro {

class SpacesController;

// The shelf (docs/design/proposition-etagere.html): what plays in the
// background, at the bottom of the sidebar, above the archive's box. It only
// takes room while a tab not shown plays sound (even in another Space; not a
// video in Picture-in-Picture): the mini player, with its artwork, title,
// site · Space, pause and next; a click shows the tab.
//
// The downloads have their own button in the bottom bar (downloads_button.h).
class Shelf : public views::View, public TabStripModelObserver {
  METADATA_HEADER(Shelf, views::View)

 public:
  static constexpr int kGap = 6;

  Shelf(BrowserView* browser_view, SpacesController* controller);
  Shelf(const Shelf&) = delete;
  Shelf& operator=(const Shelf&) = delete;
  ~Shelf() override;

  // Collapsed sidebar: no mini player.
  void SetCompact(bool compact);
  // Whether it shows anything (the sidebar hides it otherwise).
  bool HasContent() const;

  // views::View:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override;
  void Layout(PassKey) override;

  // TabStripModelObserver:
  void OnTabStripModelChanged(
      TabStripModel* model,
      const TabStripModelChange& change,
      const TabStripSelectionChange& selection) override;
  void OnTabChangedAt(tabs::TabInterface* tab,
                      TabChangeType change_type) override;

 private:
  class MediaCard;
  class SessionObserver;

  // The mini player: picks the tab (`settled`: a new one has been playing a
  // moment, not just left for a PiP window) and follows its media session.
  void UpdateMedia(bool settled);
  tabs::TabInterface* FindMediaTab() const;
  // The mini player's click and buttons.
  void ShowMediaTab();
  void PlayPause();
  void NextTrack();
  void OnMediaInfo(bool controllable, bool playing, bool has_next);
  void OnMediaMetadata(std::u16string title, std::u16string artist);
  void OnArtwork(const gfx::ImageSkia& image);
  // The same from a page of macOS's engine, which has no media session.
  webkit::WebKitPage* MediaPage() const;
  void OnPageMedia();
  void PostMediaUpdate();

  void Changed();

  const raw_ptr<BrowserView> browser_view_;
  const raw_ptr<SpacesController> controller_;
  bool compact_ = false;

  raw_ptr<MediaCard> media_card_ = nullptr;

  std::optional<tabs::TabHandle> media_tab_;
  std::unique_ptr<SessionObserver> session_observer_;
  base::CallbackListSubscription page_media_;
  bool media_controllable_ = false;
  bool media_playing_ = false;
  bool media_has_next_ = false;
  std::u16string media_title_;
  std::u16string media_artist_;
  gfx::ImageSkia media_artwork_;
  base::OneShotTimer media_timer_;

  base::WeakPtrFactory<Shelf> weak_factory_{this};
};

}  // namespace bro

#endif  // BRO_BROWSER_UI_SHELF_H_
