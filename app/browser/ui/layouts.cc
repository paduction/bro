#include "bro/browser/ui/layouts.h"

#include <algorithm>
#include <set>
#include <utility>
#include <vector>

#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/uuid.h"
#include "bro/browser/spaces/spaces_prefs.h"
#include "bro/browser/ui/bro_strings.h"
#include "bro/browser/ui/spaces_controller.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/ui/browser_window/public/create_browser_window.h"
#include "chrome/browser/ui/exclusive_access/exclusive_access_manager.h"
#include "chrome/browser/ui/exclusive_access/fullscreen_controller.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/common/webui_url_constants.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/base_window.h"
#include "ui/display/display.h"
#include "ui/display/screen.h"
#include "url/gurl.h"

namespace bro {

namespace {

// A full screen window leaves it before it moves (macOS's animation).
constexpr base::TimeDelta kLeaveFullscreen = base::Milliseconds(900);
// It enters it once it stands on its screen.
constexpr base::TimeDelta kEnterFullscreen = base::Milliseconds(400);

// The profile's Bro windows (with a sidebar), most recently used first.
std::vector<BrowserWindowInterface*> BroWindows(Profile* profile,
                                                bool with_minimized) {
  std::vector<BrowserWindowInterface*> windows;
  ForEachCurrentBrowserWindowInterfaceOrderedByActivation(
      [&](BrowserWindowInterface* window) {
        if (window->GetProfile() == profile &&
            window->GetType() == BrowserWindowInterface::TYPE_NORMAL &&
            SpacesController::FromWindow(window) && window->GetWindow() &&
            (with_minimized || (window->GetWindow()->IsVisible() &&
                                !window->GetWindow()->IsMinimized()))) {
          windows.push_back(window);
        }
        return true;
      });
  return windows;
}

bool IsFullscreen(BrowserWindowInterface* window) {
  return ExclusiveAccessManager::From(window)
      ->fullscreen_controller()
      ->IsFullscreenForBrowser();
}

// The screen of a saved window: the same one, else the one at its number,
// else the first.
display::Display DisplayFor(const spaces::LayoutWindow& saved) {
  const std::vector<display::Display> screens = SpacesController::Screens();
  for (const display::Display& display : screens) {
    if (display.id() == saved.display_id) {
      return display;
    }
  }
  if (screens.empty()) {
    return display::Screen::Get()->GetPrimaryDisplay();
  }
  return screens[std::min<size_t>(saved.screen, screens.size() - 1)];
}

// Puts `window` at `bounds` on its screen, or in full screen there. A full
// screen window leaves it first, then comes back here (`waits`: how many
// times it may still wait for that).
void Place(base::WeakPtr<BrowserWindowInterface> window,
           gfx::Rect bounds,
           bool fullscreen,
           int waits) {
  if (!window || !window->GetWindow()) {
    return;
  }
  ui::BaseWindow* native = window->GetWindow();
  if (IsFullscreen(window.get())) {
    const bool there =
        display::Screen::Get()
            ->GetDisplayMatching(native->GetBounds())
            .work_area()
            .Intersects(bounds);
    if (fullscreen && there) {
      return;  // Already so.
    }
    if (waits == 3) {
      ExclusiveAccessManager::From(window.get())
          ->fullscreen_controller()
          ->ToggleBrowserFullscreenMode(/*user_initiated=*/true);
    }
    if (waits > 0) {
      base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
          FROM_HERE, base::BindOnce(&Place, window, bounds, fullscreen,
                                    waits - 1),
          kLeaveFullscreen);
    }
    return;
  }
  if (native->IsMinimized()) {
    native->Show();
  }
  native->SetBounds(bounds);
  if (fullscreen) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<BrowserWindowInterface> window) {
              if (window && window->GetWindow() && !IsFullscreen(window.get())) {
                ExclusiveAccessManager::From(window.get())
                    ->fullscreen_controller()
                    ->ToggleBrowserFullscreenMode(/*user_initiated=*/true);
              }
            },
            window),
        kEnterFullscreen);
  }
}

// `window` shows the saved window's Space and pages, then goes to its place.
void Apply(BrowserWindowInterface* window,
           const spaces::LayoutWindow& saved) {
  SpacesController* controller = SpacesController::FromWindow(window);
  if (!controller) {
    return;
  }
  if (std::ranges::contains(controller->spaces(), saved.space_id,
                            &spaces::Space::id) &&
      controller->active_space().id != saved.space_id) {
    controller->ActivateSpace(saved.space_id);
  }
  std::vector<GURL> pages;
  for (const std::string& page : saved.pages) {
    pages.emplace_back(page);
  }
  controller->ShowPages(pages, saved.stacked);
  const display::Display display = DisplayFor(saved);
  Place(window->GetWeakPtr(), spaces::BoundsFor(saved.place, display.work_area()),
        saved.fullscreen, /*waits=*/3);
}

// A window just made: the new tabs it began with go once its pages are open.
void CloseBlankTabs(BrowserWindowInterface* window) {
  TabStripModel* model = window->GetTabStripModel();
  for (int i = model->count() - 1; i >= 0 && model->count() > 1; --i) {
    content::WebContents* contents = model->GetWebContentsAt(i);
    const GURL url = contents->GetVisibleURL();
    if (i != model->active_index() &&
        (url == GURL(chrome::kChromeUINewTabURL) || url.IsAboutBlank())) {
      model->CloseWebContentsAt(i, TabCloseTypes::CLOSE_NONE);
    }
  }
}

// Apply() for a window just made whose sidebar came after it.
void ApplyToNewWindow(base::WeakPtr<BrowserWindowInterface> window,
                      spaces::LayoutWindow saved) {
  if (!window || !SpacesController::FromWindow(window.get())) {
    return;
  }
  Apply(window.get(), saved);
  CloseBlankTabs(window.get());
}

// A window just made for a layout: its pages (with a new tab first when its
// sidebar is not there yet, given back once they are open), then shown.
void SetUpNewWindow(spaces::LayoutWindow saved,
                    BrowserWindowInterface* window) {
  if (!window) {
    return;
  }
  if (SpacesController::FromWindow(window)) {
    Apply(window, saved);
    CloseBlankTabs(window);
  }
  if (window->GetTabStripModel()->empty()) {
    chrome::AddTabAt(window, GURL(chrome::kChromeUINewTabURL), -1, true);
  }
  window->GetWindow()->Show();
  if (!SpacesController::FromWindow(window)) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&ApplyToNewWindow, window->GetWeakPtr(), saved));
  }
}

}  // namespace

spaces::Layout CaptureLayout(Profile* profile) {
  const std::vector<display::Display> screens = SpacesController::Screens();
  struct Captured {
    spaces::LayoutWindow window;
    int x = 0;
  };
  std::vector<Captured> captured;
  for (BrowserWindowInterface* window : BroWindows(profile, false)) {
    SpacesController* controller = SpacesController::FromWindow(window);
    ui::BaseWindow* native = window->GetWindow();
    const bool fullscreen = IsFullscreen(window);
    // A full screen window keeps the place it goes back to.
    const gfx::Rect bounds =
        fullscreen ? native->GetRestoredBounds() : native->GetBounds();
    const display::Display display =
        display::Screen::Get()->GetDisplayMatching(native->GetBounds());
    spaces::LayoutWindow saved;
    saved.display_id = display.id();
    const auto it = std::ranges::find(screens, display.id(), &display::Display::id);
    saved.screen = it == screens.end() ? 0 : static_cast<int>(it - screens.begin());
    saved.place = spaces::PlaceIn(bounds, display.work_area());
    saved.fullscreen = fullscreen;
    saved.space_id = controller->active_space().id;
    for (const GURL& page : controller->ShownPages()) {
      saved.pages.push_back(page.spec());
    }
    tabs::TabInterface* active = controller->ActiveTab();
    saved.stacked = active && active->IsSplit() &&
                    controller->SplitTabsOf(active).size() == 2 &&
                    controller->IsSplitStacked(active);
    captured.push_back({std::move(saved), native->GetBounds().x()});
  }
  // Left to right: the screens' order, then on each screen.
  std::ranges::stable_sort(captured, [](const Captured& a, const Captured& b) {
    return std::pair(a.window.screen, a.x) < std::pair(b.window.screen, b.x);
  });
  spaces::Layout layout;
  layout.id = base::Uuid::GenerateRandomV4().AsLowercaseString();
  for (Captured& c : captured) {
    layout.windows.push_back(std::move(c.window));
  }
  return layout;
}

std::string DefaultLayoutName(Profile* profile, const spaces::Layout& layout) {
  const std::vector<spaces::Space> spaces =
      spaces::LoadSpaces(profile->GetPrefs());
  std::vector<std::string> names;
  for (const spaces::LayoutWindow& window : layout.windows) {
    const auto it = std::ranges::find(spaces, window.space_id, &spaces::Space::id);
    if (it != spaces.end() && !std::ranges::contains(names, it->name)) {
      names.push_back(it->name);
    }
  }
  if (names.empty()) {
    return base::UTF16ToUTF8(Tr(u"Disposition"));
  }
  std::string name = names.front();
  for (size_t i = 1; i < names.size(); ++i) {
    name += " · " + names[i];
  }
  return name;
}

std::u16string DescribeLayout(const spaces::Layout& layout) {
  std::set<int64_t> screens;
  for (const spaces::LayoutWindow& window : layout.windows) {
    screens.insert(window.display_id);
  }
  const std::u16string windows =
      layout.windows.size() == 1
          ? Tr(u"1 fenêtre")
          : Tr(u"$1 fenêtres", {base::NumberToString16(layout.windows.size())});
  if (screens.size() < 2) {
    return windows;
  }
  return Tr(u"$1 sur $2 écrans",
            {windows, base::NumberToString16(screens.size())});
}

void SaveLayout(Profile* profile, const std::string& name) {
  spaces::Layout layout = CaptureLayout(profile);
  if (layout.windows.empty()) {
    return;
  }
  layout.name = name.empty() ? DefaultLayoutName(profile, layout) : name;
  spaces::AddLayout(profile->GetPrefs(), std::move(layout));
}

void RestoreLayout(SpacesController* from, const spaces::Layout& layout) {
  Profile* profile = from->profile();
  const std::vector<BrowserWindowInterface*> open = BroWindows(profile, true);
  std::vector<spaces::OpenWindow> descriptions;
  for (BrowserWindowInterface* window : open) {
    descriptions.push_back(
        {SpacesController::FromWindow(window)->active_space().id,
         display::Screen::Get()
             ->GetDisplayMatching(window->GetWindow()->GetBounds())
             .id()});
  }
  const std::vector<std::optional<size_t>> match =
      spaces::MatchWindows(layout.windows, descriptions);
  std::vector<base::WeakPtr<BrowserWindowInterface>> shown;
  for (size_t i = 0; i < layout.windows.size(); ++i) {
    BrowserWindowInterface* window = match[i] ? open[*match[i]] : nullptr;
    if (!window) {
      // A new window, on the saved window's screen from the start.
      BrowserWindowCreateParams params(profile, /*from_user_gesture=*/true);
      params.initial_bounds = spaces::BoundsFor(
          layout.windows[i].place, DisplayFor(layout.windows[i]).work_area());
      CreateBrowserWindow(std::move(params),
                          base::BindOnce(&SetUpNewWindow, layout.windows[i]));
      continue;
    }
    Apply(window, layout.windows[i]);
    shown.push_back(window->GetWeakPtr());
  }
  // The first window in front, then the others behind it, each on its
  // screen.
  for (auto it = shown.rbegin(); it != shown.rend(); ++it) {
    if (*it && (*it)->GetWindow()) {
      (*it)->GetWindow()->Activate();
    }
  }
}

void StartLayoutTest(SpacesController* controller) {
  static bool started = false;
  const std::string script =
      base::CommandLine::ForCurrentProcess()->GetSwitchValueASCII(
          "bro-layout-test");
  if (started || script.empty()) {
    return;
  }
  started = true;
  for (std::string_view step : base::SplitStringPiece(
           script, ";", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY)) {
    const std::vector<std::string> parts = base::SplitString(
        step, ":", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY);
    int seconds = 0;
    if (parts.size() != 2 || !base::StringToInt(parts[1], &seconds)) {
      continue;
    }
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<SpacesController> c, std::string action) {
              if (!c) {
                return;
              }
              Profile* profile = c->profile();
              const std::vector<BrowserWindowInterface*> windows =
                  BroWindows(profile, true);
              const gfx::Rect area =
                  SpacesController::Screens().front().work_area();
              if (action == "arrange" && windows.size() >= 2) {
                windows[0]->GetWindow()->SetBounds(gfx::Rect(
                    area.x(), area.y(), area.width() / 2, area.height()));
                windows[1]->GetWindow()->SetBounds(
                    gfx::Rect(area.x() + area.width() / 2, area.y(),
                              area.width() / 2, area.height()));
                SpacesController* second =
                    SpacesController::FromWindow(windows[1]);
                if (second->spaces().size() > 1) {
                  second->ActivateSpace(second->spaces()[1].id);
                  second->OpenInNewTab(GURL("http://127.0.0.1:8771/?layout"));
                }
              } else if (action == "spread-full" && windows.size() >= 2 &&
                         SpacesController::Screens().size() >= 2) {
                Place(windows[1]->GetWeakPtr(),
                      SpacesController::Screens()[1].work_area(),
                      /*fullscreen=*/true, /*waits=*/3);
              } else if (action == "spread" && windows.size() >= 2 &&
                         SpacesController::Screens().size() >= 2) {
                // The second window on the right half of the second screen,
                // in full screen with "spread-full".
                const gfx::Rect second =
                    SpacesController::Screens()[1].work_area();
                Place(windows[1]->GetWeakPtr(),
                      gfx::Rect(second.x() + second.width() / 2, second.y(),
                                second.width() / 2, second.height()),
                      /*fullscreen=*/false, /*waits=*/3);
              } else if (action == "close") {
                for (BrowserWindowInterface* window : windows) {
                  if (SpacesController::FromWindow(window) != c.get()) {
                    window->GetWindow()->Close();
                  }
                }
              } else if (action == "save") {
                SaveLayout(profile, "Test");
              } else if (action == "scramble") {
                for (size_t i = 0; i < windows.size(); ++i) {
                  SpacesController* w = SpacesController::FromWindow(windows[i]);
                  w->ActivateSpace(w->spaces().front().id);
                  windows[i]->GetWindow()->SetBounds(
                      gfx::Rect(area.x() + 40 * static_cast<int>(i),
                                area.y() + 40 * static_cast<int>(i), 700, 500));
                }
              } else if (action == "restore") {
                RestoreLayoutAt(c.get(), 0);
              }
              LOG(ERROR) << "Bro layout-test: " << action << ", "
                         << windows.size() << " fenêtres, "
                         << SpacesController::Screens().size() << " écrans, "
                         << spaces::LoadLayouts(profile->GetPrefs()).size()
                         << " dispositions";
              for (BrowserWindowInterface* window : windows) {
                SpacesController* w = SpacesController::FromWindow(window);
                std::string pages;
                for (const GURL& page : w->ShownPages()) {
                  pages += " " + page.spec();
                }
                LOG(ERROR) << "Bro layout-test:   "
                           << window->GetWindow()->GetBounds().ToString()
                           << (IsFullscreen(window) ? " plein écran" : "")
                           << " " << w->active_space().name << " ("
                           << window->GetTabStripModel()->count()
                           << " onglets)" << pages;
              }
            },
            controller->GetWeakPtr(), parts[0]),
        base::Seconds(seconds));
  }
}

bool RestoreLayoutAt(SpacesController* from, size_t index) {
  const std::vector<spaces::Layout> layouts =
      spaces::LoadLayouts(from->profile()->GetPrefs());
  if (index >= layouts.size()) {
    return false;
  }
  RestoreLayout(from, layouts[index]);
  return true;
}

}  // namespace bro
