#ifndef BRO_BROWSER_UI_SIDEBAR_TAB_ROW_H_
#define BRO_BROWSER_UI_SIDEBAR_TAB_ROW_H_

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/task/cancelable_task_tracker.h"
#include "bro/browser/ui/bro_icons.h"
#include "bro/browser/ui/bro_menu.h"
#include "bro/browser/ui/spaces_controller.h"
#include "components/tabs/public/tab_interface.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/gfx/animation/slide_animation.h"
#include "ui/views/context_menu_controller.h"
#include "ui/views/controls/button/button.h"
#include "url/gurl.h"

namespace views {
class ImageButton;
class ImageView;
class Label;
class Throbber;
}  // namespace views

namespace bro {

class InlineRenameField;
class VideoPip;

// What a row shows: an open tab, a pinned site (open or not), or both; or
// a split view, given by one of its tabs.
struct RowSpec {
  std::optional<tabs::TabHandle> tab;
  std::string entry_id;  // Pinned site, if any.
  int indent = 0;        // 1 inside a folder.
  bool split = false;    // The whole split of `tab`.

  bool operator==(const RowSpec&) const = default;
};

// One site in the sidebar list (design system: 30 px row, 7 px radius, white
// when active, hover fill, close button on hover). A pinned site that is not
// open is greyed out; clicking it opens it.
//
// States (design system "États d'un onglet"): a frozen or sleeping tab has a
// desaturated favicon, a tertiary title and a moon; loading shows a spinner;
// sound shows a speaker after the icon (a click mutes the tab, another gives
// the sound back). A pinned site's tab that left its link has a "/" there, and
// its icon turns into the way back under the pointer. Hovering shows the close
// button and, with a video, the mini player's.
//
// A split row (maquette BroWindow, "Split") shows its pages' favicons in a
// frame and their titles joined by " · "; its button separates the pages.
class SidebarTabRow : public views::Button,
                      public views::ContextMenuController {
  METADATA_HEADER(SidebarTabRow, views::Button)

 public:
  static constexpr int kHeight = 30;

  // Drag and drop of rows (points in screen coordinates). The row keeps the
  // mouse while it is dragged; the delegate finds where it would go.
  class DragDelegate {
   public:
    virtual void OnRowDragged(SidebarTabRow* row, const gfx::Point& point) = 0;
    // Called last: the delegate may delete the row afterwards.
    virtual void OnRowDropped(SidebarTabRow* row, const gfx::Point& point) = 0;
    virtual void OnRowDragCanceled(SidebarTabRow* row) = 0;

   protected:
    virtual ~DragDelegate() = default;
  };

  SidebarTabRow(SpacesController* controller, RowSpec spec);
  SidebarTabRow(const SidebarTabRow&) = delete;
  SidebarTabRow& operator=(const SidebarTabRow&) = delete;
  ~SidebarTabRow() override;

  const RowSpec& spec() const { return spec_; }
  void set_drag_delegate(DragDelegate* delegate) { drag_delegate_ = delegate; }
  // Inside a folder's card: its background 4 px further in.
  void SetInCard(bool in_card);
  // Refreshes title, favicon and state; `compact` shows the favicon only.
  void Update(bool active, bool compact);
  // A tab is dragged over the row (none: no longer). The row then says what
  // dropping it makes, in place of its title: a folder of the two, on its left
  // half, or a split, on its right half; the whole row if only one can be.
  struct DropChoice {
    bool operator==(const DropChoice&) const = default;
    SkColor accent = SK_ColorTRANSPARENT;
    bool folder = false;
    bool split = false;
    // The one under the pointer.
    bool split_chosen = false;
  };
  void SetDropChoice(std::optional<DropChoice> choice);

  // views::Button:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override;
  void Layout(PassKey) override;
  void OnBoundsChanged(const gfx::Rect& previous_bounds) override;
  void OnPaintBackground(gfx::Canvas* canvas) override;
  void PaintChildren(const views::PaintInfo& paint_info) override;
  void PaintButtonContents(gfx::Canvas* canvas) override;
  bool OnMousePressed(const ui::MouseEvent& event) override;
  bool OnMouseDragged(const ui::MouseEvent& event) override;
  void OnMouseReleased(const ui::MouseEvent& event) override;
  void OnMouseCaptureLost() override;
  void StateChanged(ButtonState old_state) override;

  // views::ContextMenuController:
  void ShowContextMenuForViewImpl(
      views::View* source,
      const gfx::Point& point,
      ui::mojom::MenuSourceType source_type) override;

  // What the drag preview shows.
  ui::ImageModel DragIcon() const;
  std::u16string DragTitle() const;

  // Runs a context menu command.
  void ExecuteCommand(int command_id, int event_flags);
  bool IsCommandIdEnabled(int command_id) const;

  tabs::TabInterface* tab() const;
  // The name (a tab's, or a pinned site's), edited in place.
  void StartRename();

 private:
  // The row's open tabs: the split's pages, or the tab.
  std::vector<tabs::TabInterface*> tabs() const;
  void PaintSplitFavicons(gfx::Canvas* canvas);
  void PaintDropChoice(gfx::Canvas* canvas);
  // The context menu (BroMenu, the mockup's tab menu).
  BroMenu::Page MenuPage();
  BroMenu::Item CommandItem(int command_id,
                            std::u16string text,
                            std::optional<Icon> icon,
                            std::u16string shortcut = u"");
  // What the page plays: its video, its sound.
  void AddPlaying(BroMenu::Page& page);
  // The iPhone, then "Ouvrir ailleurs": another window, screen or split.
  void AddElsewhere(BroMenu::Page& page);
  // "Envoyer vers": the drawn screen picker, with several screens.
  void AddScreens(BroMenu::Page& page);
  // "Plein écran sur l'écran N" (a sub-page with three screens or more).
  void AddFullscreen(BroMenu::Page& page);
  void EndRename(std::optional<std::u16string> text);
  bool IsDarkTheme() const;
  // The title, shortened if it is too long (short_titles.h).
  void ShowTitle();
  std::optional<DropChoice> drop_choice_;
  void UpdateCloseVisibility();
  void FetchFavicon(const std::string& url);
  void OnFaviconFetched(ui::ImageModel icon);
  // Smaller in a folder, whose own icon leads.
  int FaviconSize() const;
  gfx::Rect FaviconBounds() const;
  // After the icon and what follows it: the "/", the speaker.
  int TitleX() const;
  // The site's icon, unless the way back to the pinned link is there.
  void ShowIcon();
  void PostCommand(int command_id);
  // The row's page with a video for the mini player, or null.
  VideoPip* Video() const;

  const raw_ptr<SpacesController> controller_;
  const RowSpec spec_;
  raw_ptr<DragDelegate> drag_delegate_ = nullptr;
  gfx::Point press_point_;
  bool dragging_ = false;
  raw_ptr<views::ImageView> favicon_ = nullptr;
  raw_ptr<views::Label> title_ = nullptr;
  // The whole title (the tooltip's, the drag's, the rename's), and the page
  // it is of: empty when the title must stay whole (the user's, a split's).
  std::u16string full_title_;
  GURL title_url_;
  raw_ptr<views::ImageButton> close_ = nullptr;
  raw_ptr<views::Throbber> throbber_ = nullptr;
  // Back to the pinned link (pinned sites only), the speaker, the video.
  raw_ptr<views::Button> return_ = nullptr;
  raw_ptr<views::Button> sound_ = nullptr;
  raw_ptr<views::Button> pip_ = nullptr;
  SpacesController::TabState state_;
  // kRowInset, 4 px more in a folder's card.
  int RowInset() const;
  bool hovered_ = false;
  // On another page than its pinned link's.
  bool away_ = false;
  bool icon_hidden_ = false;
  bool active_ = false;
  // Its background comes and goes in a fade.
  gfx::SlideAnimation active_fade_{this};
  bool updated_ = false;
  bool compact_ = false;
  bool in_card_ = false;
  // Pinned site that is not open: dimmed, favicon from history or a letter.
  bool dimmed_ = false;
  ui::ImageModel history_favicon_;
  std::vector<ui::ImageModel> split_favicons_;
  // How the split's pages are laid out (its icon).
  SplitGrid split_grid_;
  std::u16string letter_;
  base::CancelableTaskTracker favicon_tracker_;

  std::vector<std::string> menu_folder_ids_;
  raw_ptr<InlineRenameField> rename_field_ = nullptr;
  base::WeakPtrFactory<SidebarTabRow> weak_factory_{this};
};

}  // namespace bro

#endif  // BRO_BROWSER_UI_SIDEBAR_TAB_ROW_H_
