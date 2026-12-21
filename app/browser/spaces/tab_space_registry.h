#ifndef BRO_BROWSER_SPACES_TAB_SPACE_REGISTRY_H_
#define BRO_BROWSER_SPACES_TAB_SPACE_REGISTRY_H_

#include <map>
#include <optional>
#include <string>

#include "base/observer_list_types.h"
#include "components/tabs/public/tab_interface.h"

namespace content {
class WebContents;
}

// Bro's per-tab data (its Space, the pinned entry it opens...). Kept
// dependency-light so Chromium's session code can carry it: every key is
// written to the session file's per-tab extra data and restored with the tab.
namespace bro::spaces {

// Keys. All start with kKeyPrefix, which is how the session hooks find them.
inline constexpr char kKeyPrefix[] = "bro.";
inline constexpr char kSpaceKey[] = "bro.space_id";
inline constexpr char kPinnedKey[] = "bro.pinned_id";
inline constexpr char kFavoriteKey[] = "bro.favorite_id";
// "1" on a Space's empty page (SpacesController::ShowSpaceHome): the new tab
// page shown while the Space has no tab, listed nowhere, closed as soon as
// another tab is shown; a page opened in it makes it a tab.
inline constexpr char kHomeKey[] = "bro.home";
// The layout of a split of 3 or 4 pages (bro/browser/ui/split_grid.h), on
// each of its tabs: Chromium's session keeps only 2-page layouts.
inline constexpr char kSplitGridKey[] = "bro.split_grid";
// The name the user gave a tab ("Renommer…"), shown instead of its title.
inline constexpr char kTitleKey[] = "bro.title";
// The group of a today tab ("Ranger"): its title in the sidebar, over the
// tabs that share it (SpacesController::SetTopics).
inline constexpr char kTopicKey[] = "bro.topic";

using TabData = std::map<std::string, std::string>;

class TabSpaceObserver : public base::CheckedObserver {
 public:
  virtual void OnTabDataChanged(tabs::TabHandle tab) = 0;
  // Session restore gave window `window_id` (a SessionID) its tabs back;
  // `data`: its values as saved (SetWindowValue).
  virtual void OnWindowRestored(int32_t window_id, const TabData& data) {}
};

// Process-wide, UI thread only. Keyed by tab handle, which (unlike the
// WebContents) survives tab discarding. An empty value removes the key.
void SetTabValue(tabs::TabHandle tab,
                 const std::string& key,
                 const std::string& value);
std::optional<std::string> GetTabValue(tabs::TabHandle tab,
                                       const std::string& key);
void ForgetTab(tabs::TabHandle tab);

void AddObserver(TabSpaceObserver* observer);
void RemoveObserver(TabSpaceObserver* observer);

// Session restore: the restored WebContents has no tab yet, so its data is
// parked on it until the window that receives it calls TakeRestoredData().
void RememberRestoredData(content::WebContents* contents,
                          const std::map<std::string, std::string>& extra);
TabData TakeRestoredData(content::WebContents* contents);

// All data of the tab holding `contents`, for session rebuilds and tab restore.
TabData GetDataForContents(content::WebContents* contents);

// A window's values (kSpaceKey: the Space it shows), by its SessionID,
// written to the session file's per-window extra data (the window's
// controller saves each change; session rebuilds read GetWindowData).
void SetWindowValue(int32_t window_id,
                    const std::string& key,
                    const std::string& value);
TabData GetWindowData(int32_t window_id);
// Session restore, once `window_id` has its tabs: its saved values (the
// window's extra data, Bro's keys only) go to the observers.
void NotifyWindowRestored(int32_t window_id,
                          const std::map<std::string, std::string>& extra);

}  // namespace bro::spaces

#endif  // BRO_BROWSER_SPACES_TAB_SPACE_REGISTRY_H_
