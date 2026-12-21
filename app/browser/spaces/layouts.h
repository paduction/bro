#ifndef BRO_BROWSER_SPACES_LAYOUTS_H_
#define BRO_BROWSER_SPACES_LAYOUTS_H_

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rect_f.h"

class PrefService;

namespace user_prefs {
class PrefRegistrySyncable;
}

namespace bro::spaces {

// Layouts ("Dispositions", docs/PLAN.md §2.8): Bro's windows as they stand
// on the screens ("3 écrans = Slack | IDE docs | YouTube"), saved under a
// name and brought back in one go: each window on its screen, at its place
// (or in full screen), showing its Space and its page (or split).
inline constexpr char kLayoutsPref[] = "bro.layouts";
// ⌃⇧1…9 bring back the first nine.
inline constexpr size_t kMaxLayouts = 20;

struct LayoutWindow {
  // The screen: its id, and its number from the left (when that id is gone,
  // e.g. another Mac or a screen plugged elsewhere).
  int64_t display_id = 0;
  int screen = 0;
  // The window in its screen's work area, as fractions of it (the same place
  // on a screen of another size).
  gfx::RectF place{0, 0, 1, 1};
  bool fullscreen = false;
  std::string space_id;
  // The page shown, then the other pages of its split (in order); stacked:
  // a split of two shown one above the other.
  std::vector<std::string> pages;
  bool stacked = false;
};

struct Layout {
  std::string id;
  std::string name;
  std::vector<LayoutWindow> windows;
};

void RegisterLayoutsPrefs(user_prefs::PrefRegistrySyncable* registry);
std::vector<Layout> LoadLayouts(PrefService* prefs);
void SaveLayouts(PrefService* prefs, const std::vector<Layout>& layouts);
// Adds `layout`, or replaces the one of the same name (kept at its place).
void AddLayout(PrefService* prefs, Layout layout);
void RemoveLayout(PrefService* prefs, const std::string& id);

// `bounds` within `work_area` as fractions, and back (kept inside the work
// area, at least kMinWindowSize).
gfx::RectF PlaceIn(const gfx::Rect& bounds, const gfx::Rect& work_area);
gfx::Rect BoundsFor(const gfx::RectF& place, const gfx::Rect& work_area);
inline constexpr gfx::Size kMinWindowSize(480, 360);

// Which open window takes each window of a layout: for every saved window,
// the index of an open one (each used once), or nullopt for a new window.
// One showing its Space first, then one on its screen, then any other.
struct OpenWindow {
  std::string space_id;
  int64_t display_id = 0;
};
std::vector<std::optional<size_t>> MatchWindows(
    const std::vector<LayoutWindow>& saved,
    const std::vector<OpenWindow>& open);

}  // namespace bro::spaces

#endif  // BRO_BROWSER_SPACES_LAYOUTS_H_
