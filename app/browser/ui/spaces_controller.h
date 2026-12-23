#ifndef BRO_BROWSER_UI_SPACES_CONTROLLER_H_
#define BRO_BROWSER_UI_SPACES_CONTROLLER_H_

#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "base/callback_list.h"
#include "base/containers/flat_map.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/timer/timer.h"
#include "bro/browser/ui/memory_watch.h"
#include "bro/browser/spaces/archive.h"
#include "bro/browser/spaces/arc_import.h"
#include "bro/browser/spaces/browser_import.h"
#include "bro/browser/spaces/favorites.h"
#include "bro/browser/spaces/spaces_prefs.h"
#include "bro/browser/spaces/tab_space_registry.h"
#include "bro/browser/ui/split_grid.h"
#include "bro/browser/ui/tab_navigation.h"
#include "chrome/browser/resource_coordinator/lifecycle_unit_observer.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "components/prefs/pref_change_registrar.h"
#include "components/tabs/public/tab_interface.h"
#include "ui/display/display.h"

class BrowserWindowInterface;
class Profile;
class TabStripModel;
class TemplateURL;

namespace content {
class WebContents;
}

namespace performance_manager::freezing {
class FreezingVote;
}

namespace bro {

// Shows one Space at a time in a browser window.
//
// Chromium has no hidden tabs, so a Space is a filter: every tab belongs to a
// Space (bro::spaces registry, persisted in the session), and the sidebar only
// lists the active Space's tabs. Invariant: the active tab is always in the
// active Space. Tabs of the other Spaces are frozen, which keeps a background
// Space from using CPU.
//
// Each Space also has pinned sites (in folders or not). A tab opened from a
// pinned site is linked to it and shown in its place; the other tabs of the
// Space are "Aujourd'hui" (today) tabs.
//
// Favorites are shared by the Spaces: a favorite's tab belongs to no Space,
// so going to it never switches Space and it is never frozen with one. A
// Space can have its own instead (Space::own_favorites, from its menu):
// their tabs are of that Space (its profile, frozen with it).
//
// Lightness: a background Space's tabs are frozen at once; in the shown
// Space, a tab is frozen after kFreezeAfter without use. Either is put to
// sleep (discarded: its memory is freed, it reloads when shown again) after
// kSleepAfter without use. Never the shown tab or the other half of its
// split, nor favorites (their unread counts must stay live); Chromium also
// refuses tabs playing sound, capturing, or with an unsaved form.
class SpacesController : public TabStripModelObserver,
                         public spaces::TabSpaceObserver,
                         public resource_coordinator::LifecycleUnitObserver,
                         public TabNavigationDelegate,
                         public MemoryWatch::Observer {
 public:
  static constexpr base::TimeDelta kFreezeAfter = base::Minutes(5);
  // Sooner in the focus mode (focus_session.h).
  static constexpr base::TimeDelta kFreezeAfterInFocus = base::Minutes(1);
  static constexpr base::TimeDelta kSleepAfter = base::Minutes(30);
  // The Mac short of memory: sooner; very short: sooner still.
  static constexpr base::TimeDelta kSleepAfterShort = base::Minutes(10);
  static constexpr base::TimeDelta kSleepAfterCritical = base::Minutes(1);

  // What a tab row shows besides its title.
  struct TabState {
    bool frozen = false;    // Paused, still in memory.
    bool sleeping = false;  // Discarded: reloads when shown.
    bool loading = false;
    bool audible = false;
    bool muted = false;  // By the user: silent whatever it plays.
    // Its title's count went up since it was last shown (a new mail, a
    // YouTube notification): a dot on its icon.
    bool news = false;
  };

  explicit SpacesController(BrowserWindowInterface* browser);
  // The controller of a Bro window, or null.
  static SpacesController* FromWindow(BrowserWindowInterface* window);
  BrowserWindowInterface* window() const { return browser_; }
  // The controllers of `profile`'s windows.
  static std::vector<SpacesController*> ForProfile(Profile* profile);
  SpacesController(const SpacesController&) = delete;
  SpacesController& operator=(const SpacesController&) = delete;
  ~SpacesController() override;

  Profile* profile();
  // The shown Space's (profile(), unless it has one of its own): the history,
  // the extensions and the icons of its pages.
  Profile* active_profile();
  std::string SpaceOf(const tabs::TabInterface* tab) const;
  base::WeakPtr<SpacesController> GetWeakPtr() {
    return weak_factory_.GetWeakPtr();
  }
  const std::vector<spaces::Space>& spaces() const { return spaces_; }
  const spaces::Space& active_space() const;

  // The favorites in the grid: shared, or the shown Space's own.
  const std::vector<spaces::Favorite>& favorites() const {
    return favorites_;
  }
  // Space `space_id` has its own favorites, or the shared ones. The first
  // time, its own start as a copy of the shared ones.
  void SetOwnFavorites(const std::string& space_id, bool own);
  // The favorites Space `space_id` shows become the ones of every Space:
  // the shared list, which every Space then shows; the other lists (the
  // shared one before, other Spaces' own) are deleted. The tabs of a
  // deleted favorite join the new one of their site, or stay as today tabs.
  void UseFavoritesEverywhere(const std::string& space_id);
  // The other Spaces whose favorites UseFavoritesEverywhere(space_id) would
  // replace (they show a different, non-empty list), by name.
  std::vector<std::string> SpacesWithOtherFavorites(
      const std::string& space_id) const;

  // iCloud sync (bro/browser/sync): before the merged Spaces and favorites
  // are written, the first sync's new ids for this device's Spaces, pinned
  // entries and favorites, so that tabs keep theirs.
  void RenameSyncedIds(const std::map<std::string, std::string>& ids);
  // After: tabs whose pinned entry or favorite went on another device stay
  // open as today tabs (as when unpinned or removed here).
  void DropStaleTabIds();
  // The other devices' open tabs changed ("Sur l'iPhone" in the sidebar).
  void OnSyncDevicesChanged() { NotifyChanged(); }

  // Every tab of the window with its Space (favorites excluded), most
  // recently used first: the command bar searches across Spaces.
  std::vector<std::pair<tabs::TabInterface*, const spaces::Space*>> AllTabs()
      const;

  // Several windows (like Arc): every Bro window of the profile lists the
  // same tabs, pinned sites and favorites. A tab lives in one window; chosen
  // in another, it comes there with its page as it is (a video goes on
  // playing there: it never plays in two windows), and the window it left
  // shows another of its tabs.
  // The controller of the window `tab` is in, or null.
  static SpacesController* OwnerOf(const tabs::TabInterface* tab);
  // Looks again at which tabs may be frozen: an assistant begins to act in
  // one (mcp_page.h).
  void UpdateFreezing() { UpdateFreezingVotes(); }
  // The profile's Bro windows (this one too), in the order they were made:
  // the same order in every window.
  std::vector<SpacesController*> ProfileWindows() const;
  // What the sidebar lists, from every window: today's tabs of the shown
  // Space, all its open tabs ("Ouverts"), a pinned site's tab, a favorite's.
  std::vector<tabs::TabInterface*> SharedTodayTabs() const;
  std::vector<tabs::TabInterface*> SharedVisibleTabs() const;
  tabs::TabInterface* SharedTabForEntry(const std::string& entry_id) const;
  std::vector<tabs::TabInterface*> SharedTabsForFavorite(
      const std::string& favorite_id) const;
  tabs::TabInterface* SharedTabForFavorite(
      const std::string& favorite_id) const;
  // `tab` (with its split), in another window, comes to this one, shown.
  void BringHere(tabs::TabInterface* tab);

  // Tabs of the active Space, in tab strip order (favorites excluded).
  std::vector<tabs::TabInterface*> VisibleTabs() const;
  // Tabs of the active Space not linked to one of its pinned sites.
  std::vector<tabs::TabInterface*> TodayTabs() const;
  // The open tab linked to pinned site `entry_id`, if any.
  tabs::TabInterface* TabForEntry(const std::string& entry_id) const;
  // The open tab of favorite `favorite_id` it shows, if any: a favorite
  // keeps any number of tabs of its site (the prototype's grouped
  // favorite), the last one chosen is shown.
  tabs::TabInterface* TabForFavorite(const std::string& favorite_id) const;
  // All of them, in the order they joined (or were put in, its menu).
  std::vector<tabs::TabInterface*> TabsForFavorite(
      const std::string& favorite_id) const;
  bool IsFavoriteTab(const tabs::TabInterface* tab) const;
  // Linked to one of the Space's pinned sites.
  bool IsPinnedTab(const tabs::TabInterface* tab) const;
  // A Space's empty page (kHomeKey).
  bool IsHomeTab(const tabs::TabInterface* tab) const;
  bool IsActiveTab(const tabs::TabInterface* tab) const;
  tabs::TabInterface* ActiveTab() const;
  TabState StateOf(tabs::TabInterface* tab) const;
  // The shown Space, saved in the session as the window's.
  void SaveActiveSpace();
  // Updates `tab`'s news (TabState::news); true when it changed.
  bool UpdateNews(tabs::TabInterface* tab);
  // A pinned site or favorite whose title holds a count (Gmail, YouTube):
  // never frozen or put to sleep, so that its news comes.
  bool WaitsForNews(tabs::TabInterface* tab) const;
  // Whether `tab` is the shown tab or the other half of its split.
  bool IsShown(tabs::TabInterface* tab) const;
  // The tab in the shelf's mini player (shelf.h), or none: never frozen nor
  // put to sleep, so that its play button still plays once it is paused.
  void SetMediaTab(std::optional<tabs::TabHandle> tab);
  // The tab's name: the one the user gave it, or its page's title.
  std::u16string TitleOf(tabs::TabInterface* tab) const;
  // Names `tab` ("" gives it back its page's title).
  void RenameTab(tabs::TabInterface* tab, const std::u16string& title);

  // Spaces.
  void ActivateSpace(const std::string& space_id);
  void AddSpace();
  void RenameSpace(const std::string& space_id, const std::string& name);
  // Moves the Space to `index` in the Space bar.
  void MoveSpace(const std::string& space_id, size_t index);
  void SetSpaceHue(const std::string& space_id, int hue);
  // Its color and gradient at once.
  void SetSpaceTint(const std::string& space_id,
                    const spaces::SpaceTint& tint);
  // The window shows an ambiance before it is chosen (the color under the
  // pointer in the Space menu), or the active Space's again (nullopt).
  void PreviewTint(std::optional<spaces::SpaceTint> preview);
  const std::optional<spaces::SpaceTint>& tint_preview() const {
    return tint_preview_;
  }
  // A Space's search engine (the command bar's "Rechercher", and
  // space_search_hook.h): a keyword of
  // SearchEngines(), or "" for the browser's default.
  void SetSpaceSearch(const std::string& space_id, const std::string& keyword);
  // Bro's engine, `keyword`'s, for every Space: the browser's default (the
  // Spaces' own choices of before go).
  void SetSearchEngine(const std::string& keyword);
  // Once the engines are loaded: a Space's own engine of before (Bro then
  // had one per Space) becomes Bro's, the shown Space's first.
  void AdoptSpaceSearch();
  // The engines offered: the browser's default first, then the others it
  // knows (built in or added in its settings).
  std::vector<const TemplateURL*> SearchEngines() const;
  // The active Space's engine, or the default; null if there is none.
  const TemplateURL* SearchEngine() const;
  // That of the Space `space_id`.
  const TemplateURL* SearchEngineFor(const std::string& space_id) const;
  // space_search_hook.h: `url`, a search made with the default engine in
  // `contents`, made with the engine of its tab's Space instead.
  static std::optional<GURL> SpaceSearchUrl(content::WebContents* contents,
                                            const GURL& url);
  // `terms` searched with it.
  GURL SearchUrl(const std::u16string& terms) const;
  // The Space's profile (profiles/space_profiles.h): `profile_id` of
  // SpaceProfiles(), or "" for the common one. Its open tabs are opened
  // again in it, once it is loaded.
  void SetSpaceProfile(const std::string& space_id,
                       const std::string& profile_id);
  // The profiles the user made, besides the common one.
  std::vector<spaces::SpaceProfile> SpaceProfiles() const;
  // A new one; returns its id.
  std::string AddSpaceProfile(const std::string& name);
  // `wanted`, or "Travail 2" when a profile has that name.
  std::string FreeProfileName(const std::string& wanted) const;
  // Its Spaces go back to the common profile, with their tabs; its sign-ins,
  // history and passwords are erased.
  void DeleteSpaceProfile(const std::string& id);
  void RenameSpaceProfile(const std::string& id, const std::string& name);
  // `icon`: a name from bro::SpaceIconNames(); "dot" or empty: a pastille.
  void SetSpaceIcon(const std::string& space_id, const std::string& icon);
  // The Space a deleted one's tabs go to: the next one, or the previous.
  const spaces::Space* NeighborOf(const std::string& space_id) const;
  // Its open tabs go to NeighborOf(); its pinned sites are lost. Never the
  // last Space.
  void DeleteSpace(const std::string& space_id);

  // Tabs.
  void ActivateTab(tabs::TabInterface* tab);
  void CloseTab(tabs::TabInterface* tab);
  // `url` in a new tab of the active Space, shown or in the background.
  tabs::TabInterface* OpenTab(const GURL& url, bool foreground);
  // A new tab on the home page of the active Space's search engine
  // (google.com, duckduckgo.com…): the sidebar's "Nouvel onglet".
  void OpenSearchHome();
  // A copy of `tab` (its history too), right below it in its Space: a
  // pinned site's copy is pinned too, in its folder.
  void DuplicateTab(tabs::TabInterface* tab);
  void SetMuted(tabs::TabInterface* tab, bool muted);
  void NewTab();
  // The active Space has no tab: its empty page (the new tab page, listed
  // nowhere) rather than a new tab, and no other Space shown.
  void ShowSpaceHome();
  // A new tab of the active Space showing `url`, shown (Réglages de Bro's
  // links to Chromium's pages).
  void OpenInNewTab(const GURL& url);
  // A new tab of Space `space_id` showing `url`, shown with its Space, the
  // window brought forward (a link routed to it: little_bro.h).
  void OpenInSpace(const std::string& space_id, const GURL& url);
  // `contents` (a page of Little Bro) becomes a tab of Space `space_id`,
  // shown the same way; its pages are opened again in the Space's
  // profile if it was made in another.
  void AdoptInSpace(std::unique_ptr<content::WebContents> contents,
                    const std::string& space_id);
  // The same, next to the page this window shows (a split); in a favorite's
  // split, it becomes one of the favorite's pages. A tab of the shown Space
  // when there is no room for it.
  void AdoptNextToShown(std::unique_ptr<content::WebContents> contents);
  bool CanSplitNextToShown() const;
  // Closes every "Aujourd'hui" tab of the active Space.
  void CleanToday();
  // Puts every background Space's tab to sleep now, idle or not.
  void SleepBackgroundTabs();
  // The resources dashboard's "Geler les onglets inactifs": every tab not
  // shown, of every Space, but favorites and tabs playing sound; and what
  // they hold now (bytes, estimated by Chromium per page).
  void SleepInactiveTabs();
  int64_t InactiveTabsMemory() const;

  // Archive (like Arc): a today tab unused for ArchiveAfter() is closed and
  // kept in the archive, where the command bar finds it.
  std::vector<spaces::ArchivedTab> ArchivedTabs();
  // Those of the active Space (the sidebar's box), most recent first.
  std::vector<spaces::ArchivedTab> ActiveSpaceArchive();
  void ClearActiveSpaceArchive();
  // Opens `tab` again in the Space shown (never switching Space) and takes
  // it out of the archive.
  void RestoreArchived(const spaces::ArchivedTab& tab);
  // "Oublier ce site" (forget_site.h): the site of `url` forgotten, in every
  // Space, and taken out of the archive; its open tabs load again after,
  // signed out.
  void ForgetSite(const GURL& url);
  // The archive delay, in hours (0: never); shared by every window.
  int ArchiveAfterHours();
  void SetArchiveAfterHours(int hours);

  // "Importer" (import_service.h). Another browser's Spaces (Arc's, Zen's):
  // merged by name into Bro's, their pinned sites added when not there yet,
  // and its favorites (added when their site is not one yet).
  struct ArcImportResult {
    size_t spaces = 0;
    size_t pinned = 0;
    size_t favorites = 0;
    // The Bro Space each one went to, by its id in the other browser.
    std::map<std::string, std::string> targets;
    // The Spaces' profile each of Arc's went to, by its folder: not the ones
    // that went to the common profile.
    std::map<std::string, std::string> profiles;
  };
  struct ImportedSpaces {
    spaces::ArcImport spaces;
    std::vector<spaces::SiteIcon> icons;
    // Arc's profiles other than its first Space's, their name by their
    // folder: each comes in as a profile of Bro's. The first Space's is the
    // common one.
    std::map<std::string, std::string> profile_names;
  };
  // Arc's, with its icons; nullopt when its sidebar was not found. Blocking.
  static std::optional<ImportedSpaces> ReadArcSpaces();
  ArcImportResult AddImportedSpaces(ImportedSpaces read);
  // Both at once, reading off the UI thread (the onboarding's "Importer").
  void ImportFromArc(
      base::OnceCallback<void(std::optional<ArcImportResult>)> done);
  // Another browser's bookmarks go into a folder of its `name` in the active
  // Space (closed, made when not there; sites already pinned in the Space are
  // not added again), their icons into the favicon database. How many came
  // in.
  size_t AddImportedBookmarks(const std::string& name,
                              spaces::PinnedTree bookmarks,
                              std::vector<spaces::SiteIcon> icons);

  // Pinned sites and folders of the active Space. OpenEntry and Unpin take a
  // copy: they rebuild the sidebar row whose id they are often given.
  void OpenEntry(std::string entry_id);
  void PinTab(tabs::TabInterface* tab, const std::string& folder_id);
  void PinActiveTab();
  void Unpin(std::string entry_id);
  // A tab (a split: all of it) or a pinned site dropped on another Space's
  // pastille: a pinned site stays pinned there (at the end), an open tab
  // joins its today's tabs. The shown page takes the user along.
  void MoveToSpace(tabs::TabInterface* tab,
                   const std::string& entry_id,
                   const std::string& space_id);
  bool CanMoveToSpace(tabs::TabInterface* tab,
                      const std::string& entry_id,
                      const std::string& space_id) const;
  void MoveEntry(const std::string& entry_id, const std::string& folder_id);
  // Drag and drop: next to another pinned site or folder (before it, or after
  // with `after`).
  void MoveEntryNextTo(const std::string& entry_id,
                       const std::string& anchor_id,
                       bool after);
  void PinTabNextTo(tabs::TabInterface* tab,
                    const std::string& anchor_id,
                    bool after);
  // Moves `tab` (with its split) next to `anchor` (and its split) in today's
  // list (every window's, the sidebar's "Aujourd'hui") and the tab strips.
  // From another window, `tab` comes here.
  void MoveTabNextTo(tabs::TabInterface* tab,
                     tabs::TabInterface* anchor,
                     bool after);
  // "Ranger": today's tabs in groups, each under its title in the sidebar
  // (the tabs of no group first, then each group in the given order; a
  // group of one tab is no group). Only "Ranger" groups: a new tab is of
  // no group (it goes before the groups, and nothing else moves); a tab the
  // user drops next to another joins that one's group.
  std::string TopicOf(tabs::TabInterface* tab) const;
  // The topic value of `tab`, of this window (in its session).
  void SetTabTopicValue(tabs::TabInterface* tab, const std::string& topic);
  void SetTopics(
      const std::vector<std::pair<std::string,
                                  std::vector<tabs::TabInterface*>>>& groups);
  void SetTopic(tabs::TabInterface* tab, const std::string& topic);
  // A group's title gone: its tabs go before the groups.
  void Ungroup(const std::string& topic);
  void CloseTopic(const std::string& topic);
  // The group `topic` called `name` (trimmed; empty: unchanged). Named as
  // another group (case aside), it joins that one.
  void RenameTopic(const std::string& topic, const std::string& name);
  // `tab` (with its split) at the end of group `topic`, from wherever it
  // was (another group, none, another window).
  void MoveToTopic(tabs::TabInterface* tab, const std::string& topic);
  // Today's tabs back in order (SetTopics): the ones of no group before
  // the groups. Soon after a change of the strip, once.
  void OrderTopicsSoon();
  // A new folder at the root, or inside `parent_id` (opened).
  void NewFolder(const std::string& parent_id = "");
  // The active Space's folder named `name` at the root, made (at the top)
  // when there is none: its id. For the AI assistants (mcp_server.h).
  std::string FolderNamed(const std::string& name);
  // A row dropped onto another (Firn's groups): the dragged one (open `tab`,
  // or pinned site `entry_id`) and the target (open `onto_tab`, pinned site
  // `onto_entry`, or both) end up together among the pinned sites: in the
  // target's folder if it has one, else in a new folder at the target's
  // place, named at once. Not for favorites' tabs or splits.
  bool CanGroupRows(tabs::TabInterface* onto_tab,
                    const std::string& onto_entry,
                    tabs::TabInterface* tab,
                    const std::string& entry_id) const;
  void GroupRows(tabs::TabInterface* onto_tab,
                 const std::string& onto_entry,
                 tabs::TabInterface* tab,
                 const std::string& entry_id);
  // The folder just made, once: the sidebar opens its name for editing.
  std::string TakeEntryToRename();
  void RenameEntry(const std::string& entry_id, const std::string& title);
  // A pinned site's tab keeps its link wherever it goes: whether `tab` left
  // it (not for where the link itself redirects), back to it, and the link
  // replaced by the page the tab shows.
  bool IsAwayFromLink(tabs::TabInterface* tab,
                      const std::string& entry_id) const;
  void ReturnToLink(std::string entry_id);
  void UpdateLink(const std::string& entry_id);
  // A folder's icon color (a Space hue), or neutral.
  void SetFolderHue(const std::string& folder_id, std::optional<int> hue);
  void ToggleFolder(const std::string& folder_id);
  // Deletes the folder; its sites move to the root.
  void DeleteFolder(const std::string& folder_id);

  // Favorites (every Space).
  // Shows the favorite's tab, opening its site if none; on the favorite
  // already shown, its next tab.
  void OpenFavorite(const std::string& favorite_id);
  // Shows the favorite's `index`th tab.
  void ShowFavoriteTab(const std::string& favorite_id, size_t index);
  // The favorite's `from`th tab moved to be its `to`th (its menu's list,
  // its dots). Both in this window or both in another one.
  void MoveFavoriteTab(const std::string& favorite_id, size_t from, size_t to);
  // Closes the favorite's tab it shows (or its `index`th): its next one takes
  // its place, the previous one after the last; shown if the closed one was.
  void CloseFavoriteTab(const std::string& favorite_id,
                        std::optional<size_t> index = std::nullopt);
  // Whether `tab` can join the favorite: an open tab of any site (as in the
  // onboarding's mockup), not already a favorite's, nor in a split.
  bool CanGroupIntoFavorite(const std::string& favorite_id,
                            tabs::TabInterface* tab) const;
  // `tab` joins the favorite and is shown, after its other tabs.
  void GroupIntoFavorite(const std::string& favorite_id,
                         tabs::TabInterface* tab);
  // Opens `url` in a new tab of the favorite (the command bar's "Regrouper
  // dans"), shown.
  void OpenInFavorite(const std::string& favorite_id, const GURL& url);
  // The favorite's tabs side by side (a split of up to 4 pages: the first
  // ones of its list).
  void SplitFavorite(const std::string& favorite_id);
  // Its tabs but the first go back to the active Space's today tabs.
  void UngroupFavorite(const std::string& favorite_id);
  // Closes its sleeping tabs (the first one stays).
  void CloseSleepingFavoriteTabs(const std::string& favorite_id);
  // Closes all its tabs but the one shown.
  void CloseOtherFavoriteTabs(const std::string& favorite_id);
  // `tab` becomes a favorite, at `index` (the end by default).
  void AddFavorite(tabs::TabInterface* tab,
                   std::optional<size_t> index = std::nullopt);
  // Pinned site `entry_id` (not open) becomes a favorite too, at `index`.
  void AddFavoriteFromEntry(const std::string& entry_id, size_t index);
  // Moves favorite `favorite_id` to `index`.
  void MoveFavorite(const std::string& favorite_id, size_t index);
  void RemoveFavorite(const std::string& favorite_id);
  void SetFavoriteSize(const std::string& favorite_id, spaces::TileSize size);

  // Split view (Chromium's, up to 4 pages in Bro: split_grid.h). The sidebar
  // shows a split as one row.
  // Whether `tab` and `with` can make a new split: two different open tabs,
  // neither a favorite nor already in a split.
  bool CanSplit(tabs::TabInterface* with, tabs::TabInterface* tab) const;
  // Shows `tab` next to `with` and activates it; `tab` joins `with`'s Space.
  void SplitTabs(tabs::TabInterface* with, tabs::TabInterface* tab);
  // Tabs of `tab`'s split in display order, or empty.
  std::vector<tabs::TabInterface*> SplitTabsOf(tabs::TabInterface* tab) const;
  // On the split of `member`:
  void Unsplit(tabs::TabInterface* member);
  void ReverseSplit(tabs::TabInterface* member);
  // Side by side ↔ stacked.
  void ToggleSplitLayout(tabs::TabInterface* member);
  bool IsSplitStacked(tabs::TabInterface* member) const;
  // How the pages of `member`'s split are laid out (empty when not split).
  SplitGrid SplitGridOf(tabs::TabInterface* member) const;
  // ⌥⌘S: separates the shown split, or splits the shown tab with the last
  // one used in its Space.
  void ToggleSplitWithRecent();
  // "Ouvrir en split à droite / en bas": `tab` next to the shown page (or,
  // for the shown tab, the last one used next to it).
  bool CanOpenInSplit(tabs::TabInterface* tab) const;
  void OpenInSplit(tabs::TabInterface* tab, bool below);
  // Whether `tab` can join the shown page: a new split with it, or the
  // shown split while it has fewer than 4 pages. Not a favorite, nor a tab
  // already in a split.
  bool CanJoinSplit(tabs::TabInterface* tab) const;
  // `tab` joins the shown page (or split) on `side` of `anchor`, one of its
  // pages (the shown one when null), taking half of its room; then shown.
  void JoinSplit(tabs::TabInterface* tab,
                 tabs::TabInterface* anchor,
                 SplitSide side);
  // `member` leaves its split, which goes on with its other pages; a split
  // of 2 ends. A page of the split is shown in its stead if it was.
  void RemoveFromSplit(tabs::TabInterface* member);

  // Picture-in-Picture when the user leaves the window for another app or
  // window, a moment after it lost focus (not for this window's menus or
  // command bar), and its end when the user comes back (auto_pip.h). Only
  // once the window is out of sight (covered, minimized): left for another
  // screen, it keeps its video; never while the window or the video is full
  // screen. `force` skips the focus and sight checks (tests).
  void WindowLeft(bool force = false);
  // The left window went out of sight (SightWatch).
  void WindowOutOfSight();
  bool ShowsFullscreen();
  void WindowReturnedForTest() { WindowReturned(); }

  // "Geler l'onglet": puts a tab that isn't shown to sleep now.
  bool CanSleep(tabs::TabInterface* tab) const;
  void SleepTab(tabs::TabInterface* tab);

  // Native windows, for setups with several screens (one window each).
  // Screens from left to right: screen N is Screens()[N - 1].
  static std::vector<display::Display> Screens();
  // Index in Screens() of the screen showing this window.
  size_t CurrentScreen() const;
  // Whether `tab` (with its split) can leave for a new window: not when it
  // is all the window shows.
  bool CanMoveToNewWindow(tabs::TabInterface* tab) const;
  // Moves `tab` (with its split) to a new window and returns it.
  BrowserWindowInterface* MoveToNewWindow(tabs::TabInterface* tab);
  // Same, the new window (or this one, when `tab` is all it shows) placed
  // under `point` (screen coordinates): a tab dropped outside the window.
  void MoveToNewWindowAt(tabs::TabInterface* tab, const gfx::Point& point);
  // Another Bro window of this profile at `point` (screen coordinates), the
  // one on top; null if none.
  BrowserWindowInterface* OtherWindowAt(const gfx::Point& point) const;
  // Whether `tab` (with its split) can join another window: even when it
  // is all this one shows (this window then closes).
  bool CanMoveToWindow(tabs::TabInterface* tab) const;
  // Moves `tab` (with its split) into `target`, next to the page it shows
  // and in the Space it shows, then shows it there: a tab dropped on another
  // window.
  void MoveToWindow(tabs::TabInterface* tab, BrowserWindowInterface* target);
  // Shows `tab` on screen `screen` (index in Screens()), filling its work
  // area: in a new window, or this window itself when `tab` is all it
  // shows.
  void SendToScreen(tabs::TabInterface* tab, size_t screen);
  // Same, then in full screen on that screen (macOS full screen of that
  // display): a page to present or watch on another screen.
  void SendToScreenFullscreen(tabs::TabInterface* tab, size_t screen);
  // Layouts (layouts.h): the pages the window shows, the shown tab then the
  // other pages of its split (in its order)…
  std::vector<GURL> ShownPages() const;
  // …and showing them again in the active Space: for each, its open tab
  // (the same page), else its pinned site, else a new tab; two or more side
  // by side in a split (`stacked`: two one above the other).
  void ShowPages(const std::vector<GURL>& urls, bool stacked);
  // Same, on `display`.
  void ShowOnDisplay(tabs::TabInterface* tab, const display::Display& display);
  void FullscreenOnDisplay(tabs::TabInterface* tab,
                           const display::Display& display);

  // Anything the sidebar shows changed (Spaces, pinned sites, tab list,
  // active tab, or a tab's title / favicon / loading state).
  base::CallbackListSubscription RegisterOnChanged(base::RepeatingClosure cb);

  // TabStripModelObserver:
  void OnTabStripModelChanged(TabStripModel* model,
                              const TabStripModelChange& change,
                              const TabStripSelectionChange& selection) override;
  void OnTabChangedAt(tabs::TabInterface* tab,
                      TabChangeType change_type) override;
  void OnSplitTabChanged(const SplitTabChange& change) override;
  // `tab` shown in a split: its other pages load too.
  void LoadSplitPages(tabs::TabInterface* tab);
  // The pages shown are awake. Chromium only reloads a sleeping tab in the
  // active window: one shown while Bro is behind (an assistant's "show tab")
  // would stay blank.
  void WakeShownPages();

  // spaces::TabSpaceObserver:
  void OnTabDataChanged(tabs::TabHandle tab) override;
  void OnWindowRestored(int32_t window_id,
                        const spaces::TabData& data) override;

  // TabNavigationDelegate: ⌘1…9 and Ctrl+Tab follow the sidebar: open
  // favorites, open pinned sites, then today's tabs.
  std::vector<tabs::TabInterface*> NavigableTabs() override;

  // resource_coordinator::LifecycleUnitObserver:
  void OnLifecycleUnitStateChanged(
      resource_coordinator::LifecycleUnit* lifecycle_unit,
      resource_coordinator::LifecycleUnitState last_state) override;

  // A site's icon (StableSiteIcon) arrived: the sidebar shows it.
  base::OnceClosure SiteIconReadyCallback();

 private:
  spaces::Space& mutable_active_space();
  // The profile new tabs of the window go to: the shown Space's.
  std::string NewTabProfile() const;
  // The profile `tab` belongs in: its Space's, or its shared favorite's.
  std::string ExpectedProfile(tabs::TabInterface* tab) const;
  // Opens `tab` again in ExpectedProfile() when it is in another one (its
  // Space changed, or its Space's profile): its page's state and forms are
  // lost, its history kept.
  void EnsureProfile(tabs::TabHandle tab);
  // The Space of a tab just opened with `contents`: the shown one, or, for a
  // page of another profile (opened by a page or an extension of a Space not
  // shown), its opener's or the first Space on that profile.
  std::string SpaceOfNewTab(content::WebContents* contents);
  void EnsureProfiles();
  // A profile's first Space starts with the common favorites.
  void ShareFavoritesWith(const std::string& profile_id);
  // Tags the visits of `tab` with its Space (kHistoryTagPrefix), or none
  // for a favorite's tab.
  void TagHistory(tabs::TabInterface* tab);
  // This window's tabs of Space `space_id` (VisibleTabs' rule), and those
  // not linked to one of its pinned sites (TodayTabs').
  std::vector<tabs::TabInterface*> VisibleTabsOf(
      const std::string& space_id) const;
  std::vector<tabs::TabInterface*> TodayTabsOf(
      const std::string& space_id) const;
  bool HasSpace(const std::string& space_id) const;
  // Sets a Bro value on the tab and writes it to the session.
  void SetTabValue(tabs::TabInterface* tab,
                   const std::string& key,
                   const std::string& value);
  // Most recently active tab of `space_id`, or null.
  tabs::TabInterface* LastActiveTabOf(const std::string& space_id) const;
  void SetActiveSpace(const std::string& space_id);
  void SaveSpaces();
  // Pins `tab` at the end of `folder_id`, or next to `anchor_id` when set.
  void PinTabAt(tabs::TabInterface* tab,
                const std::string& folder_id,
                const std::string& anchor_id,
                bool after);
  // How long `tab` has not been shown (Chromium only keeps when a tab was
  // last shown, not when it was left).
  base::TimeDelta IdleTime(tabs::TabInterface* tab,
                           base::TimeTicks now) const;
  void UpdateFreezingVotes();
  // Not shown, not a favorite, not sleeping, and safe to put to sleep.
  bool IsInactiveForSleep(tabs::TabInterface* tab) const;
  // Whether Chromium's own policy would put `tab` to sleep unnoticed: not a
  // page being edited, capturing, playing or recently audible, with DevTools
  // open... (its proactive discarding rules; the recent visit is ignored,
  // the user asks for it). The discard Bro calls checks none of this.
  bool MaySleep(tabs::TabInterface* tab) const;
  // The pages the window shows: the active tab, or its split.
  std::vector<tabs::TabInterface*> ShownTabs() const;
  void WindowReturned();
  // Splits `pages` (open tabs, none in a split), in this order, with
  // `visual_data`: Chromium only splits neighbor tabs, so they are first
  // moved next to `stay`, one of them, which keeps its place.
  void SplitInOrder(const std::vector<tabs::TabInterface*>& pages,
                    const split_tabs::SplitTabVisualData& visual_data,
                    tabs::TabInterface* stay);
  // After a split of 3 or 4 pages lost some (closed, or gone to another
  // window: Chromium then ends the split), splits the others again.
  void ResplitRemaining(std::vector<tabs::TabHandle> pages,
                        split_tabs::SplitTabVisualData visual_data);
  // The layout of a split of 3 or 4 pages, kept on its tabs; given back to
  // a restored split (which comes back in the default layout).
  void SaveSplitGrid(const std::vector<tabs::TabInterface*>& pages,
                     const split_tabs::SplitTabVisualData& visual_data);
  void RestoreSplitGrid(split_tabs::SplitTabId split_id, SplitGrid grid);
  // The tab of the active Space used last that can split with `active`.
  tabs::TabInterface* RecentSplitPartner(tabs::TabInterface* active) const;
  // Discards tabs unused for kSleepAfter (with `force`, every background
  // Space's tab at once).
  void PutIdleTabsToSleep(bool force = false,
                          base::TimeDelta after = kSleepAfter);
  // MemoryWatch::Observer:
  void OnMemoryShort(bool critical) override;
  void OnRunawayPage(content::WebContents* contents) override;
  void OnPagesMeasured() override;
  // Archives every Space's today tabs unused for ArchiveAfter(), except the
  // shown one, splits, tabs playing sound, tabs Chromium will not put to
  // sleep (form being filled...), and the window's last tab.
  void ArchiveIdleTabs();
  // The archive delay (pref in hours; --bro-archive-after-seconds for
  // tests); zero: never.
  base::TimeDelta ArchiveAfter();
  void OnSpacesPrefChanged();
  void OnFavoritesPrefChanged();
  // Duplicate favorites (spaces::RemoveDuplicateFavorites, from a sync):
  // gone from the pref, their tabs joining the favorite kept.
  void MergeDuplicateFavorites();
  // The favorites Space `space_id` shows: its id (its own), or empty (the
  // shared ones).
  std::string FavoriteScope(const std::string& space_id) const;
  // A list some Space shows: `scope` empty (the shared ones) or a Space's.
  bool IsShownFavoriteList(const std::string& scope) const;
  // A favorite's tab, with its site and whether it is a shared one's: taken
  // before Spaces change their choice, then given to RelinkFavoriteTabs.
  struct FavoriteTab {
    raw_ptr<tabs::TabInterface> tab;
    std::string url;
    bool shared = false;
  };
  std::vector<FavoriteTab> OpenFavoriteTabs() const;
  // Those whose list is no longer shown go to their site's favorite in the
  // one their Space (the shown one, for a shared favorite's) shows now,
  // while it has room; or stay open as tabs of that Space.
  void RelinkFavoriteTabs(const std::vector<FavoriteTab>& open);
  // The grid's favorites, out of all_favorites_ (on load, and when the
  // shown Space or its choice change).
  void UpdateGridFavorites();
  // Saves the grid's favorites with the others.
  void SaveFavorites();
  // The favorite `tab` is a tab of, if any, in a list some Space shows.
  const spaces::Favorite* FavoriteOf(const tabs::TabInterface* tab) const;
  // A favorite's tab in the grid now (never frozen nor put to sleep).
  bool IsGridFavoriteTab(const tabs::TabInterface* tab) const;
  // A shared favorite's tab: of no Space.
  bool IsSharedFavoriteTab(const tabs::TabInterface* tab) const;
  // JoinSplit, without its checks.
  void InsertInSplit(tabs::TabInterface* tab,
                     tabs::TabInterface* anchor,
                     SplitSide side);
  // `tab` joins the favorite (no checks), shown if `show`.
  void AddToFavorite(const std::string& favorite_id,
                     tabs::TabInterface* tab,
                     bool show = true);
  // A tab opened from a favorite's tab joins it, on its site and with room.
  // `tries`: while the tab is still blank (window.open), 200 ms apart.
  void GroupWithOpener(tabs::TabHandle tab, tabs::TabHandle opener, int tries);
  // `first`: the topics to put first, in that order.
  void OrderTopics(const std::vector<std::string>& first = {});
  bool order_topics_posted_ = false;
  // Today's tabs of all the profile's windows are one list (as in Arc): a
  // tab keeps its place in it when it goes to another window, and each
  // window's tab strip follows it.
  bool IsTodayTab(const tabs::TabInterface* tab) const;
  // A tab new to the list: after the today tab before it in the strip, or
  // first.
  void TakePlace(tabs::TabInterface* tab);
  // This window's tabs not in the list yet: in it.
  void TakePlaces();
  // Moved in the strip by something else than the list: the list follows.
  void RePlace(tabs::TabInterface* tab);
  bool arranging_ = false;
  // Development aids (--bro-bring-test, --bro-topics-test): every window's
  // strip and list in the log.
  static void LogTabsForTest(const char* test, const char* when);
  // `tab` (with its split) next to `anchor` (and its split) in the list.
  void PlaceNextTo(tabs::TabInterface* tab,
                   tabs::TabInterface* anchor,
                   bool after);
  // A new tab of no group that came among the groups (opened from a
  // grouped tab): just before them. Only it moves.
  void PlaceBeforeGroups(tabs::TabHandle tab);
  // Each window's tab strip (this one's) in the list's order.
  void ArrangeStrips();
  void ArrangeStrip();
  // In this window's strip only (both tabs here).
  void MoveInStrip(tabs::TabInterface* tab,
                   tabs::TabInterface* anchor,
                   bool after);
  void NotifyChanged();
  // Imported icons into the favicon database (pages without one only),
  // then the sidebar again.
  void StoreSiteIcons(std::vector<spaces::SiteIcon> icons);

  const raw_ptr<BrowserWindowInterface> browser_;
  const raw_ptr<TabStripModel> model_;
  PrefChangeRegistrar pref_registrar_;
  std::vector<spaces::Space> spaces_;
  std::vector<spaces::Favorite> favorites_;
  // Every favorite: shared, and each Space's own.
  std::vector<spaces::Favorite> all_favorites_;
  std::string entry_to_rename_;
  // The tab each grouped favorite shows (the last chosen).
  base::flat_map<std::string, tabs::TabHandle> favorite_shown_;
  std::string active_space_id_;
  // The tabs last seen playing sound (OnTabChangedAt).
  std::set<tabs::TabHandle> audible_tabs_;
  // Each tab's title count (spaces::NotificationCount) when it was last
  // shown or loaded; the tabs whose count is above it now.
  std::map<tabs::TabHandle, int> seen_counts_;
  std::set<tabs::TabHandle> news_tabs_;
  base::flat_map<tabs::TabHandle,
                 std::unique_ptr<performance_manager::freezing::FreezingVote>>
      freezing_votes_;
  base::RepeatingClosureList on_changed_;
  base::RepeatingTimer sleep_timer_;
  // When each tab stopped being shown.
  base::flat_map<tabs::TabHandle, base::TimeTicks> left_at_;
  std::optional<tabs::TabHandle> media_tab_;
  base::CallbackListSubscription window_active_subscription_;
  // The window was left but stays in sight: its page is watched until it
  // goes out of sight (then PiP) or the user comes back.
  class SightWatch;
  std::unique_ptr<SightWatch> sight_watch_;
  base::CallbackListSubscription window_inactive_subscription_;
  // The layout of each split, kept for when Chromium ends it.
  base::flat_map<split_tabs::SplitTabId, split_tabs::SplitTabVisualData>
      split_layouts_;
  std::optional<spaces::SpaceTint> tint_preview_;
  // The shown page that takes too much memory, told about once, and its
  // address then.
  std::pair<tabs::TabHandle, GURL> heavy_page_told_;
  // The same for background pages that run away.
  std::set<std::pair<tabs::TabHandle, GURL>> runaway_pages_told_;
  bool site_icon_refresh_pending_ = false;
  base::CallbackListSubscription ai_subscription_;
  base::WeakPtrFactory<SpacesController> weak_factory_{this};
};

}  // namespace bro

#endif  // BRO_BROWSER_UI_SPACES_CONTROLLER_H_
