#ifndef BRO_BROWSER_UI_COMMAND_BAR_H_
#define BRO_BROWSER_UI_COMMAND_BAR_H_

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/task/cancelable_task_tracker.h"
#include "bro/browser/ui/bro_icons.h"
#include "components/tabs/public/tab_interface.h"
#include "third_party/skia/include/core/SkColor.h"
#include "url/gurl.h"
#include "ui/base/models/image_model.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/controls/textfield/textfield_controller.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"

class BrowserView;

namespace history {
class QueryResults;
}

namespace views {
class Label;
class Textfield;
class View;
}  // namespace views

namespace bro {

class ResourceSampler;
class SpacesController;

// One result of the command bar.
struct CommandItem {
  enum class Section {
    kGo,
    kSuggestions,
    kTabs,
    kSites,
    kArchived,
    kHistory,
    // The resources dashboard.
    kResourceTabs,
    kResourceOthers,
    // Layouts: "Enregistrer…", then the saved ones.
    kLayoutSave,
    kLayouts,
  };

  CommandItem();
  CommandItem(CommandItem&&);
  CommandItem& operator=(CommandItem&&);
  ~CommandItem();

  Section section = Section::kSuggestions;
  ui::ImageModel icon;
  // A line icon of the mockup (actions), in `line_icon_color` or secondary.
  std::optional<Icon> line_icon;
  std::optional<SkColor> line_icon_color;
  // A color pastille instead (a Space without an icon).
  std::optional<SkColor> lead_dot;
  std::u16string letter;    // Letter tile when there is no icon.
  std::u16string title;
  std::u16string detail;    // Address (claude.ai/design), in tertiary.
  // The page whose favicon the row shows once found (the favicon
  // database), when it has no `icon` yet.
  GURL icon_url;
  // A site guessed from a word ("disney" → disney.com): a site of the
  // history may take its place.
  bool guessed_site = false;
  // The row of a site ("linkedin.com", SiteItem()): typed as the start of
  // its name, it is completed in the field instead of listed.
  bool site = false;
  // A tab of another Space: ↵ goes there (never chosen first).
  bool other_space = false;
  std::u16string trailing;  // Space name, "hier", a shortcut...
  std::optional<SkColor> dot;  // Space color before `trailing`.
  int score = 0;
  base::OnceClosure run;
  // ⌘↵ and ⇧↵ instead of `run` when set (a favorite's site: a new tab, a
  // separate window), rather than the split of ⌘↵.
  base::OnceClosure run_command;
  base::OnceClosure run_shift;
  // The resources dashboard: the tab of the row (the selection follows it
  // when rows are sorted again).
  std::optional<tabs::TabHandle> tab;
  // Layouts: the saved layout of the row (⌘⌫ deletes it).
  std::string layout_id;
};

// The command bar (design: "Écrans clés", section 7): a palette over the web
// zone with fuzzy search on every Space's tabs, favorites, pinned sites,
// history and actions; ↑↓ to navigate, ↵ to open, esc to close. Opened by
// Cmd+T, "+ Nouvel onglet" and a click on the address field (then laid over
// the field, prefilled with the page's URL, which it can copy, and ↵
// navigates the current tab).
class CommandBar : public views::WidgetObserver,
                   public views::TextfieldController {
 public:
  CommandBar(BrowserView* browser_view, SpacesController* controller);
  CommandBar(const CommandBar&) = delete;
  CommandBar& operator=(const CommandBar&) = delete;
  ~CommandBar() override;

  // `current_page`: start from the page's URL and replace it on ↵.
  void Show(bool current_page);
  // A click on the address field `field`: the page's URL, over the field.
  void ShowAt(views::View* field);
  // The resources dashboard (⌥⌘R; design: the command bar's "Tableau de
  // bord des ressources"): every tab, heaviest first, with its memory and
  // CPU, the extensions and the browser itself, live; "Geler les onglets
  // inactifs" first. Typing filters the tabs.
  void ShowResources();
  // History (⌘Y): every visit, newest first, each marked with the Space it
  // was made in; "Tous" (shared history) or one Space, chosen with the
  // chips under the search field or ⇥. Typing searches it.
  void ShowHistory();
  // Layouts (⌃⌘L; layouts.h): "Enregistrer la disposition actuelle" (the
  // text typed names it), then the saved ones: ↵ brings one back, ⌘⌫
  // deletes it.
  void ShowLayouts();
  // "Oublier ce site" (forget_site.h), asked first: ↵ forgets the site of
  // `url`, esc leaves it.
  void ShowForgetSite(const GURL& url);
  void Close();
  bool IsShowing() const { return widget_ != nullptr; }
  base::WeakPtr<CommandBar> GetWeakPtr() { return weak_factory_.GetWeakPtr(); }
  // Development aids: replace the search text, keep the palette open when
  // it loses focus (screenshots taken while another app is in front).
  void SetQuery(const std::u16string& query);
  void set_keep_open(bool keep_open) { keep_open_ = keep_open; }

  // views::TextfieldController:
  void ContentsChanged(views::Textfield* sender,
                       const std::u16string& new_contents) override;
  bool HandleKeyEvent(views::Textfield* sender,
                      const ui::KeyEvent& key_event) override;

  // views::WidgetObserver:
  void OnWidgetActivationChanged(views::Widget* widget, bool active) override;
  void OnWidgetDestroying(views::Widget* widget) override;

 private:
  class ContentsView;
  class SpaceChips;

  // `field`: where the palette goes, in screen coordinates (the address
  // field it opens from); centered on the web zone otherwise.
  void ShowOver(bool current_page, std::optional<gfx::Rect> field);
  void UpdateResults();
  void UpdateResourceResults(const std::u16string& query);
  void OnHistory(std::u16string query, history::QueryResults results);
  // The rows' favicons not found yet: asked for, each once; the rows show
  // them as they come.
  void FetchIcons();
  void OnIcon(GURL url, ui::ImageModel icon);
  // A known site whose address starts with `word` (open tabs, favorites,
  // pinned sites, archived tabs): its address, or an invalid one.
  GURL KnownSiteFor(const std::u16string& word) const;
  // The row "disney.com" (with its favicon). `guessed`: after the search,
  // which ↵ runs.
  CommandItem SiteItem(const GURL& url, bool guessed);
  void UpdateHistoryResults(const std::u16string& query);
  void UpdateLayoutResults(const std::u16string& query);
  void UpdateForgetResults();
  // The row's layout (⌘⌫), or the windows saved under the text typed.
  void DeleteSelectedLayout();
  void SaveLayoutNamed(const std::u16string& name);
  void OnHistoryPage(history::QueryResults results);
  // History: all Spaces (nullopt), or one.
  void SetHistorySpace(std::optional<std::string> space_id);
  // ⇥ / ⇧⇥: the next (previous) choice of SetHistorySpace().
  void CycleHistorySpace(bool back);
  void Rebuild();
  // The rest of the site's name after the text typed ("link" → "edin.com",
  // "" when typed whole), when the field completes it: then the site's row
  // is not listed. `selected`: only while ↵ goes to that site.
  std::optional<std::u16string> Completion(bool selected) const;
  void Select(int index);
  // `split`: show the result next to the current page.
  void RunSelected(bool command, bool shift);
  void Run(size_t index, bool split);
  void Open(const GURL& url);
  // A window without sidebar (a popup) showing `url`.
  void OpenInSeparateWindow(const GURL& url);
  gfx::Rect BoundsFor(int height) const;

  const raw_ptr<BrowserView> browser_view_;
  const raw_ptr<SpacesController> controller_;
  std::unique_ptr<views::Widget> widget_;
  raw_ptr<ContentsView> contents_ = nullptr;
  bool replace_current_ = false;
  std::optional<gfx::Rect> field_;
  // The field is a page bar's address: centered on it.
  bool centered_ = false;
  // The page's URL, as the palette opened over the field showed it.
  std::u16string page_url_;
  bool keep_open_ = false;
  // The resources dashboard: its measures while it shows, and the query its
  // rows were last built for (a refresh keeps the selection).
  std::unique_ptr<ResourceSampler> sampler_;
  std::u16string resources_query_;
  // The history mode, and the Space it shows (nullopt: all).
  bool history_mode_ = false;
  std::optional<std::string> history_space_;
  bool layouts_mode_ = false;
  // The page whose site "Oublier ce site" asks about (empty: not asking).
  GURL forget_url_;
  std::vector<CommandItem> items_;
  std::vector<CommandItem> history_items_;
  int selected_ = 0;
  // The first line (section title or row) shown: the list scrolls to keep
  // the selected row in the palette's room.
  int first_line_ = 0;
  // The single word typed when it may be a site ("disney"), else empty.
  std::u16string site_word_;
  // The field's text before its last change, and whether that change added
  // to its end (typing, not ⌫): only then is a site completed in the field.
  std::u16string typed_before_;
  bool complete_ = false;
  // Favicons found (empty: none), by page address; the ones asked for.
  std::map<GURL, ui::ImageModel> icons_;
  base::CancelableTaskTracker history_tracker_;
  base::CancelableTaskTracker icon_tracker_;
  base::ScopedObservation<views::Widget, views::WidgetObserver>
      widget_observation_{this};
  base::WeakPtrFactory<CommandBar> weak_factory_{this};
};

}  // namespace bro

#endif  // BRO_BROWSER_UI_COMMAND_BAR_H_
