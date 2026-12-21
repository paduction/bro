#ifndef BRO_BROWSER_UI_LIBRARY_PANEL_H_
#define BRO_BROWSER_UI_LIBRARY_PANEL_H_

#include <map>
#include <set>
#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/task/cancelable_task_tracker.h"
#include "bro/browser/ui/bro_icons.h"
#include "components/prefs/pref_change_registrar.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/views/controls/textfield/textfield_controller.h"
#include "ui/views/view.h"
#include "url/gurl.h"

class BrowserView;
class PrefService;

namespace views {
class Label;
class ScrollView;
class Textfield;
}  // namespace views

namespace bro {

class DownloadsButton;
class SpacesController;

// A page capture the user kept (spaces::kCapturesPref): shown with the
// downloaded images.
void RememberCapture(PrefService* prefs, const base::FilePath& path);

// "Bibliothèque" (Arc's Library): opened by the button at the left of the
// bottom bar, it takes the place of the whole sidebar, which becomes a narrow
// column, its sections one under the other (icon and name): every download,
// the images and videos, the archived tabs of every Space, the Boosts, the
// Spaces. What the section holds is at its right, in a card of its own, under a
// search. It closes with × or Esc, by the same button (at the column's foot),
// and once something it opened shows.
class LibraryPanel : public views::View, public views::TextfieldController {
  METADATA_HEADER(LibraryPanel, views::View)

 public:
  // The column: as wide as the window buttons, with the same margin on both
  // sides. Then all of it, the card and its right margin included.
  static constexpr int kColumnWidth = 88;
  static constexpr int kWidth = 400;

  enum class Section { kDownloads, kMedia, kArchive, kBoosts, kSpaces };

  // `close` takes the panel away (not at once: it may be in its event).
  LibraryPanel(BrowserView* browser_view,
               SpacesController* controller,
               DownloadsButton* downloads,
               base::RepeatingClosure close);
  LibraryPanel(const LibraryPanel&) = delete;
  LibraryPanel& operator=(const LibraryPanel&) = delete;
  ~LibraryPanel() override;

  void Show(Section section);
  // The downloads, the tabs or the Spaces changed.
  void RefreshLater();
  // What the sidebar keeps under the card (the mini player...).
  void SetCardBottom(int bottom);
  // The column's empty room and the title's row drag the window.
  bool IsCaptionAt(const gfx::Point& point) const;
  gfx::Rect CardBounds() const;

  // views::View:
  void Layout(PassKey) override;
  void OnPaintBackground(gfx::Canvas* canvas) override;
  void OnThemeChanged() override;
  bool OnKeyPressed(const ui::KeyEvent& event) override;

  // views::TextfieldController:
  void ContentsChanged(views::Textfield* sender,
                       const std::u16string& contents) override;
  bool HandleKeyEvent(views::Textfield* sender,
                      const ui::KeyEvent& event) override;

 private:
  class Tabs;

  void Refresh();
  // Clears the list for a section showing `contents`; false if it shows them
  // already.
  bool Start(const std::string& contents);
  void ClearSearch();
  void SetHeadingAction(Icon icon,
                        const std::u16string& name,
                        base::RepeatingClosure run);
  void BuildDownloads();
  void BuildMedia();
  void BuildArchive();
  void BuildBoosts();
  void BuildSpaces();
  void AddDay(const std::u16string& day, std::u16string* last);
  void AddEmpty(const std::u16string& text);
  bool Matches(const std::u16string& text) const;
  // The site's icon, in `row` when it comes.
  void FetchIcon(const GURL& url, views::View* row);
  void AskClearArchive();
  void OnThumbnail(const base::FilePath& path, gfx::ImageSkia picture);

  const raw_ptr<BrowserView> browser_view_;
  const raw_ptr<SpacesController> controller_;
  const raw_ptr<DownloadsButton> downloads_;
  const base::RepeatingClosure close_;
  Section section_;
  std::u16string query_;
  std::string signature_;
  bool refresh_posted_ = false;
  // Where the section just chosen comes in from; 0: it was there.
  int enter_from_ = 0;
  int card_bottom_ = 0;
  raw_ptr<views::View> close_button_ = nullptr;
  raw_ptr<Tabs> tabs_ = nullptr;
  raw_ptr<views::Label> heading_ = nullptr;
  raw_ptr<views::View> heading_action_ = nullptr;
  raw_ptr<views::View> search_ = nullptr;
  raw_ptr<views::Textfield> field_ = nullptr;
  raw_ptr<views::ScrollView> scroll_ = nullptr;
  raw_ptr<views::View> list_ = nullptr;
  // Pictures already made, by file.
  std::map<base::FilePath, gfx::ImageSkia> thumbnails_;
  // Captures whose file is gone.
  std::set<base::FilePath> missing_;
  std::map<std::string, ui::ImageModel> icons_;
  base::CancelableTaskTracker icon_tracker_;
  PrefChangeRegistrar prefs_;
  base::WeakPtrFactory<LibraryPanel> weak_factory_{this};
};

}  // namespace bro

#endif  // BRO_BROWSER_UI_LIBRARY_PANEL_H_
