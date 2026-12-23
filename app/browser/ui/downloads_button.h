#ifndef BRO_BROWSER_UI_DOWNLOADS_BUTTON_H_
#define BRO_BROWSER_UI_DOWNLOADS_BUTTON_H_

#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "base/callback_list.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "bro/browser/ui/bro_icons.h"
#include "components/download/content/public/all_download_item_notifier.h"
#include "components/prefs/pref_change_registrar.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/widget/widget_observer.h"

class BrowserView;
class Profile;

namespace download {
class DownloadItem;
}

namespace bro {

class DownloadToast;
class PopoverFrame;
class SpacesController;

// A 26 px button with a line icon and the row hover (the proposition's .btn):
// the downloads' cards and the mini player's.
class CardIconButton : public views::Button {
  METADATA_HEADER(CardIconButton, views::Button)

 public:
  static constexpr int kSize = 26;

  CardIconButton(Icon icon, std::u16string tooltip, PressedCallback callback);
  ~CardIconButton() override;

  void SetIcon(Icon icon, std::u16string tooltip);

  // views::Button:
  void PaintButtonContents(gfx::Canvas* canvas) override;

 private:
  Icon icon_;
};

// The bottom bar's downloads button, at its left (the handoff "Notification
// de fin de téléchargement"). Its icon, blue, rings with the progress of the
// downloads in progress (all of them). When one ends, a wave and a check
// flash on it, then a card says so above it (download_toast.h); closed by
// itself, it leaves a blue dot on the button, and a click shows it again.
// The dot also stays for a download waiting for a decision.
//
// With nothing new, it is the library's button (library_panel.h): its icon,
// and a click opens it. Otherwise a click opens the panel above it: the
// downloads in progress, then those of
// the last days, as rows (docs/design/proposition-etagere.html's cards):
// progress and time left, × cancels; a click opens the file, ⌘-click or the
// lens shows it in the Finder, and dragging it drops the file itself
// (Finder, Mail, a page). Then the folder, the library and
// "Vider la liste".
//
// Chromium's own download button and bubble are off in Bro (patch).
class DownloadsButton : public views::Button,
                        public download::AllDownloadItemNotifier::Observer,
                        public views::WidgetObserver {
  METADATA_HEADER(DownloadsButton, views::Button)

 public:
  // 28 px drawn, the badge in the corners beyond.
  static constexpr int kSize = 32;
  // The panel keeps the downloads of the last days.
  static constexpr base::TimeDelta kRecentAge = base::Days(7);

  DownloadsButton(BrowserView* browser_view, SpacesController* controller);
  DownloadsButton(const DownloadsButton&) = delete;
  DownloadsButton& operator=(const DownloadsButton&) = delete;
  ~DownloadsButton() override;

  // Downloads in progress or not seen yet (the collapsed sidebar shows the
  // button only then).
  bool IsBusy() const;
  // The active Space's accent (the ring, the progress bars).
  SkColor Accent() const;
  download::DownloadItem* Find(uint32_t id) const;
  // A row's ×: off the panel (a failed download).
  void Dismiss(uint32_t id);
  void ShowPanel();
  void ClosePanel();
  void OpenFolder();

  // The library (library_panel.h): this button opens it, unless a download is
  // in progress or not seen yet. `toggle` opens or closes it; `changed` runs
  // when the downloads do.
  void SetLibrary(base::RepeatingClosure toggle,
                  base::RepeatingClosure changed);
  // While it is open: the button shows itself pressed, and closes it.
  void SetLibraryOpen(bool open);
  // Its downloads: in progress, then every finished one, most recent first;
  // and their rows, the panel's.
  std::vector<download::DownloadItem*> All() const;
  std::unique_ptr<views::View> MakeRow(download::DownloadItem* item);
  // `view`: one of them (any other view is left alone).
  void UpdateRow(views::View* view);

  // views::Button:
  void PaintButtonContents(gfx::Canvas* canvas) override;

  // download::AllDownloadItemNotifier::Observer:
  void OnDownloadCreated(content::DownloadManager* manager,
                         download::DownloadItem* item) override;
  void OnDownloadUpdated(content::DownloadManager* manager,
                         download::DownloadItem* item) override;
  void OnDownloadRemoved(content::DownloadManager* manager,
                         download::DownloadItem* item) override;

  // views::WidgetObserver (the panel):
  void OnWidgetActivationChanged(views::Widget* widget, bool active) override;
  void OnWidgetDestroying(views::Widget* widget) override;

 private:
  class Panel;
  class Row;
  class FooterRow;

  // The panel's downloads: in progress or failed (this window's), then the
  // finished ones of the last days, most recent first.
  std::vector<download::DownloadItem*> Listed() const;
  std::vector<download::DownloadItem*> FinishedSince(base::Time since) const;
  std::vector<download::DownloadItem*> Everything() const;
  void Watch(Profile* profile);
  void Pressed();
  // The downloads in progress, and their overall progress (0 to 1; none:
  // some size is unknown).
  std::vector<download::DownloadItem*> InProgress() const;
  std::optional<double> Progress() const;
  void Changed();
  // Places the panel above the button, at its contents' size.
  void PlacePanel();
  // A download of this window ended (`failed`: interrupted): the flash, then
  // the card.
  void Finished(uint32_t id, bool failed);
  void ShowToast(uint32_t id);
  void OnToastClosed(uint32_t id, bool by_user);
  // Closes the card at once (the panel opens, the window goes).
  void CloseToast();
  // The flash's time since the download ended, while it shows (800 ms).
  std::optional<base::TimeDelta> FlashTime() const;
  void ClearList();
  void OpenLibrary();

  const raw_ptr<BrowserView> browser_view_;
  const raw_ptr<SpacesController> controller_;
  // The downloads of the common profile and of the Spaces' (shown together).
  std::vector<std::unique_ptr<download::AllDownloadItemNotifier>> notifiers_;
  base::CallbackListSubscription profile_loaded_;
  PrefChangeRegistrar prefs_;
  // Downloads seen in progress since the window opened: only those count
  // as new (not the history's).
  std::set<uint32_t> session_;
  // Finished, failed or waiting for a decision while the panel was closed.
  std::set<uint32_t> unseen_;
  std::set<uint32_t> dismissed_;
  // Being removed (still in the manager while it notifies).
  std::optional<uint32_t> removed_;

  std::unique_ptr<views::Widget> panel_widget_;
  raw_ptr<PopoverFrame> panel_frame_ = nullptr;
  raw_ptr<Panel> panel_ = nullptr;
  base::TimeTicks panel_closed_;
  // The ring of a download of unknown size turns.
  base::RepeatingTimer spin_timer_;
  float spin_ = 0;
  // The end's card, and the download it is of.
  std::unique_ptr<views::Widget> toast_widget_;
  raw_ptr<DownloadToast> toast_ = nullptr;
  // The last card closed by itself: a click shows it again.
  std::optional<uint32_t> reshow_;
  // Downloads whose end was shown (once each).
  std::set<uint32_t> announced_;
  base::OneShotTimer toast_delay_;
  // The flash: when it began, its frames, and its wave (over the bar, a
  // sibling: larger than the button).
  base::TimeTicks flash_start_;
  base::RepeatingTimer flash_timer_;
  raw_ptr<views::View> wave_ = nullptr;
  base::RepeatingClosure toggle_library_;
  base::RepeatingClosure changed_;
  bool library_open_ = false;
  // IsBusy() when last changed.
  bool was_busy_ = false;

  base::WeakPtrFactory<DownloadsButton> weak_factory_{this};
};

}  // namespace bro

#endif  // BRO_BROWSER_UI_DOWNLOADS_BUTTON_H_
