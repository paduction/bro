#ifndef BRO_BROWSER_UI_SIDEBAR_VIEW_H_
#define BRO_BROWSER_UI_SIDEBAR_VIEW_H_

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "base/callback_list.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "bro/browser/ui/sidebar_rows.h"
#include "bro/browser/ui/sidebar_tab_row.h"
#include "components/tabs/public/tab_interface.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/views/view.h"

class BrowserView;
class Profile;
class ToolbarView;

namespace tabs {
class VerticalTabStripStateController;
}

namespace views {
class Label;
class ScrollBar;
class ScrollView;
}  // namespace views

namespace bro {

class ExtensionsPinner;

namespace spaces {
struct Space;
}

class DragGhost;
class DropZoneOverlay;
class FolderRow;
class TopicHeader;

class CommandBar;
class LibraryPanel;
class Lookout;
class FavoritesGrid;
class FocusWindow;
class PipDockCard;
class Shelf;
class SidebarHeader;
class SidebarHide;
class WebKitHosts;
class SpacesController;
class Tips;

// Bro's whole sidebar, hosted by Chromium's vertical tab strip region (which
// keeps providing resizing, collapsing and the glass background):
//
//   header        traffic lights, ⧉, then the open tabs filter ("≡ 3" or
//                 "Ouverts"); or ← → ⟳ and the address field, the filter
//                 then beside the Space's name
//   favorites     grid shared by every Space
//   Space title   ● Perso
//   list          Épinglés (sites and folders), then Aujourd'hui
//                 ("+ Nouvel onglet" and the other tabs); or, with the filter,
//                 every open tab of the Space
//   shelf         mini player, downloads and their box (shelf.h), when
//                 there is something
//   archive       "Archivés  12", when the Space has archived tabs
//   bottom bar    downloads (Chromium's pinned toolbar actions), one pastille
//                 per Space, extensions, + (its menu)
//
// The window material carries the active Space's tint.
class SidebarView : public views::View,
                    public SidebarTabRow::DragDelegate,
                    public FolderRow::DragDelegate {
  METADATA_HEADER(SidebarView, views::View)

 public:
  SidebarView(BrowserView* browser_view,
              tabs::VerticalTabStripStateController* state_controller,
              views::View* host);
  SidebarView(const SidebarView&) = delete;
  SidebarView& operator=(const SidebarView&) = delete;
  ~SidebarView() override;

  // The sidebar of `window`, a Bro window (null if it has none).
  static SidebarView* ForWindow(BrowserWindowInterface* window);

  // The window's command bar (⌘T).
  CommandBar* command_bar() { return command_bar_.get(); }
  // The window controls, and the toolbar's views lent to the pages' bars.
  SidebarHeader* header() { return header_; }
  // The sidebar button and ⌘S: back to full width when collapsed, else
  // hides the sidebar or brings it back.
  void ToggleSidebar();
  // "Bibliothèque" (library_panel.h), in the place of the favorites and the
  // tabs: opened (the sidebar shown if need be), or closed.
  void ToggleLibrary();
  bool IsLibraryOpen() const { return library_ != nullptr; }

  // Called by BrowserView right after ToolbarView::Init().
  void OnToolbarInitialized(ToolbarView* toolbar);
  void SetCaptionButtonWidth(int width);
  // `point` is in this view's coordinates. Empty space drags the window.
  bool IsPositionInWindowCaption(const gfx::Point& point) const;

  // views::View:
  void Layout(PassKey) override;
  void OnThemeChanged() override;
  void AddedToWidget() override;

  // "Essayer" in "Quoi de neuf" (onboarding.h): the feature `name`, here.
  void TryNews(const std::string& name);

  // Bro's window commands (IDC_BRO_*: keyboard shortcuts).
  bool RunCommand(int command_id);

  // SidebarTabRow::DragDelegate:
  void OnRowDragged(SidebarTabRow* row, const gfx::Point& point) override;
  void OnRowDropped(SidebarTabRow* row, const gfx::Point& point) override;
  void OnRowDragCanceled(SidebarTabRow* row) override;

  // FolderRow::DragDelegate:
  void OnFolderDragged(FolderRow* folder, const gfx::Point& point) override;
  void OnFolderDropped(FolderRow* folder, const gfx::Point& point) override;
  void OnFolderDragCanceled(FolderRow* folder) override;

 private:
  class SpaceBar;
  class SpaceTitle;
  class SpaceSwipe;
  class LibrarySlide;
  class RowsMotion;

  // Where a dragged row would go (design: insertion line, folder, split zone
  // or new window).
  struct DropTarget {
    enum class Kind {
      kNone,
      kBefore,      // Before `row`.
      kAfter,       // After `row`.
      kIntoFolder,  // Into `folder_id`.
      kPinned,      // At the end of the pinned sites.
      kSplitLeft,
      kSplitRight,
      kSplitTop,
      kSplitBottom,
      kNewWindow,
      kOtherWindow,  // Into `window`, another Bro window.
      kIntoFavorite,  // Into favorite `favorite_id`, a tab of its site.
      kNewFavorite,   // A new favorite at `favorite_index`.
      kOntoRow,       // Grouped with `row` (a folder of pinned sites).
      kSplitOntoRow,  // In a split with `row`'s page, on its right.
      kIntoSpace,     // Into Space `space_id` (its pastille).
      kIntoTopic,     // Into today's group `topic` (its title).
    };
    Kind kind = Kind::kNone;
    RowSpec row;
    // kIntoFolder: the folder; kBefore / kAfter: a folder as the anchor
    // (then `row` is unused).
    std::string folder_id;
    std::string favorite_id;
    size_t favorite_index = 0;
    std::string space_id;
    std::string topic;
    // kSplit*: the page the dragged one goes next to (the shown one when
    // unset), and its bounds on screen.
    std::optional<tabs::TabHandle> split_anchor;
    gfx::Rect split_page;
    // kOntoRow, kSplitOntoRow: which of the two can be made with `row`.
    bool can_group = false;
    bool can_split = false;
    base::WeakPtr<BrowserWindowInterface> window;
    // kBefore … kPinned: in the list of `window`, another Bro window (a tab
    // dragged out of this one).
    bool in_other_list = false;
  };
  DropTarget FindDropTarget(SidebarTabRow* dragged, const gfx::Point& point);
  // In the list: between rows, into a folder, or onto "Épinglés". `dragged`
  // is null for a tab of another window (which cannot be grouped with a
  // row).
  DropTarget FindListDropTarget(const RowSpec& spec,
                                SidebarTabRow* dragged,
                                const gfx::Point& point);
  void ShowDropTarget(const DropTarget& target);
  // The list's part of it: the insertion line, the folder or the row.
  void ShowListDropTarget(const DropTarget& target, SkColor accent);
  // `tab`, just moved here from another window, goes where it was dropped
  // in this list.
  void DropFromOtherWindow(tabs::TabInterface* tab, DropTarget target);
  void HideDropTarget();
  void Drop(RowSpec dragged, DropTarget target, gfx::Point point);
  // A dragged folder only moves among the top-level pinned entries.
  DropTarget FindFolderDropTarget(FolderRow* dragged, const gfx::Point& point);
  void EndDrag();
  // Development aid: see --bro-drag-test.
  void RunDragTest(std::string test);

  // The extensions of the shown Space's profile, in the row and the page bar.
  void ShowExtensionsOfSpace();
  void RunProfileTest(const std::string& step);
  void Refresh();
  void CloseLibrary();
  // The pages' bars (page_bar.h), when the toolbar's views come or go.
  void RefreshPageBars();
  void RebuildRows();
  // The rows just made again, from where they were (RowIdentity(), y).
  void MoveRows(const std::map<std::string, int>& from);
  // "Ranger": Apple Intelligence's groups, today's tabs fading out, moving,
  // then fading back in one after the other; `done` when finished (false:
  // nothing done).
  void Tidy(base::OnceCallback<void(bool)> done);
  void OnTidyFound(base::OnceCallback<void(bool)> done,
                   base::OnceClosure apply);
  void ApplyTidy();
  // The rows of today's tabs and their groups' titles.
  std::vector<views::View*> TodayRows();
  base::OnceClosure tidy_apply_;
  base::OnceCallback<void(bool)> tidy_done_;
  bool IsCompact() const;
  bool IsDarkTheme() const;
  // A sideways swipe on the sidebar (SpaceSwipe): the list follows the
  // fingers by `dx`, then goes to the neighbor Space past a threshold, or
  // back.
  const spaces::Space* SwipeNeighbor(float dx) const;
  void FollowSwipe(float dx);
  void EndSwipe(float dx);
  // A notch of a mouse's sideways wheel: the neighbor Space on that side,
  // or a nudge without one.
  void WheelSpace(float dx);

  const raw_ptr<BrowserView> browser_view_;
  const raw_ptr<tabs::VerticalTabStripStateController> state_controller_;
  std::unique_ptr<SpacesController> controller_;
  std::unique_ptr<CommandBar> command_bar_;
  // ⇧-clicked links, previewed over the page (lookout.h).
  std::unique_ptr<Lookout> lookout_;
  std::unique_ptr<SpaceSwipe> swipe_;
  raw_ptr<SidebarHeader> header_ = nullptr;
  raw_ptr<FavoritesGrid> favorites_ = nullptr;
  raw_ptr<SpaceTitle> space_title_ = nullptr;
  raw_ptr<views::ScrollView> scroll_ = nullptr;
  raw_ptr<views::View> list_ = nullptr;
  raw_ptr<SpaceBar> space_bar_ = nullptr;
  // A newer Bro exists (above the bottom bar).
  raw_ptr<views::View> update_notice_ = nullptr;
  // The mini player (shelf.h), above the bottom bar.
  raw_ptr<Shelf> shelf_ = nullptr;
  // The PiP player docked in the sidebar, above the extensions (pip_dock.h).
  raw_ptr<PipDockCard> pip_dock_ = nullptr;
  // Hosts for the toolbar views lent to the bottom bar (see SidebarHeader).
  raw_ptr<views::View> bottom_left_ = nullptr;
  // The downloads button, always at the bar's left, and its panel
  // (downloads_button.h); collapsed, above the pastilles while busy.
  raw_ptr<views::View> downloads_button_ = nullptr;
  // The library while it is open, and what was shown then: it closes once
  // another tab or Space shows.
  raw_ptr<LibraryPanel> library_ = nullptr;
  // The sidebar's width, to the library's and back.
  std::unique_ptr<LibrarySlide> library_slide_;
  std::optional<tabs::TabHandle> library_tab_;
  std::string library_space_id_;
  // The extensions row above the bottom bar (Chromium's extensions, lent
  // into `bottom_right_`) and the bar's grid button showing it.
  raw_ptr<views::View> extensions_row_ = nullptr;
  raw_ptr<views::View> bottom_right_ = nullptr;
  raw_ptr<views::View> extensions_toggle_ = nullptr;
  std::unique_ptr<ExtensionsPinner> extensions_pinner_;
  // The extensions row shows this profile's: the shown Space's.
  raw_ptr<Profile> extensions_profile_ = nullptr;
  // The filter: every open tab, rather than the sections.
  bool open_only_ = false;
  // Identity of the rows in `list_`, to update them in place when possible.
  std::vector<std::string> row_keys_;
  // They move to their new places, the new ones unfold (RebuildRows()).
  std::unique_ptr<RowsMotion> rows_motion_;
  // "Ranger" has its own movement.
  bool rows_jump_ = false;
  // Space currently drawn, to slide the list when it changes.
  std::string shown_space_id_;
  base::CallbackListSubscription controller_subscription_;
  base::CallbackListSubscription collapse_subscription_;

  // Drag and drop. No rebuild of the list while a row is dragged.
  bool dragging_ = false;
  bool refresh_pending_ = false;
  raw_ptr<views::View> drop_line_ = nullptr;
  std::unique_ptr<DragGhost> drag_ghost_;
  raw_ptr<FolderRow> drop_folder_ = nullptr;
  raw_ptr<SidebarTabRow> drop_row_ = nullptr;
  raw_ptr<TopicHeader> drop_topic_ = nullptr;
  std::unique_ptr<DropZoneOverlay> drop_overlay_;
  // Over another window's page while a row is dragged onto it (its own
  // overlay, to show above that window).
  std::unique_ptr<DropZoneOverlay> other_window_overlay_;
  base::WeakPtr<BrowserWindowInterface> other_window_overlay_for_;
  // Another window's sidebar showing where a row dragged from here would go.
  base::WeakPtr<SidebarView> other_list_;
  // The focus mode in this window (focus_ui.h); made once in its widget.
  std::unique_ptr<FocusWindow> focus_;
  // Hidden by the user or the focus mode, floating back over the page.
  std::unique_ptr<SidebarHide> hide_;
  // The pages macOS's engine shows (Netflix, Disney+).
  std::unique_ptr<WebKitHosts> webkit_hosts_;
  // Tips at the right moment (tips.h): looked for a moment after the
  // sidebar changes.
  void CheckTips();
  // What an invitation brought, once (invites.h).
  void ShowInviteNews();
  // "Nouvel onglet" clicked (its tip, about ⌘T, after a few).
  void OnNewTabClicked();
  void ShowCommandBarTip();
  // The row of `tab` in the list (null: not shown).
  views::View* RowForTab(tabs::TabInterface* tab) const;
  // The line over today's tabs ("Ranger" shows on it).
  views::View* DividerRow() const;
  // The "Nouvel onglet" row.
  views::View* NewTabRowView() const;
  std::unique_ptr<Tips> tips_;
  base::OneShotTimer tips_timer_;
  // The last tabs shown, and when (going back and forth: a split's tip).
  std::vector<std::pair<tabs::TabHandle, base::TimeTicks>> shown_tabs_;
  base::WeakPtrFactory<SidebarView> weak_factory_{this};
};

// macOS (sidebar_view_mac.mm): the list's scroll bar, the system's without
// its track (white with a mouse plugged in), over the sidebar's glass.
std::unique_ptr<views::ScrollBar> CreateSidebarScrollBar();

}  // namespace bro

#endif  // BRO_BROWSER_UI_SIDEBAR_VIEW_H_
